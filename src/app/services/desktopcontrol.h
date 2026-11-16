#pragma once

#include <QPointer>
#include <QQuickWindow>
#include <QtQml/qqmlregistration.h>

// One owner for the three windows; corpus, audio and personal data remain
// the application's existing shared services. Clipboard reads are explicit.
class DesktopControl : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickWindow *window MEMBER m_main NOTIFY windowChanged FINAL)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY errorChanged FINAL)
public:
    using QObject::QObject;
    ~DesktopControl() override;
    QString errorMessage() const { return m_error; }
    QQuickWindow *activeWindow() const;
    QQuickWindow *compactWindow(int mode) const;
    Q_INVOKABLE void showMode(int mode);
    Q_INVOKABLE void returnToMain();
    Q_INVOKABLE void showReference(const QString &reference);
    Q_INVOKABLE void shortcutActivated(const QString &activationToken);
    Q_INVOKABLE void lookupClipboard() { activate({}, true, false); }
    void activate(const QString &text, bool clipboard, bool quickfind);
Q_SIGNALS:
    void windowChanged();
    void errorChanged();
private:
    void transfer(QQuickWindow *from, QQuickWindow *to);
    void saveGeometry(QQuickWindow *window, int mode);
    void restoreGeometry(QQuickWindow *window, int mode);
    void lookupWhenReady(QQuickWindow *window, const QString &text);
    QQuickWindow *m_main = nullptr;
    QPointer<QQuickWindow> m_quick;
    QPointer<QQuickWindow> m_super;
    int m_mode = 0;
    quint64 m_request = 0;
    QString m_error;
};

// Exact QML type for commands on the controller passed to a compact window.
// Calling through a QML property could be shadowed and force interpretation.
class DesktopActions : public QObject
{
    Q_OBJECT
    QML_ELEMENT
public:
    using QObject::QObject;
    Q_INVOKABLE void returnToMain(DesktopControl *control) { if (control) control->returnToMain(); }
    Q_INVOKABLE void showReference(DesktopControl *control, const QString &reference) { if (control) control->showReference(reference); }
    Q_INVOKABLE void lookupClipboard(DesktopControl *control) { if (control) control->lookupClipboard(); }
};
