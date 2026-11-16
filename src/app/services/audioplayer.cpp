#include "audioplayer.h"

#include <QAudioBufferOutput>
#include <QAudioDevice>
#include <QAudioOutput>
#include <QBuffer>
#include <QFile>
#include <QMediaDevices>
#include <QMediaPlayer>
#include <QPointer>
#include <QThreadPool>

#include "cald3settings.h"
#include "corpus.h"
#include "corpuserror.h"
#include "dictionary.h"
#include "entrycontroller.h"

namespace {
AudioPlayer *s_instance = nullptr;
}

AudioPlayer::AudioPlayer(QObject *parent)
    : QObject(parent)
{
    Q_ASSERT(!s_instance);
    s_instance = this;
}

AudioPlayer::~AudioPlayer()
{
    if (m_player) {
        m_player->stop();
        m_player->setSourceDevice(nullptr);
    }
    s_instance = nullptr;
}

AudioPlayer *AudioPlayer::instance()
{
    return s_instance;
}

AudioPlayer *AudioPlayer::create(QQmlEngine *, QJSEngine *)
{
    // The application creates the player before QML loads; tests that do not
    // get one owned by the application object.
    AudioPlayer *player = s_instance ? s_instance : new AudioPlayer(QCoreApplication::instance());
    QJSEngine::setObjectOwnership(player, QJSEngine::CppOwnership);
    return player;
}

void AudioPlayer::warmUp()
{
    if (m_player) {
        return;
    }
    m_player = new QMediaPlayer(this);
    m_output = new QAudioOutput(QMediaDevices::defaultAudioOutput(), m_player);
    m_player->setAudioOutput(m_output);
    m_bufferOutput = new QAudioBufferOutput(m_player);
    m_player->setAudioBufferOutput(m_bufferOutput);
    connect(m_bufferOutput, &QAudioBufferOutput::audioBufferReceived, this, [this] {
        if (m_waitingForAudio) {
            m_waitingForAudio = false;
            Q_EMIT audible();
        }
    });
    connect(m_player, &QMediaPlayer::playbackStateChanged, this, [this](QMediaPlayer::PlaybackState state) {
        if (state == QMediaPlayer::StoppedState && !m_switching) {
            setPath({}, {});
        }
        Q_EMIT stateChanged();
    });
    connect(m_player, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error error, const QString &detail) {
        if (error == QMediaPlayer::NoError) {
            return;
        }
        m_waitingForAudio = false;
        setPath({}, {});
        setError(tr("The pronunciation could not be played: %1").arg(detail));
    });
    // Follow the desktop's default output, so connecting speakers or
    // headphones and activating the pronunciation again works.
    auto *devices = new QMediaDevices(this);
    connect(devices, &QMediaDevices::audioOutputsChanged, this, [this] {
        if (m_output) {
            m_output->setDevice(QMediaDevices::defaultAudioOutput());
        }
    });
}

bool AudioPlayer::isPlaying() const
{
    return !m_path.isEmpty();
}

QByteArray AudioPlayer::clip() const
{
    return m_buffer ? m_buffer->data() : QByteArray();
}

void AudioPlayer::play(const QString &path, const QString &variant)
{
    Dictionary *dictionary = Dictionary::instance();
    const std::shared_ptr<const cald::Corpus> corpus = dictionary ? dictionary->sharedCorpus() : nullptr;
    load(path, variant, [corpus, path]() -> QByteArray {
        if (!corpus) {
            return {};
        }
        try {
            return corpus->read(QStringLiteral("sound"), path);
        } catch (const cald::CorpusError &) {
            return {};
        }
    }, tr("The pronunciation “%1” is missing from the dictionary folder.").arg(path.section(u'/', -1)));
}

void AudioPlayer::playFile(const QString &file)
{
    load(file, {}, [file]() -> QByteArray {
        QFile in(file);
        return in.open(QIODevice::ReadOnly) ? in.readAll() : QByteArray();
    }, tr("The recording could not be read. Press Record to record again."));
}

void AudioPlayer::load(const QString &path, const QString &variant, std::function<QByteArray()> reader, const QString &missing)
{
    warmUp();
    // Stop at once: the previous clip must not overlap the new one, even
    // while the new one is still being read.
    stop();
    const quint64 generation = ++m_generation;
    setPath(path, variant);
    clearError();
    if (QMediaDevices::audioOutputs().isEmpty()) {
        setPath({}, {});
        setError(tr("No audio output device is available. Connect speakers or headphones and try again."));
        return;
    }
    const QUrl hint(path.endsWith(u".wav") ? QStringLiteral("take.wav") : QStringLiteral("clip.mp3"));
    QPointer<AudioPlayer> self(this);
    QThreadPool::globalInstance()->start([self, reader = std::move(reader), generation, missing, hint] {
        const QByteArray data = reader();
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, generation, data, missing, hint] {
            if (!self || generation != self->m_generation) {
                return; // a newer activation replaced this one
            }
            if (data.isEmpty()) {
                self->setPath({}, {});
                self->setError(missing);
                return;
            }
            self->startClip(data, hint);
        }, Qt::QueuedConnection);
    });
}

void AudioPlayer::startClip(const QByteArray &data, const QUrl &hint)
{
    // Replacing the source passes through the stopped state; that is not the
    // end of the new clip.
    m_switching = true;
    m_player->setSourceDevice(nullptr);
    m_buffer = std::make_unique<QBuffer>();
    m_buffer->setData(data);
    m_buffer->open(QIODevice::ReadOnly);
    m_waitingForAudio = true;
    m_player->setSourceDevice(m_buffer.get(), hint);
    m_player->play();
    m_switching = false;
    Q_EMIT started();
}

void AudioPlayer::stop()
{
    ++m_generation; // drops a clip that is still being read
    m_waitingForAudio = false;
    if (m_player && m_player->playbackState() != QMediaPlayer::StoppedState) {
        m_player->stop();
    }
    setPath({}, {});
}

void AudioPlayer::clearError()
{
    setError({});
}

void AudioPlayer::autoplay(EntryController *controller)
{
    if (!controller || Settings::autoplay() == Settings::EnumAutoplay::Off) {
        return;
    }
    const auto document = controller->document();
    if (!document) {
        return;
    }
    const QString variant = Settings::autoplay() == Settings::EnumAutoplay::US ? QStringLiteral("US") : QStringLiteral("UK");
    const QString path = cald::autoplayRecording(*document, variant, controller->focusId());
    if (!path.isEmpty()) {
        play(path, variant);
    }
}

void AudioPlayer::setError(const QString &message)
{
    if (m_error != message) {
        m_error = message;
        Q_EMIT errorMessageChanged();
    }
}

void AudioPlayer::setPath(const QString &path, const QString &variant)
{
    if (m_path != path || m_variant != variant) {
        m_path = path;
        m_variant = variant;
        Q_EMIT stateChanged();
    }
}
