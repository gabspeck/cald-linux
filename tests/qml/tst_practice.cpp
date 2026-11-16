#include <QAudioDevice>
#include <QAudioOutput>
#include <QFile>
#include <QMediaDevices>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include "application.h"
#include "audiocapture.h"
#include "audioplayer.h"
#include "dictionary.h"
#include "entrycontroller.h"
#include "entrylinks.h"
#include "nomodal.h"
#include "practicesession.h"

namespace {

// A microphone substitute: writes a short silent WAV when stopped.
struct FakeMicrophone {
    QString name = QStringLiteral("Test Microphone");
    bool denied = false;
    int starts = 0;
    int active = 0; // capture sessions holding the device
    AudioCapture *current = nullptr;
};
FakeMicrophone s_microphone;

QByteArray silentWav()
{
    const quint32 samples = 22050 / 4;
    QByteArray data;
    const auto put32 = [&data](quint32 v) { data.append(reinterpret_cast<const char *>(&v), 4); };
    const auto put16 = [&data](quint16 v) { data.append(reinterpret_cast<const char *>(&v), 2); };
    data.append("RIFF");
    put32(36 + samples * 2);
    data.append("WAVEfmt ");
    put32(16);
    put16(1);
    put16(1);
    put32(22050);
    put32(22050 * 2);
    put16(2);
    put16(16);
    data.append("data");
    put32(samples * 2);
    data.append(QByteArray(int(samples * 2), '\0'));
    return data;
}

class FakeCapture final : public AudioCapture
{
public:
    FakeCapture()
    {
        s_microphone.current = this;
    }
    ~FakeCapture() override
    {
        release();
        if (s_microphone.current == this) {
            s_microphone.current = nullptr;
        }
    }
    QString deviceName() const override
    {
        return s_microphone.name;
    }
    void start(const QString &file) override
    {
        ++s_microphone.starts;
        if (s_microphone.name.isEmpty() || s_microphone.denied) {
            const QString reason = s_microphone.denied ? QStringLiteral("Access to the microphone is denied.") : QStringLiteral("No microphone is connected.");
            QTimer::singleShot(0, this, [this, reason] { Q_EMIT failed(reason); });
            return;
        }
        m_file = file;
        m_recording = true;
        ++s_microphone.active;
    }
    void stop() override
    {
        if (!m_recording) {
            return;
        }
        QFile out(m_file);
        if (out.open(QIODevice::WriteOnly)) {
            out.write(silentWav());
        }
        out.close();
        endSession();
        QTimer::singleShot(10, this, [this, file = m_file] { Q_EMIT finished(file); });
    }
    void release() override
    {
        endSession();
    }
    void connectDevice(const QString &name)
    {
        s_microphone.name = name;
        Q_EMIT devicesChanged();
    }

private:
    void endSession()
    {
        if (m_recording) {
            m_recording = false;
            --s_microphone.active;
        }
    }
    QString m_file;
    bool m_recording = false;
};

}

// The practice page with a substitute microphone, in the real main window.
class PracticeTest : public QObject
{
    Q_OBJECT
    std::unique_ptr<Dictionary> m_dictionary;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    QQuickWindow *m_window = nullptr;
    QString m_practiceLink;

    QQuickItem *item(const char *name) const
    {
        return m_window->findChild<QQuickItem *>(QString::fromLatin1(name));
    }
    EntryController *controller() const
    {
        return m_window->findChild<EntryController *>(QStringLiteral("entryController"));
    }
    PracticeSession *session() const
    {
        return item("practicePage")->property("session").value<PracticeSession *>();
    }
    bool click(const char *name)
    {
        QQuickItem *button = item(name);
        return button && button->isEnabled() && button->isVisible() && QMetaObject::invokeMethod(button, "clicked");
    }
    bool openPractice()
    {
        controller()->activateLink(m_practiceLink);
        return QTest::qWaitFor([this] { return item("practicePage")->isVisible(); }, 5000);
    }
    bool closePractice()
    {
        QObject *layers = m_window->property("pageStack").value<QObject *>()->property("layers").value<QObject *>();
        QMetaObject::invokeMethod(layers, "popCurrentItem");
        return QTest::qWaitFor([this] { return !item("practicePage")->isVisible(); }, 5000);
    }

private Q_SLOTS:
    void initTestCase()
    {
        const QString corpus = qEnvironmentVariable("CALD_TEST_CORPUS");
        const QString index = qEnvironmentVariable("CALD_TEST_INDEX");
        if (corpus.isEmpty() || index.isEmpty()) {
            QSKIP("Set CALD_TEST_CORPUS and CALD_TEST_INDEX for pronunciation practice scenarios");
        }
        AudioCapture::setFactory([] { return std::make_unique<FakeCapture>(); });
        m_dictionary = std::make_unique<Dictionary>(nullptr);
        QVERIFY(m_dictionary->openCorpusWithIndex(corpus, index));
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_window = cald::app::loadMainWindow(*m_engine);
        QVERIFY(m_window);
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
        AudioPlayer *player = AudioPlayer::instance();
        QVERIFY(player);
        player->warmUp();
        player->output()->setMuted(true);

        QVERIFY(QMetaObject::invokeMethod(m_window, "lookUp", Q_ARG(QString, QStringLiteral("abandon"))));
        QTRY_VERIFY_WITH_TIMEOUT(controller()->title() == u"abandon" && !controller()->isLoading(), 10000);
        // The entry's microphone control, as its link carries it.
        for (const auto &link : controller()->document()->links) {
            if (link.href.contains(u"record")) {
                m_practiceLink = link.href;
                break;
            }
        }
        QVERIFY(!m_practiceLink.isEmpty());
    }

    void init()
    {
        AudioCapture *current = s_microphone.current;
        const int active = s_microphone.active;
        s_microphone = FakeMicrophone{};
        s_microphone.current = current; // the page's capture object outlives a test
        s_microphone.active = active;
    }

    void cleanup()
    {
        if (item("practicePage")->isVisible()) {
            QVERIFY(closePractice());
        }
        AudioPlayer::instance()->clearError();
    }

    // Opening the page shows the word and its tests, and opens no microphone.
    void openingRecordsNothing()
    {
        QVERIFY(openPractice());
        QCOMPARE(item("practiceWord")->property("text").toString(), QStringLiteral("abandon"));
        QVERIFY(session()->hasUk() && session()->hasUs());
        QCOMPARE(s_microphone.starts, 0);
        QCOMPARE(s_microphone.active, 0);
        QVERIFY(item("record")->isEnabled());
        QVERIFY(!item("stop")->isEnabled());
        QVERIFY(!item("listen")->isEnabled());
        QVERIFY(noModalDialogs(m_window));
    }

    // Record, Stop and Listen; the reference stays available to compare.
    void recordAndCompare()
    {
        QVERIFY(openPractice());
        QVERIFY(click("record"));
        QVERIFY(session()->isRecording());
        QCOMPARE(s_microphone.active, 1);
        QVERIFY(!item("testUk")->isEnabled());
        QVERIFY(click("stop"));
        QTRY_VERIFY(session()->canListen());
        QCOMPARE(s_microphone.active, 0);
        const QString take = session()->takeFile();
        QVERIFY(QFile::exists(take));

        AudioPlayer *player = AudioPlayer::instance();
        QSignalSpy started(player, &AudioPlayer::started);
        QVERIFY(click("listen"));
        QVERIFY(started.wait(5000));
        QCOMPARE(player->path(), take);
        QCOMPARE(player->clip(), silentWav());

        QVERIFY(click("testUs"));
        QVERIFY(started.wait(5000));
        QCOMPARE(player->variant(), QStringLiteral("US"));
        QVERIFY(click("testUk"));
        QVERIFY(started.wait(5000));
        QCOMPARE(player->variant(), QStringLiteral("UK"));
        QVERIFY(session()->canListen()); // comparing does not discard the take
    }

    // Record again stops (the original's toggle); a new take replaces the old.
    void recordToggles()
    {
        QVERIFY(openPractice());
        QVERIFY(click("record"));
        QVERIFY(click("record"));
        QTRY_VERIFY(session()->canListen());
        const QString first = session()->takeFile();
        QVERIFY(click("record"));
        QVERIFY(!QFile::exists(first));
        QVERIFY(click("stop"));
        QTRY_VERIFY(session()->canListen());
        QVERIFY(session()->takeFile() != first);
    }

    void stopsAfterTheLimit()
    {
        QVERIFY(openPractice());
        session()->setRecordingLimit(200);
        QVERIFY(click("record"));
        QTRY_VERIFY_WITH_TIMEOUT(!session()->isRecording(), 2000);
        QTRY_VERIFY(session()->canListen());
        QCOMPARE(s_microphone.active, 0);
        session()->setRecordingLimit(PracticeSession::RecordingLimitMs);
    }

    // Closing the page while recording stops capture and deletes the file.
    void closingStopsAndDeletes()
    {
        QVERIFY(openPractice());
        QVERIFY(click("record"));
        QVERIFY(click("stop"));
        QTRY_VERIFY(session()->canListen());
        const QString take = session()->takeFile();
        QVERIFY(click("record"));
        QCOMPARE(s_microphone.active, 1);
        QVERIFY(closePractice());
        QCOMPARE(s_microphone.active, 0);
        QVERIFY(!QFile::exists(take));
        QVERIFY(session()->takeFile().isEmpty());
        QVERIFY(!session()->isRecording());
    }

    // Without a microphone: explained in place, lookup and the reference stay
    // usable, and Record works once a microphone is connected.
    void noMicrophone()
    {
        QVERIFY(openPractice());
        static_cast<FakeCapture *>(s_microphone.current)->connectDevice(QString()); // unplugged
        QVERIFY(!item("record")->isEnabled());
        QVERIFY(item("microphoneLabel")->property("text").toString().contains(QStringLiteral("No microphone")));
        QVERIFY(item("testUk")->isEnabled());
        // A request that races a device removal is explained too.
        session()->record();
        QTRY_VERIFY(!session()->message().isEmpty());
        QVERIFY(item("practiceMessage")->isVisible());
        QVERIFY(!session()->isRecording());
        QVERIFY(noModalDialogs(m_window));

        static_cast<FakeCapture *>(s_microphone.current)->connectDevice(QStringLiteral("USB Headset"));
        QTRY_VERIFY(item("record")->isEnabled());
        QCOMPARE(item("microphoneLabel")->property("text").toString(), QStringLiteral("USB Headset"));
        QVERIFY(click("record"));
        QVERIFY(session()->isRecording());
        QVERIFY(session()->message().isEmpty());
        QVERIFY(click("stop"));
        QTRY_VERIFY(session()->canListen());

        QVERIFY(closePractice());
        QVERIFY(QMetaObject::invokeMethod(m_window, "lookUp", Q_ARG(QString, QStringLiteral("look"))));
        QTRY_VERIFY_WITH_TIMEOUT(controller()->title() == u"look", 10000);
        QVERIFY(QMetaObject::invokeMethod(m_window, "lookUp", Q_ARG(QString, QStringLiteral("abandon"))));
        QTRY_VERIFY_WITH_TIMEOUT(controller()->title() == u"abandon" && !controller()->isLoading(), 10000);
    }

    void deniedAccess()
    {
        s_microphone.denied = true;
        QVERIFY(openPractice());
        QVERIFY(click("record"));
        QTRY_VERIFY(session()->message().contains(QStringLiteral("denied")));
        QVERIFY(!session()->isRecording());
        QCOMPARE(s_microphone.active, 0);
        QVERIFY(item("record")->isEnabled()); // retry stays possible
        QVERIFY(noModalDialogs(m_window));
        s_microphone.denied = false;
        QVERIFY(click("record"));
        QVERIFY(session()->isRecording());
    }

    // A missing reference recording is explained in place.
    void missingReference()
    {
        controller()->activateLink(cald::actionLink(QStringLiteral("record"), {{QStringLiteral("id"), QStringLiteral("000000000")},
                                                                               {QStringLiteral("word"), QStringLiteral("nothing")},
                                                                               {QStringLiteral("uk"), QStringLiteral("uk/missing.mp3")},
                                                                               {QStringLiteral("us"), QString()}}));
        QTRY_VERIFY(item("practicePage")->isVisible());
        QVERIFY(!item("testUs")->isEnabled());
        QVERIFY(click("testUk"));
        QTRY_VERIFY(item("practiceAudioMessage")->isVisible());
        QVERIFY(noModalDialogs(m_window));
    }
};

int main(int argc, char *argv[])
{
    QTemporaryDir config;
    QTemporaryDir data;
    QTemporaryDir cache;
    qputenv("XDG_CONFIG_HOME", config.path().toLocal8Bit());
    qputenv("XDG_STATE_HOME", config.path().toLocal8Bit());
    qputenv("XDG_DATA_HOME", data.path().toLocal8Bit());
    qputenv("XDG_CACHE_HOME", cache.path().toLocal8Bit());
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    cald::app::initializeBeforeApplication();
    cald::app::Application app(argc, argv);
    cald::app::setupApplication(app);
    PracticeTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_practice.moc"
