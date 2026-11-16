#pragma once
#include <QObject>
#include <QPointer>

class QCommandLineParser;
class KDBusService;
class DesktopControl;

namespace cald::app {
void addActivationOptions(QCommandLineParser &parser);

// Shared by the executable, integration tests and command-latency benchmark.
class Activation : public QObject
{
    Q_OBJECT
public:
    Activation(KDBusService &service, QObject *parent = nullptr);
    void setDesktop(DesktopControl *desktop);
    bool request(const QStringList &arguments);
private:
    QPointer<DesktopControl> m_desktop;
    QStringList m_pending;
};
}
