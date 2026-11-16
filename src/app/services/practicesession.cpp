#include "practicesession.h"

#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QUuid>

#include "audiocapture.h"
#include "audioplayer.h"

PracticeSession::PracticeSession(QObject *parent)
    : QObject(parent)
{
    m_limit.setSingleShot(true);
    m_limit.setInterval(RecordingLimitMs);
    connect(&m_limit, &QTimer::timeout, this, &PracticeSession::stop);
}

PracticeSession::~PracticeSession()
{
    close();
}

AudioCapture *PracticeSession::capture()
{
    if (!m_capture) {
        m_capture = AudioCapture::create();
        connect(m_capture.get(), &AudioCapture::devicesChanged, this, &PracticeSession::microphoneChanged);
        connect(m_capture.get(), &AudioCapture::finished, this, [this](const QString &file) {
            m_limit.stop();
            if (file.isEmpty() || !QFile::exists(file)) {
                QFile::remove(m_writing);
                m_writing.clear();
                setRecording(false);
                setMessage(tr("The recording could not be saved. Press Record to try again."));
                return;
            }
            if (file != m_writing) {
                QFile::remove(m_writing); // the recorder chose another name
            }
            m_writing.clear();
            m_take = file;
            setRecording(false);
        });
        connect(m_capture.get(), &AudioCapture::failed, this, [this](const QString &reason) {
            m_limit.stop();
            m_capture->release();
            QFile::remove(m_writing);
            m_writing.clear();
            setRecording(false);
            setMessage(tr("%1 Check that a microphone is connected and that applications may use it in your system settings, then press "
                          "Record again.")
                           .arg(reason));
        });
    }
    return m_capture.get();
}

QString PracticeSession::microphone() const
{
    // Empty until a word is practised: listing devices starts the multimedia
    // backend, which must not happen at launch.
    return m_capture ? m_capture->deviceName() : QString();
}

void PracticeSession::begin(const QString &word, const QString &ukPath, const QString &usPath)
{
    close();
    m_word = word;
    m_uk = ukPath;
    m_us = usPath;
    capture(); // lists microphones; opens none
    Q_EMIT wordChanged();
    Q_EMIT microphoneChanged();
}

void PracticeSession::testUk()
{
    if (AudioPlayer *player = AudioPlayer::instance(); player && hasUk()) {
        player->play(m_uk, QStringLiteral("UK"));
    }
}

void PracticeSession::testUs()
{
    if (AudioPlayer *player = AudioPlayer::instance(); player && hasUs()) {
        player->play(m_us, QStringLiteral("US"));
    }
}

void PracticeSession::record()
{
    if (m_recording) {
        stop();
        return;
    }
    if (AudioPlayer *player = AudioPlayer::instance()) {
        player->stop(); // do not record the reference
    }
    deleteTake();
    setMessage({});
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (!QDir().mkpath(folder)) {
        setMessage(tr("The cache folder %1 cannot be written, so the recording cannot be saved.").arg(folder));
        return;
    }
    m_writing = QDir(folder).filePath(QStringLiteral("practice-%1.wav").arg(QUuid::createUuid().toString(QUuid::Id128)));
    setRecording(true);
    m_limit.start();
    capture()->start(m_writing);
}

void PracticeSession::stop()
{
    if (m_recording && m_capture) {
        m_limit.stop();
        m_capture->stop();
    }
}

void PracticeSession::listen()
{
    if (AudioPlayer *player = AudioPlayer::instance(); player && canListen()) {
        player->playFile(m_take);
    }
}

void PracticeSession::close()
{
    m_limit.stop();
    if (m_capture) {
        m_capture->release();
    }
    if (AudioPlayer *player = AudioPlayer::instance(); player && !m_take.isEmpty() && player->path() == m_take) {
        player->stop();
    }
    if (!m_writing.isEmpty()) {
        QFile::remove(m_writing);
        m_writing.clear();
    }
    deleteTake();
    setRecording(false);
    setMessage({});
}

void PracticeSession::setRecording(bool recording)
{
    // canListen depends on the take as well, so always notify.
    m_recording = recording;
    Q_EMIT stateChanged();
}

void PracticeSession::setMessage(const QString &message)
{
    if (m_message != message) {
        m_message = message;
        Q_EMIT messageChanged();
    }
}

void PracticeSession::deleteTake()
{
    if (!m_take.isEmpty()) {
        QFile::remove(m_take);
        m_take.clear();
        Q_EMIT stateChanged();
    }
}
