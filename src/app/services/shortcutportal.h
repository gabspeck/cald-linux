#pragma once

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QObject>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

struct PortalShortcut { QString id; QVariantMap properties; };
using PortalShortcuts = QList<PortalShortcut>;
Q_DECLARE_METATYPE(PortalShortcut)
Q_DECLARE_METATYPE(PortalShortcuts)
QDBusArgument &operator<<(QDBusArgument &, const PortalShortcut &);
const QDBusArgument &operator>>(const QDBusArgument &, PortalShortcut &);

// Asynchronous XDG GlobalShortcuts session. Nothing reads the clipboard here.
class ShortcutPortal : public QObject
{
    Q_OBJECT
public:
    explicit ShortcutPortal(QObject *parent = nullptr);
    ~ShortcutPortal() override;
    void setEnabled(bool enabled);
    bool enabled() const { return m_enabled; }
    QString state() const { return m_state; }
    QString description() const { return m_description; }
Q_SIGNALS:
    void changed();
    void activated(const QString &activationToken);
private Q_SLOTS:
    void response(uint code, const QVariantMap &results);
    void shortcutActivated(const QDBusObjectPath &session, const QString &id, qulonglong timestamp, const QVariantMap &options);
    void shortcutsChanged(const QDBusObjectPath &session, const PortalShortcuts &shortcuts);
    void sessionClosed();
private:
    void request(bool bind);
    void close();
    void fail(const QString &state, const QString &description);
    void report(const PortalShortcuts &shortcuts);
    void setState(const QString &state, const QString &description);
    QDBusConnection m_bus;
    QTimer m_timeout;
    QString m_request;
    QString m_session;
    QString m_state = QStringLiteral("off");
    QString m_description;
    quint64 m_generation = 0;
    bool m_enabled = false;
    bool m_binding = false;
};

// Several settings views observe the same application session.
class ShortcutControl : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY changed FINAL)
    Q_PROPERTY(QString description READ description NOTIFY changed FINAL)
    Q_PROPERTY(QString state READ state NOTIFY changed FINAL)
public:
    explicit ShortcutControl(QObject *parent = nullptr);
    bool enabled() const;
    void setEnabled(bool enabled);
    QString description() const;
    QString state() const;
    Q_INVOKABLE void retry();
Q_SIGNALS:
    void changed();
    void activated(const QString &activationToken);
};
