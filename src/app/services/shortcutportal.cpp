#include "shortcutportal.h"

#include <QCoreApplication>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QPointer>
#include <QUuid>

#include "cald3config.h"
#include "cald3settings.h"

namespace {
const QString service = QStringLiteral("org.freedesktop.portal.Desktop");
const QString path = QStringLiteral("/org/freedesktop/portal/desktop");
const QString interface = QStringLiteral("org.freedesktop.portal.GlobalShortcuts");
const QString requestInterface = QStringLiteral("org.freedesktop.portal.Request");
const QString sessionInterface = QStringLiteral("org.freedesktop.portal.Session");
const QString shortcutId = QStringLiteral("lookup-clipboard");
QString token() { return QStringLiteral("cald_") + QUuid::createUuid().toString(QUuid::Id128); }
QString fallback() { return QObject::tr("Bind ‘cald --clipboard --quickfind’ to a key in your desktop’s keyboard settings."); }
ShortcutPortal *sharedPortal()
{
    static QPointer<ShortcutPortal> portal;
    if (!portal) {
        portal = new ShortcutPortal(qApp);
        portal->setEnabled(Settings::globalShortcut());
        QObject::connect(Settings::self(), &KCoreConfigSkeleton::configChanged, portal, [current = portal] {
            if (current) current->setEnabled(Settings::globalShortcut());
        });
    }
    return portal;
}
}

QDBusArgument &operator<<(QDBusArgument &arg, const PortalShortcut &shortcut)
{
    arg.beginStructure(); arg << shortcut.id << shortcut.properties; arg.endStructure(); return arg;
}
const QDBusArgument &operator>>(const QDBusArgument &arg, PortalShortcut &shortcut)
{
    arg.beginStructure(); arg >> shortcut.id >> shortcut.properties; arg.endStructure(); return arg;
}

ShortcutPortal::ShortcutPortal(QObject *parent) : QObject(parent), m_bus(QDBusConnection::sessionBus())
{
    qDBusRegisterMetaType<PortalShortcut>();
    qDBusRegisterMetaType<PortalShortcuts>();
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(120000); // a user may be reading the portal dialog
    connect(&m_timeout, &QTimer::timeout, this, [this] { fail(QStringLiteral("unavailable"), tr("The shortcut request timed out.")); });
    m_bus.connect(service, path, interface, QStringLiteral("Activated"), this,
                  SLOT(shortcutActivated(QDBusObjectPath,QString,qulonglong,QVariantMap)));
    m_bus.connect(service, path, interface, QStringLiteral("ShortcutsChanged"), this,
                  SLOT(shortcutsChanged(QDBusObjectPath,PortalShortcuts)));
    auto *watcher = new QDBusServiceWatcher(service, m_bus, QDBusServiceWatcher::WatchForUnregistration, this);
    connect(watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this] {
        if (m_enabled) fail(QStringLiteral("unavailable"), tr("The global shortcut service stopped."));
    });
}

ShortcutPortal::~ShortcutPortal() { close(); }

void ShortcutPortal::setState(const QString &state, const QString &description)
{
    m_state = state;
    m_description = description;
    Q_EMIT changed();
}

void ShortcutPortal::setEnabled(bool enabled)
{
    if (enabled == m_enabled) return;
    m_enabled = enabled;
    close();
    if (!enabled) { setState(QStringLiteral("off"), fallback()); return; }
    setState(QStringLiteral("registering"), tr("Registering the clipboard lookup shortcut…"));
    if (!m_bus.isConnected()) { fail(QStringLiteral("unavailable"), tr("No desktop session bus is available.")); return; }
    // Host applications identify their desktop entry; older portals can omit
    // Registry and still support GlobalShortcuts.
    auto call = QDBusMessage::createMethodCall(service, path, QStringLiteral("org.freedesktop.host.portal.Registry"), QStringLiteral("Register"));
    call << QStringLiteral(CALD3_APP_ID) << QVariantMap();
    const quint64 generation = m_generation;
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(call, 5000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, generation](QDBusPendingCallWatcher *finished) {
        finished->deleteLater();
        if (m_enabled && generation == m_generation) request(false);
    });
}

void ShortcutPortal::close()
{
    ++m_generation;
    m_timeout.stop();
    if (!m_request.isEmpty()) {
        m_bus.disconnect(service, m_request, requestInterface, QStringLiteral("Response"), this, SLOT(response(uint,QVariantMap)));
        m_bus.asyncCall(QDBusMessage::createMethodCall(service, m_request, requestInterface, QStringLiteral("Close")));
        m_request.clear();
    }
    if (!m_session.isEmpty()) {
        m_bus.disconnect(service, m_session, sessionInterface, QStringLiteral("Closed"), this, SLOT(sessionClosed()));
        m_bus.asyncCall(QDBusMessage::createMethodCall(service, m_session, sessionInterface, QStringLiteral("Close")));
        m_session.clear();
    }
}

void ShortcutPortal::fail(const QString &state, const QString &description)
{
    close();
    setState(state, description + u' ' + fallback());
}

void ShortcutPortal::request(bool bind)
{
    m_binding = bind;
    const QString handle = token();
    QString sender = m_bus.baseService().mid(1);
    sender.replace(u'.', u'_');
    m_request = path + QStringLiteral("/request/") + sender + u'/' + handle;
    // Subscribe before the call, including for a portal that responds before
    // its method reply reaches us.
    m_bus.connect(service, m_request, requestInterface, QStringLiteral("Response"), this, SLOT(response(uint,QVariantMap)));
    QVariantMap options{{QStringLiteral("handle_token"), handle}};
    auto call = QDBusMessage::createMethodCall(service, path, interface, bind ? QStringLiteral("BindShortcuts") : QStringLiteral("CreateSession"));
    if (bind) {
        const PortalShortcuts shortcuts{{shortcutId, {{QStringLiteral("description"), tr("Look up the clipboard in QUICKfind")},
                                                       {QStringLiteral("preferred_trigger"), QStringLiteral("CTRL+ALT+l")}}}};
        call << QVariant::fromValue(QDBusObjectPath(m_session)) << QVariant::fromValue(shortcuts) << QString() << options;
    } else {
        options.insert(QStringLiteral("session_handle_token"), token());
        call << options;
    }
    m_timeout.start();
    const QString expected = m_request;
    const quint64 generation = m_generation;
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(call, 10000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, expected, generation](QDBusPendingCallWatcher *finished) {
        const QDBusPendingReply<QDBusObjectPath> reply = *finished;
        finished->deleteLater();
        if (generation != m_generation || m_request != expected) return;
        if (reply.isError()) { fail(QStringLiteral("unavailable"), tr("This desktop could not register a global shortcut.")); return; }
        if (reply.value().path() != expected) {
            m_bus.disconnect(service, expected, requestInterface, QStringLiteral("Response"), this, SLOT(response(uint,QVariantMap)));
            m_request = reply.value().path();
            m_bus.connect(service, m_request, requestInterface, QStringLiteral("Response"), this, SLOT(response(uint,QVariantMap)));
        }
    });
}

void ShortcutPortal::response(uint code, const QVariantMap &results)
{
    m_timeout.stop();
    m_bus.disconnect(service, m_request, requestInterface, QStringLiteral("Response"), this, SLOT(response(uint,QVariantMap)));
    m_request.clear();
    if (!m_enabled) return;
    if (code != 0) { fail(QStringLiteral("denied"), tr("The desktop declined the global shortcut.")); return; }
    if (!m_binding) {
        // The portal specifies a string here, despite its object-path content.
        m_session = results.value(QStringLiteral("session_handle")).toString();
        if (!m_session.startsWith(path + u'/')) { fail(QStringLiteral("unavailable"), tr("The portal returned an invalid session.")); return; }
        m_bus.connect(service, m_session, sessionInterface, QStringLiteral("Closed"), this, SLOT(sessionClosed()));
        request(true);
    } else {
        report(qdbus_cast<PortalShortcuts>(results.value(QStringLiteral("shortcuts"))));
    }
}

void ShortcutPortal::report(const PortalShortcuts &shortcuts)
{
    for (const auto &shortcut : shortcuts) {
        if (shortcut.id != shortcutId) continue;
        const QString trigger = shortcut.properties.value(QStringLiteral("trigger_description")).toString();
        setState(QStringLiteral("registered"), trigger.isEmpty() ? tr("Clipboard lookup is registered. Assign a key in your desktop’s keyboard settings.")
            : tr("Copy a word, then press %1 to look it up in QUICKfind.").arg(trigger));
        return;
    }
    fail(QStringLiteral("denied"), tr("The desktop did not bind clipboard lookup."));
}

void ShortcutPortal::shortcutActivated(const QDBusObjectPath &session, const QString &id, qulonglong, const QVariantMap &options)
{
    if (m_enabled && m_state == u"registered" && session.path() == m_session && id == shortcutId)
        Q_EMIT activated(options.value(QStringLiteral("activation_token")).toString());
}
void ShortcutPortal::shortcutsChanged(const QDBusObjectPath &session, const PortalShortcuts &shortcuts)
{
    if (session.path() == m_session && m_enabled) report(shortcuts);
}
void ShortcutPortal::sessionClosed()
{
    m_session.clear();
    if (m_enabled) fail(QStringLiteral("unavailable"), tr("The desktop closed the global shortcut session."));
}

ShortcutControl::ShortcutControl(QObject *parent) : QObject(parent)
{
    connect(sharedPortal(), &ShortcutPortal::changed, this, &ShortcutControl::changed);
    connect(sharedPortal(), &ShortcutPortal::activated, this, &ShortcutControl::activated);
}
bool ShortcutControl::enabled() const { return sharedPortal()->enabled(); }
QString ShortcutControl::state() const { return sharedPortal()->state(); }
QString ShortcutControl::description() const { return sharedPortal()->description(); }
void ShortcutControl::setEnabled(bool enabled)
{
    Settings::setGlobalShortcut(enabled);
    Settings::self()->save();
    sharedPortal()->setEnabled(enabled);
}
void ShortcutControl::retry() { if (enabled()) { sharedPortal()->setEnabled(false); sharedPortal()->setEnabled(true); } }
