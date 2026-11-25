#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include <cmath>
#include <functional>

#include "application.h"
#include "audioplayer.h"
#include "dictionary.h"
#include "entrycontroller.h"
#include "nomodal.h"
#include "practicesession.h"

/*
 * Pronunciation practice with the real Qt Multimedia devices, against a
 * PipeWire server that has a virtual microphone fed with a tone and a
 * virtual speaker. tests/audio/practice-session.sh provides that server and
 * sets CALD_REAL_AUDIO_SESSION; without it the test is skipped, so it never
 * uses the desktop's own microphone.
 */
namespace {

QJsonArray pipewireObjects()
{
    QProcess dump;
    dump.start(QStringLiteral("pw-dump"), {});
    if (!dump.waitForFinished(10000)) return {};
    return QJsonDocument::fromJson(dump.readAllStandardOutput()).array();
}

QJsonObject props(const QJsonValue &object)
{
    return object[u"info"][u"props"].toObject();
}

// Audio streams this process has open, by media class.
int ownStreams(const QString &mediaClass)
{
    int count = 0;
    const QString pid = QString::number(QCoreApplication::applicationPid());
    for (const QJsonValue &object : pipewireObjects()) {
        const QJsonObject p = props(object);
        if (p[u"media.class"].toString() == mediaClass && p[u"application.process.id"].toVariant().toString() == pid) ++count;
    }
    return count;
}

int nodeId(const QString &name)
{
    for (const QJsonValue &object : pipewireObjects()) {
        if (props(object)[u"node.name"].toString() == name) return object[u"id"].toInt();
    }
    return -1;
}

// Root-mean-square level of a 16-bit PCM WAV file's samples.
double wavLevel(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return -1;
    const QByteArray data = file.readAll();
    const qsizetype chunk = data.indexOf("data");
    if (chunk < 0) return -1;
    const auto *samples = reinterpret_cast<const qint16 *>(data.constData() + chunk + 8);
    const qsizetype count = (data.size() - chunk - 8) / 2;
    double sum = 0;
    for (qsizetype i = 0; i < count; ++i) sum += double(samples[i]) * samples[i];
    return count ? std::sqrt(sum / double(count)) : 0;
}

}

class PracticeAudioTest : public QObject
{
    Q_OBJECT
    std::unique_ptr<Dictionary> m_dictionary;
    std::unique_ptr<QQmlApplicationEngine> m_engine;
    QQuickWindow *m_window = nullptr;
    QString m_practiceLink;
    QTemporaryDir m_captures;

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
    // Level of what reaches the test speakers while `action` runs.
    double speakerLevel(const std::function<void()> &action)
    {
        const QString file = m_captures.filePath(QStringLiteral("speakers-%1.wav").arg(QDateTime::currentMSecsSinceEpoch()));
        QProcess record;
        record.start(QStringLiteral("pw-record"), {QStringLiteral("-P"), QStringLiteral("{ stream.capture.sink=true }"),
            QStringLiteral("--target"), QStringLiteral("cald-speakers"), QStringLiteral("--rate"), QStringLiteral("22050"),
            QStringLiteral("--channels"), QStringLiteral("1"), QStringLiteral("--format"), QStringLiteral("s16"), file});
        QTest::qWait(300);
        action();
        QTest::qWait(1500);
        record.terminate();
        record.waitForFinished(5000);
        return wavLevel(file);
    }

private Q_SLOTS:
    void initTestCase()
    {
        if (qEnvironmentVariable("CALD_REAL_AUDIO_SESSION") != u"1") {
            QSKIP("Run through tests/audio/practice-session.sh, which provides virtual audio devices");
        }
        const QString corpus = qEnvironmentVariable("CALD_TEST_CORPUS");
        const QString index = qEnvironmentVariable("CALD_TEST_INDEX");
        QVERIFY2(!corpus.isEmpty() && !index.isEmpty(), "Set CALD_TEST_CORPUS and CALD_TEST_INDEX");
        m_dictionary = std::make_unique<Dictionary>(nullptr);
        QVERIFY(m_dictionary->openCorpusWithIndex(corpus, index));
        m_engine = std::make_unique<QQmlApplicationEngine>();
        m_window = cald::app::loadMainWindow(*m_engine);
        QVERIFY(m_window);
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
        AudioPlayer::instance()->warmUp();
        QVERIFY(QMetaObject::invokeMethod(m_window, "lookUp", Q_ARG(QString, QStringLiteral("abandon"))));
        QTRY_VERIFY_WITH_TIMEOUT(controller()->title() == u"abandon" && !controller()->isLoading(), 10000);
        for (const auto &link : controller()->document()->links) {
            if (link.href.contains(u"record")) {
                m_practiceLink = link.href;
                break;
            }
        }
        QVERIFY(!m_practiceLink.isEmpty());
    }

    void cleanup()
    {
        if (item("practicePage") && item("practicePage")->isVisible()) QVERIFY(closePractice());
    }

    // Both references reach the speakers, and the second stops the first.
    void referencesAreHeard()
    {
        AudioPlayer *player = AudioPlayer::instance();
        QSignalSpy started(player, &AudioPlayer::started);
        QVERIFY(openPractice());
        const double ukLevel = speakerLevel([this] { QVERIFY(click("testUk")); });
        QCOMPARE(started.size(), 1);
        qInfo("UK reference at the speakers: RMS %.0f", ukLevel);
        QVERIFY2(ukLevel > 200, qPrintable(QStringLiteral("UK reference level %1").arg(ukLevel)));
        const double usLevel = speakerLevel([this] { QVERIFY(click("testUs")); });
        QCOMPARE(started.size(), 2);
        qInfo("US reference at the speakers: RMS %.0f", usLevel);
        QVERIFY2(usLevel > 200, qPrintable(QStringLiteral("US reference level %1").arg(usLevel)));
        QVERIFY(ownStreams(QStringLiteral("Stream/Output/Audio")) <= 1); // stop before play: one output
    }

    // Opening the page opens no microphone; Record captures the device's
    // signal; Listen plays the take.
    void recordStopListen()
    {
        QVERIFY(openPractice());
        QCOMPARE(item("microphoneLabel")->property("text").toString(), QStringLiteral("Test microphone"));
        QCOMPARE(ownStreams(QStringLiteral("Stream/Input/Audio")), 0);
        QVERIFY(click("record"));
        QTRY_COMPARE_WITH_TIMEOUT(ownStreams(QStringLiteral("Stream/Input/Audio")), 1, 5000);
        QTest::qWait(1500);
        QVERIFY(click("stop"));
        QTRY_VERIFY_WITH_TIMEOUT(session()->canListen(), 5000);
        QTRY_COMPARE_WITH_TIMEOUT(ownStreams(QStringLiteral("Stream/Input/Audio")), 0, 5000);
        const QString take = session()->takeFile();
        const double level = wavLevel(take);
        qInfo("recorded take: RMS %.0f", level);
        QVERIFY2(level > 200, qPrintable(QStringLiteral("recorded level %1").arg(level)));
        const double played = speakerLevel([this] { QVERIFY(click("listen")); });
        qInfo("take at the speakers: RMS %.0f", played);
        QVERIFY2(played > 200, qPrintable(QStringLiteral("take playback level %1").arg(played)));
    }

    void stopsAfterTenSeconds()
    {
        QVERIFY(openPractice());
        QElapsedTimer timer;
        timer.start();
        QVERIFY(click("record"));
        QTRY_VERIFY_WITH_TIMEOUT(!session()->isRecording(), 13000);
        const qint64 elapsed = timer.elapsed();
        qInfo("recording stopped by itself after %lld ms", elapsed);
        QVERIFY2(elapsed >= 9500 && elapsed <= 11500, qPrintable(QString::number(elapsed)));
        QTRY_VERIFY_WITH_TIMEOUT(session()->canListen(), 5000);
        QTRY_COMPARE_WITH_TIMEOUT(ownStreams(QStringLiteral("Stream/Input/Audio")), 0, 5000);
    }

    // Going back while recording releases the microphone and leaves no take.
    void closingReleasesTheMicrophone()
    {
        QVERIFY(openPractice());
        QVERIFY(click("record"));
        QTRY_COMPARE_WITH_TIMEOUT(ownStreams(QStringLiteral("Stream/Input/Audio")), 1, 5000);
        QVERIFY(closePractice());
        QTRY_COMPARE_WITH_TIMEOUT(ownStreams(QStringLiteral("Stream/Input/Audio")), 0, 5000);
        const QDir cache(QStandardPaths::writableLocation(QStandardPaths::CacheLocation));
        QTRY_VERIFY(cache.entryList({QStringLiteral("practice-*.wav")}, QDir::Files).isEmpty());
    }

    // Removing the microphone is explained in place; it works again once
    // it returns.
    void microphoneRemovedAndReturned()
    {
        QVERIFY(openPractice());
        const int id = nodeId(QStringLiteral("cald-microphone"));
        QVERIFY(id >= 0);
        QVERIFY(QProcess::execute(QStringLiteral("pw-cli"), {QStringLiteral("destroy"), QString::number(id)}) == 0);
        QTRY_VERIFY_WITH_TIMEOUT(!item("record")->isEnabled(), 5000);
        QVERIFY(item("microphoneLabel")->property("text").toString().contains(QStringLiteral("No microphone")));
        QVERIFY(noModalDialogs(m_window));
        // The session script names the command that creates the microphone.
        QVERIFY(QProcess::startDetached(QStringLiteral("sh"), {QStringLiteral("-c"), qEnvironmentVariable("CALD_TEST_MICROPHONE_COMMAND")}));
        QTRY_VERIFY_WITH_TIMEOUT(item("record")->isEnabled(), 5000);
        QVERIFY(click("record"));
        QTRY_COMPARE_WITH_TIMEOUT(ownStreams(QStringLiteral("Stream/Input/Audio")), 1, 5000);
        QVERIFY(click("stop"));
        QTRY_VERIFY_WITH_TIMEOUT(session()->canListen(), 5000);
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
    PracticeAudioTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_practiceaudio.moc"
