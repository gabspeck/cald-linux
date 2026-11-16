#include "audiocapture.h"

#include <QAudioDevice>
#include <QAudioInput>
#include <QCoreApplication>
#include <QMediaCaptureSession>
#include <QMediaDevices>
#include <QMediaFormat>
#include <QMediaRecorder>
#include <QPermissions>
#include <QUrl>

namespace {

AudioCapture::Factory &factory()
{
    static AudioCapture::Factory instance;
    return instance;
}

QAudioDevice microphone()
{
    const QAudioDevice preferred = QMediaDevices::defaultAudioInput();
    if (!preferred.isNull()) {
        return preferred;
    }
    const auto inputs = QMediaDevices::audioInputs();
    return inputs.isEmpty() ? QAudioDevice() : inputs.constFirst();
}

// The desktop's microphone through Qt Multimedia. The capture session exists
// only while recording, so no microphone is open otherwise.
class QtAudioCapture final : public AudioCapture
{
public:
    QtAudioCapture()
    {
        connect(&m_devices, &QMediaDevices::audioInputsChanged, this, &AudioCapture::devicesChanged);
    }
    ~QtAudioCapture() override
    {
        release();
    }

    QString deviceName() const override
    {
        return microphone().description();
    }

    void start(const QString &file) override
    {
        release();
#if QT_CONFIG(permissions)
        if (qApp->checkPermission(QMicrophonePermission{}) == Qt::PermissionStatus::Denied) {
            Q_EMIT failed(tr("Access to the microphone is denied."));
            return;
        }
#endif
        const QAudioDevice device = microphone();
        if (device.isNull()) {
            Q_EMIT failed(tr("No microphone is connected."));
            return;
        }
        m_session = std::make_unique<QMediaCaptureSession>();
        m_input = new QAudioInput(device, m_session.get());
        m_session->setAudioInput(m_input);
        m_recorder = new QMediaRecorder(m_session.get());
        m_session->setRecorder(m_recorder);
        // The original recorder's settings (Init(16,1,22050,10)).
        QMediaFormat format(QMediaFormat::Wave);
        format.setAudioCodec(QMediaFormat::AudioCodec::Wave);
        m_recorder->setMediaFormat(format);
        m_recorder->setAudioSampleRate(22050);
        m_recorder->setAudioChannelCount(1);
        m_recorder->setEncodingMode(QMediaRecorder::ConstantQualityEncoding);
        m_recorder->setOutputLocation(QUrl::fromLocalFile(file));
        connect(m_recorder, &QMediaRecorder::recorderStateChanged, this, [this](QMediaRecorder::RecorderState state) {
            if (state == QMediaRecorder::StoppedState && m_started && !m_failed) {
                m_started = false;
                Q_EMIT finished(m_recorder->actualLocation().toLocalFile());
            } else if (state == QMediaRecorder::RecordingState) {
                m_started = true;
            }
        });
        connect(m_recorder, &QMediaRecorder::errorOccurred, this, [this](QMediaRecorder::Error error, const QString &message) {
            if (error == QMediaRecorder::NoError || m_failed) {
                return;
            }
            m_failed = true;
            m_started = false;
            Q_EMIT failed(message.isEmpty() ? tr("The microphone could not be used.") : message);
        });
        m_failed = false;
        m_started = false;
        m_recorder->record();
    }

    void stop() override
    {
        if (m_recorder && m_recorder->recorderState() != QMediaRecorder::StoppedState) {
            m_recorder->stop();
        }
    }

    void release() override
    {
        if (m_recorder) {
            m_recorder->disconnect(this);
            m_recorder->stop();
        }
        m_recorder = nullptr;
        m_input = nullptr;
        m_session.reset();
        m_started = false;
    }

private:
    QMediaDevices m_devices;
    std::unique_ptr<QMediaCaptureSession> m_session;
    QAudioInput *m_input = nullptr;       // child of the session
    QMediaRecorder *m_recorder = nullptr; // child of the session
    bool m_started = false;
    bool m_failed = false;
};

}

std::unique_ptr<AudioCapture> AudioCapture::create()
{
    if (factory()) {
        return factory()();
    }
    return std::make_unique<QtAudioCapture>();
}

void AudioCapture::setFactory(Factory replacement)
{
    factory() = std::move(replacement);
}
