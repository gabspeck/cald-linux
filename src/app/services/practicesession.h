#pragma once

#include <QObject>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <memory>

class AudioCapture;

/*
 * Pronunciation practice for one word: Test UK and Test US play the
 * recordings next to the entry's microphone icon; Record, Stop and Listen
 * capture and replay the user's voice. No microphone is opened before
 * Record. Capture stops after ten seconds, on Stop, on Record pressed again,
 * or on close(), which also deletes the recording.
 */
class PracticeSession : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString word READ word NOTIFY wordChanged FINAL)
    Q_PROPERTY(bool hasUk READ hasUk NOTIFY wordChanged FINAL)
    Q_PROPERTY(bool hasUs READ hasUs NOTIFY wordChanged FINAL)
    Q_PROPERTY(bool recording READ isRecording NOTIFY stateChanged FINAL)
    // A finished take can be replayed.
    Q_PROPERTY(bool canListen READ canListen NOTIFY stateChanged FINAL)
    // The microphone Record will use, or empty when none is connected.
    Q_PROPERTY(QString microphone READ microphone NOTIFY microphoneChanged FINAL)
    // Why recording failed, and how to retry; empty when there is nothing to say.
    Q_PROPERTY(QString message READ message NOTIFY messageChanged FINAL)

public:
    explicit PracticeSession(QObject *parent = nullptr);
    ~PracticeSession() override;

    static constexpr int RecordingLimitMs = 10000;
    // Shortens the ten-second limit (tests).
    void setRecordingLimit(int ms)
    {
        m_limit.setInterval(ms);
    }

    QString word() const
    {
        return m_word;
    }
    bool hasUk() const
    {
        return !m_uk.isEmpty();
    }
    bool hasUs() const
    {
        return !m_us.isEmpty();
    }
    bool isRecording() const
    {
        return m_recording;
    }
    bool canListen() const
    {
        return !m_recording && !m_take.isEmpty();
    }
    QString microphone() const;
    QString message() const
    {
        return m_message;
    }
    // The finished take (tests).
    QString takeFile() const
    {
        return m_take;
    }

    // Starts practising a word: the source `pword` and its recordings.
    Q_INVOKABLE void begin(const QString &word, const QString &ukPath, const QString &usPath);
    Q_INVOKABLE void testUk();
    Q_INVOKABLE void testUs();
    // Starts recording, or stops it when recording (the original's toggle).
    Q_INVOKABLE void record();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void listen();
    // Stops capture, releases the microphone and deletes the recording.
    Q_INVOKABLE void close();

Q_SIGNALS:
    void wordChanged();
    void stateChanged();
    void microphoneChanged();
    void messageChanged();

private:
    AudioCapture *capture();
    void setRecording(bool recording);
    void setMessage(const QString &message);
    void deleteTake();

    std::unique_ptr<AudioCapture> m_capture; // created on first use; opens no device
    QTimer m_limit;
    QString m_word;
    QString m_uk;
    QString m_us;
    QString m_take;    // finished recording
    QString m_writing; // file being recorded
    QString m_message;
    bool m_recording = false;
};
