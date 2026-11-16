#include "watchdog.h"

Q_LOGGING_CATEGORY(lcWatchdog, "cald3.watchdog")

namespace cald {

QString describeEvent(const QObject *receiver, const QEvent *event)
{
    const char *type = QMetaEnum::fromType<QEvent::Type>().valueToKey(event->type());
    QString text = type ? QString::fromLatin1(type) : QStringLiteral("QEvent(%1)").arg(int(event->type()));
    text += QStringLiteral(" to ") + QString::fromLatin1(receiver->metaObject()->className());
    if (!receiver->objectName().isEmpty()) {
        text += u" \"" + receiver->objectName() + u'"';
    }
    return text;
}

}
