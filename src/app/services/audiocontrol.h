#pragma once

#include <QObject>
#include <QtQml/qqmlregistration.h>

#include "audioplayer.h"

// The audio player's commands for QML: an object of an exact type, so its
// method calls compile to C++ (calls on the singleton cannot).
class AudioControl : public QObject
{
    Q_OBJECT
    QML_ELEMENT

public:
    using QObject::QObject;

    Q_INVOKABLE void clearError()
    {
        if (AudioPlayer *player = AudioPlayer::instance()) {
            player->clearError();
        }
    }
    Q_INVOKABLE void autoplay(EntryController *controller)
    {
        if (AudioPlayer *player = AudioPlayer::instance()) {
            player->autoplay(controller);
        }
    }
};
