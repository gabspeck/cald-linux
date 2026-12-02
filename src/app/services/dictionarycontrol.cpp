#include "dictionarycontrol.h"

#include "dictionary.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QWindow>

DictionaryControl::DictionaryControl(QObject *parent)
    : QObject(parent)
{
    if (Dictionary *dictionary = Dictionary::instance()) {
        connect(dictionary, &Dictionary::sourcesChanged, this, [this] {
            // A source that opened clears the message about an earlier choice.
            m_errors[0].clear();
            m_errors[1].clear();
            Q_EMIT errorsChanged();
            Q_EMIT sourcesChanged();
        });
        connect(dictionary, &Dictionary::sourceRejected, this, [this](Dictionary::Kind kind, const QString &message) {
            m_errors[int(kind)] = message;
            Q_EMIT errorsChanged();
        });
    }
}

QString DictionaryControl::caldSource() const
{
    Dictionary *dictionary = Dictionary::instance();
    return dictionary ? dictionary->corpusRoot() : QString();
}

QString DictionaryControl::oedSource() const
{
    Dictionary *dictionary = Dictionary::instance();
    return dictionary ? dictionary->oedSource() : QString();
}

bool DictionaryControl::caldReachable() const
{
    Dictionary *dictionary = Dictionary::instance();
    return dictionary && dictionary->reachable(Dictionary::Kind::Cald3);
}

bool DictionaryControl::oedReachable() const
{
    Dictionary *dictionary = Dictionary::instance();
    return dictionary && dictionary->reachable(Dictionary::Kind::Oed2);
}

void DictionaryControl::openOedUrl(const QUrl &url)
{
    if (Dictionary *dictionary = Dictionary::instance()) {
        // Added from the settings: offered to switch to, not switched to.
        dictionary->openOed(url.toLocalFile(), !dictionary->hasCald());
    }
}

void DictionaryControl::removeSource(int kind)
{
    if (Dictionary *dictionary = Dictionary::instance()) {
        dictionary->removeSource(Dictionary::Kind(kind));
    }
}

void DictionaryControl::switchDictionary()
{
    if (Dictionary *dictionary = Dictionary::instance()) {
        dictionary->switchDictionary();
    }
}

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
        // From the startup page (nothing configured) it becomes active; from
        // the settings it is added, and active only when OED2 is not.
        dictionary->openCorpus(url.toLocalFile(), !dictionary->hasOed());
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
