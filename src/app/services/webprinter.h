#pragma once

#include <QObject>
#include <QPointer>
#include <QTemporaryDir>
#include <QtQml/qqmlregistration.h>
#include <memory>

// Chromium prepares a PDF asynchronously; native preview uses prepared
// raster pages, so neither web rendering nor PDF rendering blocks input.
class WebPrinter : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY errorMessageChanged FINAL)
public:
    using QObject::QObject;
    QString errorMessage() const { return m_error; }
    Q_INVOKABLE void preview(QObject *view, const QString &title);
    Q_INVOKABLE void printPrepared(const QString &result);
    // Same Chromium print path, without a physical printer or dialog.
    void exportPdf(QObject *view, const QString &title, const QString &path);
Q_SIGNALS:
    void errorMessageChanged();
    void exported(const QString &path, bool success);
private Q_SLOTS:
    void pdfFinished(const QString &path, bool success);
private:
    void start(QObject *view, const QString &title, const QString &path, bool preview);
    void fail(const QString &message);
    std::shared_ptr<QTemporaryDir> m_temp;
    QPointer<QObject> m_view;
    QString m_path;
    QString m_title;
    QString m_error;
    bool m_preview = false;
};
