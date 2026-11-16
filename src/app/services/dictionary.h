#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

#include <memory>

#include "indexmanager.h"

namespace cald {
class Corpus;
class Lexicon;
class LookupThread;
class SearchIndex;
}

/*
 * The application's dictionary: the selected corpus, its search index and
 * the lookup thread. One instance, created by the application before QML
 * loads and shared with QML as a singleton.
 */
class Dictionary final : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool ready READ isReady NOTIFY readyChanged FINAL)
    Q_PROPERTY(QString corpusRoot READ corpusRoot NOTIFY corpusChanged FINAL)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY errorMessageChanged FINAL)
    Q_PROPERTY(State state READ state NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString progressStage READ progressStage NOTIFY progressChanged FINAL)
    Q_PROPERTY(qreal progress READ progress NOTIFY progressChanged FINAL)
    // An index build is running while the current index stays in use
    // (Preferences → Search index → Rebuild).
    Q_PROPERTY(bool rebuilding READ isRebuilding NOTIFY stateChanged FINAL)

public:
    // NoCorpus: the user must choose a CALD3 folder. Preparing: checking or
    // building the search index. Cancelled: a first build was stopped.
    enum class State { NoCorpus, Preparing, Ready, Cancelled, Failed };
    Q_ENUM(State)

    // No default argument: QML must get the existing instance through
    // create(), and Qt prefers a default constructor when there is one.
    explicit Dictionary(QObject *parent);
    ~Dictionary() override;

    static Dictionary *instance();
    static Dictionary *create(QQmlEngine *, QJSEngine *);

    bool isReady() const
    {
        return m_corpus && m_index;
    }
    QString corpusRoot() const;
    QString errorMessage() const
    {
        return m_error;
    }
    State state() const;
    bool isRebuilding() const;
    QString progressStage() const
    {
        return m_stage;
    }
    qreal progress() const
    {
        return m_progress;
    }
    // Stops a running index build; resume() starts it again.
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void resume();
    // Builds the search index again (Preferences → Search index).
    Q_INVOKABLE void rebuildIndex();
    // Opens a folder chosen in the folder dialog (a file: URL).
    Q_INVOKABLE void openCorpusUrl(const QUrl &url);

    // Opens a corpus and its index from the cache, building it if needed.
    Q_INVOKABLE void openCorpus(const QString &root);
    // Opens a corpus with a given index file, synchronously (tests, benchmark).
    bool openCorpusWithIndex(const QString &root, const QString &indexFile);

    const cald::Corpus *corpus() const
    {
        return m_corpus.get();
    }
    // For lookup jobs, which keep the corpus alive while they read it.
    std::shared_ptr<const cald::Corpus> sharedCorpus() const
    {
        return m_corpus;
    }
    std::shared_ptr<const cald::SearchIndex> index() const
    {
        return m_index;
    }
    // The headword list of the open index (keeps the index alive).
    std::shared_ptr<const cald::Lexicon> lexicon() const
    {
        return m_lexicon;
    }
    cald::LookupThread &lookup()
    {
        return *m_lookup;
    }
    cald::IndexManager *indexManager() const
    {
        return m_manager;
    }

Q_SIGNALS:
    void readyChanged();
    void corpusChanged();
    void errorMessageChanged();
    void stateChanged();
    void progressChanged();

private:
    void setError(const QString &message);
    void indexReady(std::shared_ptr<const cald::SearchIndex> index);

    std::shared_ptr<cald::Corpus> m_corpus;
    std::shared_ptr<const cald::SearchIndex> m_index;
    std::shared_ptr<const cald::Lexicon> m_lexicon;
    std::unique_ptr<cald::LookupThread> m_lookup;
    cald::IndexManager *m_manager = nullptr;
    QString m_error;
    QString m_stage;
    qreal m_progress = 0;
};
