#pragma once

#include <QObject>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

// The dictionary's commands for QML: an object of an exact type, so its
// method calls compile to C++ (calls on the singleton cannot).
class DictionaryControl : public QObject
{
    Q_OBJECT
    QML_ELEMENT

public:
    using QObject::QObject;

    Q_INVOKABLE void cancel();
    Q_INVOKABLE void resume();
    Q_INVOKABLE void rebuildIndex();
    Q_INVOKABLE void openCorpusUrl(const QUrl &url);
    // Text on the clipboard (for clipboard lookup), trimmed and at most 256
    // characters, as the original's lookup accepted.
    Q_INVOKABLE QString clipboardText() const;
    Q_INVOKABLE void copyText(const QString &text) const;
    // ConfigurationView's desktop window leaves the dictionary usable.
    Q_INVOKABLE void setNonModalWindow(QObject *window) const;
    Q_INVOKABLE void closeWindow(QObject *window) const;
};
