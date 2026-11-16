#pragma once

#include <QGuiApplication>
#include <QQuickWindow>

// True when no modal popup or modal window is open in `window`.
inline bool noModalDialogs(QQuickWindow *window)
{
    if (QGuiApplication::modalWindow()) {
        return false;
    }
    for (QObject *object : window->findChildren<QObject *>()) {
        if (object->metaObject()->inherits(&QObject::staticMetaObject) && object->inherits("QQuickPopup") && object->property("opened").toBool()
            && object->property("modal").toBool()) {
            return false;
        }
    }
    return true;
}
