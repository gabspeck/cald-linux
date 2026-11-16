#include <QDBusMessage>
#include <QDBusVirtualObject>
#include <QSignalSpy>
#include <QTest>
#include <QTemporaryDir>
#include "shortcutportal.h"
#include "cald3settings.h"

namespace {
const QString service = QStringLiteral("org.freedesktop.portal.Desktop");
const QString path = QStringLiteral("/org/freedesktop/portal/desktop");
const QString interface = QStringLiteral("org.freedesktop.portal.GlobalShortcuts");
}

class MockPortal : public QDBusVirtualObject
{
    Q_OBJECT
public:
    uint bindCode = 0;
    int closed = 0;
    int bindings = 0;
    bool signatureCorrect = false;
    QString session;
    QString registeredId;
    QString introspect(const QString &) const override { return QString(); }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &bus) override
    {
        if (message.member() == u"Register") {
            registeredId = message.arguments().at(0).toString();
            return bus.send(message.createReply());
        }
        if (message.member() == u"Close") { ++closed; return bus.send(message.createReply()); }
        const bool bind = message.member() == u"BindShortcuts";
        if (!bind && message.member() != u"CreateSession") return false;
        const auto options = qdbus_cast<QVariantMap>(message.arguments().last());
        QString sender = message.service().mid(1);
        sender.replace(u'.', u'_');
        const QString handle = path + QStringLiteral("/request/") + sender + u'/' + options.value(QStringLiteral("handle_token")).toString();
        QVariantMap results;
        if (bind) {
            ++bindings;
            const auto shortcuts = qdbus_cast<PortalShortcuts>(message.arguments().at(1));
            signatureCorrect = message.signature() == u"oa(sa{sv})sa{sv}" && shortcuts.size() == 1
                && shortcuts.first().id == u"lookup-clipboard" && !shortcuts.first().properties.value(QStringLiteral("description")).toString().isEmpty();
            results.insert(QStringLiteral("shortcuts"), QVariant::fromValue(PortalShortcuts{{QStringLiteral("lookup-clipboard"),
                {{QStringLiteral("trigger_description"), QStringLiteral("Ctrl+Alt+L")}}}}));
        } else {
            session = path + QStringLiteral("/session/") + sender + u'/' + options.value(QStringLiteral("session_handle_token")).toString();
            results.insert(QStringLiteral("session_handle"), session);
        }
        auto response = QDBusMessage::createSignal(handle, QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"));
        response << QVariant::fromValue(bind ? bindCode : uint(0)) << results;
        // An immediate Response, even before the method reply, must work.
        bus.send(response);
        return bus.send(message.createReply(QVariant::fromValue(QDBusObjectPath(handle))));
    }
    void activate(const QString &handle, const QString &id = QStringLiteral("lookup-clipboard"))
    {
        auto message = QDBusMessage::createSignal(path, interface, QStringLiteral("Activated"));
        message << QVariant::fromValue(QDBusObjectPath(handle)) << id << QVariant::fromValue(qulonglong(123))
                << QVariantMap{{QStringLiteral("activation_token"), QStringLiteral("test-token")}};
        QDBusConnection::sessionBus().send(message);
    }
};

class ShortcutPortalTest : public QObject
{
    Q_OBJECT
    MockPortal m_mock;
private Q_SLOTS:
    void init()
    {
        QVERIFY(QDBusConnection::sessionBus().registerService(service));
        QVERIFY(QDBusConnection::sessionBus().registerVirtualObject(path, &m_mock, QDBusConnection::SubPath));
        m_mock.bindCode = 0;
        m_mock.bindings = 0;
        m_mock.closed = 0;
    }
    void cleanup()
    {
        QDBusConnection::sessionBus().unregisterObject(path, QDBusConnection::UnregisterTree);
        QDBusConnection::sessionBus().unregisterService(service);
        QCoreApplication::processEvents();
    }
    void grantedAndActivatedOnlyForOurSession()
    {
        ShortcutPortal portal;
        QSignalSpy activated(&portal, &ShortcutPortal::activated);
        portal.setEnabled(true);
        QTRY_COMPARE(portal.state(), QStringLiteral("registered"));
        QVERIFY(m_mock.signatureCorrect);
        QCOMPARE(m_mock.registeredId, QStringLiteral("io.gabriels.cald3"));
        QCOMPARE(m_mock.bindings, 1);
        QVERIFY(portal.description().contains(QStringLiteral("Ctrl+Alt+L")));
        m_mock.activate(QStringLiteral("/unrelated/session"));
        m_mock.activate(m_mock.session, QStringLiteral("other-shortcut"));
        QTest::qWait(30);
        QCOMPARE(activated.size(), 0);
        m_mock.activate(m_mock.session);
        QTRY_COMPARE(activated.size(), 1);
        QCOMPARE(activated.first().first().toString(), QStringLiteral("test-token"));
        portal.setEnabled(false);
        QTRY_VERIFY(m_mock.closed > 0);
        m_mock.activate(m_mock.session);
        QTest::qWait(30);
        QCOMPARE(activated.size(), 1);
        QCOMPARE(portal.state(), QStringLiteral("off"));
    }
    void deniedExplainsTheLauncherFallback()
    {
        m_mock.bindCode = 1;
        ShortcutPortal portal;
        portal.setEnabled(true);
        QTRY_COMPARE(portal.state(), QStringLiteral("denied"));
        QVERIFY(portal.description().contains(QStringLiteral("cald --clipboard --quickfind")));
        QTRY_VERIFY(m_mock.closed > 0);
        QCOMPARE(m_mock.bindings, 1); // unrelated settings changes must not retry
        portal.setEnabled(true);
        QTest::qWait(30);
        QCOMPARE(m_mock.bindings, 1);
    }
    void missingPortalExplainsTheLauncherFallback()
    {
        QDBusConnection::sessionBus().unregisterService(service);
        ShortcutPortal portal;
        portal.setEnabled(true);
        QTRY_COMPARE(portal.state(), QStringLiteral("unavailable"));
        QVERIFY(portal.description().contains(QStringLiteral("cald --clipboard --quickfind")));
        QCOMPARE(m_mock.bindings, 0);
    }
    void closedSessionBecomesUnavailable()
    {
        ShortcutPortal portal;
        portal.setEnabled(true);
        QTRY_COMPARE(portal.state(), QStringLiteral("registered"));
        auto closed = QDBusMessage::createSignal(m_mock.session, QStringLiteral("org.freedesktop.portal.Session"), QStringLiteral("Closed"));
        QDBusConnection::sessionBus().send(closed);
        QTRY_COMPARE(portal.state(), QStringLiteral("unavailable"));
    }
    void resettingPreferencesClosesTheSharedSession()
    {
        ShortcutControl control;
        control.setEnabled(true);
        QTRY_COMPARE(control.state(), QStringLiteral("registered"));
        Settings::self()->setDefaults();
        Settings::self()->save();
        QTRY_VERIFY(!control.enabled());
        QCOMPARE(control.state(), QStringLiteral("off"));
    }
};
int main(int argc, char **argv)
{
    QTemporaryDir isolated;
    qputenv("XDG_CONFIG_HOME", isolated.path().toLocal8Bit());
    QCoreApplication app(argc, argv);
    ShortcutPortalTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "tst_shortcutportal.moc"
