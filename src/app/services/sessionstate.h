#pragma once

#include <KSharedConfig>
#include <QPointer>
#include <QQuickWindow>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include "entrycontroller.h"
#include "personallibrary.h"

class SessionState : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(EntryController *controller READ controller WRITE setController NOTIFY controllerChanged FINAL)
    Q_PROPERTY(QQuickWindow *window READ window WRITE setWindow NOTIFY windowChanged FINAL)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged FINAL)
    // The OED2 search scope (Full text when true), kept across restarts.
    Q_PROPERTY(bool fullText READ fullText WRITE setFullText NOTIFY fullTextChanged FINAL)
    Q_PROPERTY(bool restored READ restored NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY stateChanged FINAL)
public:
    explicit SessionState(QObject *parent = nullptr);
    ~SessionState() override;
    EntryController *controller() const { return m_controller; }
    QQuickWindow *window() const { return m_window; }
    void setController(EntryController *controller);
    void setWindow(QQuickWindow *window);
    QString query() const { return m_query; }
    bool fullText() const { return m_fullText; }
    void setFullText(bool fullText);
    void setQuery(const QString &query);
    bool restored() const { return m_bound && !m_restoring; }
    QString errorMessage() const { return m_error; }
    Q_INVOKABLE void initialize();
    Q_INVOKABLE void flush();
Q_SIGNALS:
    void controllerChanged();
    void windowChanged();
    void queryChanged();
    void stateChanged();
    void restoreQuery(const QString &query);
    void restoreFullText(bool fullText);
    void fullTextChanged();
private Q_SLOTS:
    void scheduleSave();
private:
    void tryRestore();
    void observeScroll();
    void captureGeometry();
    KSharedConfig::Ptr m_config;
    QPointer<EntryController> m_controller;
    QPointer<QQuickWindow> m_window;
    QPointer<QQuickItem> m_flickable;
    QPointer<PersonalLibrary> m_library;
    QTimer m_save;
    QByteArray m_identity;
    qint64 m_corpus = 0;
    quint64 m_epoch = 0;
    quint64 m_activity = 0;
    QVariantMap m_history;
    bool m_fullText = false;
    bool m_historyLoaded = false; // the saved history was restored this session
    void restoreOtherReading();
    QVariantMap m_geometry;
    QString m_query;
    QString m_error;
    bool m_initialized = false;
    bool m_presented = false;
    bool m_bound = false;
    bool m_restoring = false;
    bool m_applying = false;
    bool m_historyDirty = false;
    bool m_geometryDirty = false;
};
