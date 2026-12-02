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
    // The configured sources, whether each can be read now, and why the
    // last choice of each was refused (shown in place, never in a dialog).
    Q_PROPERTY(QString caldSource READ caldSource NOTIFY sourcesChanged FINAL)
    Q_PROPERTY(QString oedSource READ oedSource NOTIFY sourcesChanged FINAL)
    Q_PROPERTY(bool caldReachable READ caldReachable NOTIFY sourcesChanged FINAL)
    Q_PROPERTY(bool oedReachable READ oedReachable NOTIFY sourcesChanged FINAL)
    Q_PROPERTY(QString caldError READ caldError NOTIFY errorsChanged FINAL)
    Q_PROPERTY(QString oedError READ oedError NOTIFY errorsChanged FINAL)

public:
    explicit DictionaryControl(QObject *parent = nullptr);

    QString caldSource() const;
    QString oedSource() const;
    bool caldReachable() const;
    bool oedReachable() const;
    QString caldError() const
    {
        return m_errors[0];
    }
    QString oedError() const
    {
        return m_errors[1];
    }

    Q_INVOKABLE void cancel();
    Q_INVOKABLE void resume();
    Q_INVOKABLE void rebuildIndex();
    Q_INVOKABLE void openCorpusUrl(const QUrl &url);
    // An OED2 disc image, OED2.DAT or a mounted disc's folder.
    Q_INVOKABLE void openOedUrl(const QUrl &url);
    // Forgets a source (a Dictionary::Kind).
    Q_INVOKABLE void removeSource(int kind);
    // Makes the other configured dictionary active (the switch command).
    Q_INVOKABLE void switchDictionary();
    // Text on the clipboard (for clipboard lookup), trimmed and at most 256
    // characters, as the original's lookup accepted.
    Q_INVOKABLE QString clipboardText() const;
    Q_INVOKABLE void copyText(const QString &text) const;
    // ConfigurationView's desktop window leaves the dictionary usable.
    Q_INVOKABLE void setNonModalWindow(QObject *window) const;
    Q_INVOKABLE void closeWindow(QObject *window) const;

Q_SIGNALS:
    void sourcesChanged();
    void errorsChanged();

private:
    QString m_errors[2];
};
