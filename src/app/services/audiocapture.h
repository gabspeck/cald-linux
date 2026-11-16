#pragma once

#include <QObject>

#include <functional>
#include <memory>

/*
 * Records the user's voice to a file. The application uses the desktop's
 * microphone through Qt Multimedia; tests install a substitute with
 * setFactory(), since there is no fake capture device in Qt.
 */
class AudioCapture : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;

    // The microphone Record would use, or empty when none is connected.
    virtual QString deviceName() const = 0;
    // Starts writing 16-bit mono WAV at 22,050 Hz to `file`.
    virtual void start(const QString &file) = 0;
    // Stops recording; finished() follows once the file is complete.
    virtual void stop() = 0;
    // Stops recording and releases the device without waiting for the file.
    virtual void release() = 0;

    using Factory = std::function<std::unique_ptr<AudioCapture>()>;
    static std::unique_ptr<AudioCapture> create();
    // Replaces the Qt Multimedia capture (tests). An empty factory restores it.
    static void setFactory(Factory factory);

Q_SIGNALS:
    void finished(const QString &file);
    // Capture could not start or stopped with an error (device lost, access
    // denied). Recording has stopped.
    void failed(const QString &message);
    // Microphones were connected, removed or changed.
    void devicesChanged();
};
