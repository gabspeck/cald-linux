#include <QAudioDevice>
#include <QAudioOutput>
#include <QMediaDevices>
#include <QMediaPlayer>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QtQml/QQmlExtensionPlugin>

#include "audioplayer.h"
#include "cald3settings.h"
#include "corpus.h"
#include "dictionary.h"
#include "entrycontroller.h"
#include "entrylinks.h"
#include "searchmodel.h"

Q_IMPORT_QML_PLUGIN(io_gabriels_cald3_servicesPlugin)

// Pronunciation playback and autoplay against the full corpus. The output is
// muted; the clip handed to the player is compared with the corpus file.
class AudioTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<Dictionary> m_dictionary;
    std::unique_ptr<AudioPlayer> m_player;
    QQmlEngine m_engine;
    std::unique_ptr<QObject> m_root;
    EntryController *m_controller = nullptr;

    QVariantMap firstResult(const QString &query)
    {
        SearchModel model;
        QSignalSpy finished(&model, &SearchModel::finished);
        model.search(query);
        if (!finished.wait(10000) || model.rowCount() == 0) {
            return {};
        }
        return model.result(0);
    }

    bool open(const QVariantMap &result)
    {
        QSignalSpy opened(m_controller, &EntryController::opened);
        m_controller->open(result.value(QStringLiteral("entryId")).toString(), result.value(QStringLiteral("focus")).toString(),
                           result.value(QStringLiteral("context")).toString(), result.value(QStringLiteral("highlight")).toString());
        return opened.count() > 0 || opened.wait(10000);
    }

    // The play link of the entry's first recording of `variant`.
    QString playLink(const QString &variant) const
    {
        for (const auto &recording : m_controller->document()->recordings) {
            if (recording.variant == variant) {
                return cald::actionLink(QStringLiteral("play"), {{QStringLiteral("path"), recording.path}});
            }
        }
        return {};
    }

    bool waitStarted()
    {
        QSignalSpy started(m_player.get(), &AudioPlayer::started);
        return started.wait(5000);
    }

private Q_SLOTS:
    void initTestCase()
    {
        const QString corpus = qEnvironmentVariable("CALD_TEST_CORPUS");
        const QString index = qEnvironmentVariable("CALD_TEST_INDEX");
        if (corpus.isEmpty() || index.isEmpty()) {
            QSKIP("Set CALD_TEST_CORPUS and CALD_TEST_INDEX to run audio tests");
        }
        if (QMediaDevices::audioOutputs().isEmpty()) {
            QSKIP("No audio output device");
        }
        m_dictionary = std::make_unique<Dictionary>(nullptr);
        QVERIFY2(m_dictionary->openCorpusWithIndex(corpus, index), qPrintable(m_dictionary->errorMessage()));
        m_player = std::make_unique<AudioPlayer>(nullptr);
        m_player->warmUp();
        m_player->output()->setMuted(true);
        QQmlComponent component(&m_engine);
        component.setData(R"(
            import QtQuick
            import io.gabriels.cald3.services
            Window {
                width: 900; height: 600; visible: true
                Flickable {
                    id: flick
                    anchors.fill: parent
                    contentWidth: width
                    EntryView {
                        id: view
                        width: flick.width
                        height: implicitHeight
                        viewportTop: flick.contentY
                        viewportHeight: flick.height
                    }
                }
                EntryController {
                    id: controller
                    objectName: "controller"
                    view: view
                    flickable: flick
                    onNavigated: audio.autoplay(controller)
                }
                AudioControl {
                    id: audio
                }
            })", QUrl());
        m_root.reset(component.create());
        QVERIFY2(m_root, qPrintable(component.errorString()));
        m_controller = m_root->findChild<EntryController *>(QStringLiteral("controller"));
        QVERIFY(m_controller);
        QVERIFY(QTest::qWaitForWindowExposed(qobject_cast<QQuickWindow *>(m_root.get())));
    }

    void init()
    {
        Settings::setAutoplay(Settings::EnumAutoplay::Off);
        m_player->stop();
        m_player->clearError();
    }

    // The US button plays the US recording, not the UK one or another entry's.
    void variantSpecificPlayback()
    {
        QVERIFY(open(firstResult(QStringLiteral("abandon"))));
        const QString us = playLink(QStringLiteral("US"));
        const QString uk = playLink(QStringLiteral("UK"));
        QVERIFY(!us.isEmpty() && !uk.isEmpty());
        const QString usPath = cald::parseEntryLink(us).args.value(QStringLiteral("path"));
        const QString ukPath = cald::parseEntryLink(uk).args.value(QStringLiteral("path"));
        QVERIFY(usPath != ukPath);

        m_controller->activateLink(us);
        QVERIFY(waitStarted());
        QCOMPARE(m_player->variant(), QStringLiteral("US"));
        QCOMPARE(m_player->path(), usPath);
        QCOMPARE(m_player->clip(), m_dictionary->corpus()->read(QStringLiteral("sound"), usPath));
        // Decoded audio reaches the (muted) output.
        QSignalSpy audible(m_player.get(), &AudioPlayer::audible);
        QVERIFY2(audible.count() > 0 || audible.wait(5000), qPrintable(m_player->errorMessage()));
        QCOMPARE(m_player->player()->playbackState(), QMediaPlayer::PlayingState);
    }

    // UK then US in quick succession: only US plays, UK is stopped first.
    void newPlaybackStopsThePrevious()
    {
        QVERIFY(open(firstResult(QStringLiteral("abandon"))));
        const QString usPath = cald::parseEntryLink(playLink(QStringLiteral("US"))).args.value(QStringLiteral("path"));
        QSignalSpy started(m_player.get(), &AudioPlayer::started);
        m_controller->activateLink(playLink(QStringLiteral("UK")));
        m_controller->activateLink(playLink(QStringLiteral("US")));
        QVERIFY(started.wait(5000));
        QTest::qWait(200);
        QCOMPARE(started.count(), 1); // the UK clip was dropped before it started
        QCOMPARE(m_player->path(), usPath);
        QCOMPARE(m_player->clip(), m_dictionary->corpus()->read(QStringLiteral("sound"), usPath));

        // While US plays, UK starts after US has been stopped.
        QVERIFY(m_player->isPlaying());
        QSignalSpy states(m_player->player(), &QMediaPlayer::playbackStateChanged);
        m_controller->activateLink(playLink(QStringLiteral("UK")));
        QVERIFY(!m_player->player() || m_player->player()->playbackState() == QMediaPlayer::StoppedState);
        QVERIFY(waitStarted());
        QCOMPARE(m_player->variant(), QStringLiteral("UK"));
    }

    // Autoplay plays the chosen variety inside the result's focus element:
    // "abandonment" plays its own recording, not the headword's.
    void autoplayFollowsTheFocus()
    {
        Settings::setAutoplay(Settings::EnumAutoplay::UK);
        const QVariantMap abandon = firstResult(QStringLiteral("abandon"));
        QVERIFY(open(abandon));
        QVERIFY(waitStarted());
        QCOMPARE(m_player->variant(), QStringLiteral("UK"));
        const QString headword = m_player->path();
        QCOMPARE(headword, cald::autoplayRecording(*m_controller->document(), QStringLiteral("UK"), {}));

        const QVariantMap abandonment = firstResult(QStringLiteral("abandonment"));
        QCOMPARE(abandonment.value(QStringLiteral("entryId")), abandon.value(QStringLiteral("entryId")));
        const QString focus = abandonment.value(QStringLiteral("focus")).toString();
        QVERIFY(!focus.isEmpty());
        QVERIFY(open(abandonment));
        QVERIFY(waitStarted());
        QVERIFY(m_player->path() != headword);
        bool inside = false;
        for (const auto &recording : m_controller->document()->recordings) {
            if (recording.path == m_player->path()) {
                inside = recording.variant == u"UK" && recording.ancestors.contains(focus);
            }
        }
        QVERIFY2(inside, qPrintable(m_player->path()));

        Settings::setAutoplay(Settings::EnumAutoplay::US);
        m_controller->open(QStringLiteral("000645710")); // run, opened without a focus
        QVERIFY(waitStarted());
        QCOMPARE(m_player->variant(), QStringLiteral("US"));
        QCOMPARE(m_player->path(), cald::autoplayRecording(*m_controller->document(), QStringLiteral("US"), {}));
    }

    void autoplayOff()
    {
        QSignalSpy started(m_player.get(), &AudioPlayer::started);
        QVERIFY(open(firstResult(QStringLiteral("abandon"))));
        QTest::qWait(300);
        QCOMPARE(started.count(), 0);
        QVERIFY(!m_player->isPlaying());
    }

    // A missing recording is explained without a dialog; reading goes on.
    void missingRecording()
    {
        QSignalSpy errors(m_player.get(), &AudioPlayer::errorMessageChanged);
        m_controller->activateLink(cald::actionLink(QStringLiteral("play"), {{QStringLiteral("path"), QStringLiteral("snd/uk/no_such_word.mp3")}}));
        QVERIFY(errors.wait(5000));
        QVERIFY(m_player->errorMessage().contains(QStringLiteral("no_such_word.mp3")));
        QVERIFY(!m_player->isPlaying());
        QVERIFY(open(firstResult(QStringLiteral("look"))));
    }
};

int main(int argc, char *argv[])
{
    QTemporaryDir config;
    qputenv("XDG_CONFIG_HOME", config.path().toLocal8Bit());
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    AudioTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_audio.moc"
