#include "dictionarycontrol.h"

#include "dictionary.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QWindow>

void DictionaryControl::cancel()
{
    if (Dictionary *dictionary = Dictionary::instance()) {
        dictionary->cancel();
    }
}

void DictionaryControl::resume()
{
    if (Dictionary *dictionary = Dictionary::instance()) {
        dictionary->resume();
    }
}

void DictionaryControl::rebuildIndex()
{
    if (Dictionary *dictionary = Dictionary::instance()) {
        dictionary->rebuildIndex();
    }
}

void DictionaryControl::openCorpusUrl(const QUrl &url)
{
    if (Dictionary *dictionary = Dictionary::instance()) {
        dictionary->openCorpusUrl(url);
    }
}

QString DictionaryControl::clipboardText() const
{
    return QGuiApplication::clipboard()->text().simplified().left(256);
}

void DictionaryControl::copyText(const QString &text) const
{
    QGuiApplication::clipboard()->setText(text);
}

void DictionaryControl::setNonModalWindow(QObject *object) const
{
    if (auto *window = qobject_cast<QWindow *>(object)) {
        const bool visible = window->isVisible();
        if (visible) {
            window->hide();
        }
        window->setModality(Qt::NonModal);
        if (visible) {
            window->show();
        }
    }
}

void DictionaryControl::closeWindow(QObject *object) const
{
    if (auto *window = qobject_cast<QWindow *>(object)) {
        window->close();
    }
}
