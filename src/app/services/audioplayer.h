#pragma once

#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <memory>

#include "entrycontroller.h"

class QAudioBufferOutput;
class QAudioOutput;
class QBuffer;
class QMediaPlayer;


/*
 * Plays the dictionary's pronunciation recordings. One player and audio
 * output live for the whole session, so the backend is ready before the
 * first activation. Clips are read from the corpus on the thread pool and
 * played from memory; starting a clip stops the previous one first, and a
 * clip still being read is dropped when a newer one is requested.
 */
class AudioPlayer final : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // The recording that is playing (or about to), and its variety.
    Q_PROPERTY(QString path READ path NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString variant READ variant NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool playing READ isPlaying NOTIFY stateChanged FINAL)
    // Why the last activation could not play, for an inline message.
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY errorMessageChanged FINAL)

public:
    explicit AudioPlayer(QObject *parent);
    ~AudioPlayer() override;

    static AudioPlayer *instance();
    static AudioPlayer *create(QQmlEngine *, QJSEngine *);

    QString path() const
    {
        return m_path;
    }
    QString variant() const
    {
        return m_variant;
    }
    bool isPlaying() const;
    QString errorMessage() const
    {
        return m_error;
    }

    // Creates the player and initializes the audio backend. Called once the
    // window is up, so it does not delay launch; play() calls it if needed.
    void warmUp();

    // Plays a recording of the sound collection.
    Q_INVOKABLE void play(const QString &path, const QString &variant = {});
    // Plays a local file (a practice recording).
    void playFile(const QString &file);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void clearError();
    // Plays the autoplay recording of the entry the controller just opened:
    // the first one of the chosen variety (Preferences → Audio) inside the
    // focus element, or the entry's first one when it was opened without a
    // focus. Nothing plays when autoplay is off.
    Q_INVOKABLE void autoplay(EntryController *controller);

    // The bytes handed to the player for the current clip (tests).
    QByteArray clip() const;
    QAudioOutput *output() const
    {
        return m_output;
    }
    QMediaPlayer *player() const
    {
        return m_player;
    }

Q_SIGNALS:
    void stateChanged();
    void errorMessageChanged();
    // The clip is in memory and the player has been told to play it.
    void started();
    // The player delivered the first decoded audio of the current clip.
    void audible();

private:
    void load(const QString &path, const QString &variant, std::function<QByteArray()> reader, const QString &missing);
    void startClip(const QByteArray &data, const QUrl &hint);
    void setError(const QString &message);
    void setPath(const QString &path, const QString &variant);

    QMediaPlayer *m_player = nullptr; // children of this object
    QAudioOutput *m_output = nullptr;
    QAudioBufferOutput *m_bufferOutput = nullptr;
    std::unique_ptr<QBuffer> m_buffer;
    quint64 m_generation = 0;
    bool m_waitingForAudio = false;
    bool m_switching = false;
    QString m_path;
    QString m_variant;
    QString m_error;
};
