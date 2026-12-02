#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

#include <memory>

#include "dictionarybackend.h"
#include "indexmanager.h"

namespace cald {
class Corpus;
class Lexicon;
class LookupThread;
class Oed2Data;
class SearchIndex;
}

/*
 * The application's dictionaries: a CALD3 folder and an OED2 source, each
 * with its search index, and which of them is active. One instance, created
 * by the application before QML loads and shared with QML as a singleton.
 *
 * Each configured source has its own backend and index manager. The inactive
 * backend stays open once opened, so switching back is immediate; lookup
 * jobs keep the backend they started with. index(), lexicon() and backend()
 * are the active dictionary's; corpus() is the CALD3 corpus while CALD3 is
 * active and null otherwise, for the services only CALD3 has.
 */
class Dictionary final : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // The active dictionary is ready for lookup.
    Q_PROPERTY(bool ready READ isReady NOTIFY readyChanged FINAL)
    Q_PROPERTY(QString corpusRoot READ corpusRoot NOTIFY sourcesChanged FINAL)
    Q_PROPERTY(QString oedSource READ oedSource NOTIFY sourcesChanged FINAL)
    Q_PROPERTY(bool hasCald READ hasCald NOTIFY sourcesChanged FINAL)
    Q_PROPERTY(bool hasOed READ hasOed NOTIFY sourcesChanged FINAL)
    // Both dictionaries are configured, so the switch command applies.
    Q_PROPERTY(bool canSwitch READ canSwitch NOTIFY sourcesChanged FINAL)
    Q_PROPERTY(Kind activeKind READ activeKind NOTIFY activeChanged FINAL)
    // "CALD3" or "OED2".
    Q_PROPERTY(QString activeName READ activeName NOTIFY activeChanged FINAL)
    Q_PROPERTY(QString activeTitle READ activeTitle NOTIFY activeChanged FINAL)
    // DictionaryBackend::Capabilities of the active dictionary, as an int
    // for QML (see Capability).
    Q_PROPERTY(int capabilities READ capabilities NOTIFY activeChanged FINAL)
    // The active dictionary's index state, error, progress and rebuild.
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY errorMessageChanged FINAL)
    Q_PROPERTY(State state READ state NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString progressStage READ progressStage NOTIFY progressChanged FINAL)
    Q_PROPERTY(qreal progress READ progress NOTIFY progressChanged FINAL)
    // An index build is running while the current index stays in use
    // (Preferences → Search index → Rebuild).
    Q_PROPERTY(bool rebuilding READ isRebuilding NOTIFY stateChanged FINAL)
    // The OED2 disc in use, for the About page ("version 1.13"), or empty.
    Q_PROPERTY(QString oedDiscVersion READ oedDiscVersion NOTIFY sourcesChanged FINAL)
    // A passive message for the window, such as a source that could not be
    // reached at launch; empty when there is none.
    Q_PROPERTY(QString notice READ notice WRITE setNotice NOTIFY noticeChanged FINAL)

public:
    // NoCorpus: the user must choose a dictionary source. Preparing: checking
    // or building the search index. Cancelled: a first build was stopped.
    enum class State { NoCorpus, Preparing, Ready, Cancelled, Failed };
    Q_ENUM(State)
    enum class Kind { Cald3, Oed2 };
    Q_ENUM(Kind)
    // DictionaryBackend::Capability, for QML.
    enum Capability {
        Thesaurus = 0x01,
        AdvancedFilters = 0x02,
        Pictures = 0x04,
        Study = 0x08,
        Exercises = 0x10,
        Audio = 0x20,
        Practice = 0x40,
        Supplements = 0x80,
        FullText = 0x100,
    };
    Q_ENUM(Capability)

    // No default argument: QML must get the existing instance through
    // create(), and Qt prefers a default constructor when there is one.
    explicit Dictionary(QObject *parent);
    ~Dictionary() override;

    static Dictionary *instance();
    static Dictionary *create(QQmlEngine *, QJSEngine *);

    bool isReady() const
    {
        return backend() != nullptr;
    }
    QString corpusRoot() const;
    QString oedSource() const;
    bool hasCald() const
    {
        return !m_sources[0].path.isEmpty();
    }
    bool hasOed() const
    {
        return !m_sources[1].path.isEmpty();
    }
    bool canSwitch() const
    {
        return hasCald() && hasOed();
    }
    Kind activeKind() const
    {
        return m_active;
    }
    QString activeName() const;
    QString activeTitle() const;
    int capabilities() const;
    bool hasCapability(Capability capability) const
    {
        return capabilities() & capability;
    }
    QString errorMessage() const
    {
        return active().error;
    }
    State state() const;
    bool isRebuilding() const;
    QString progressStage() const
    {
        return active().stage;
    }
    qreal progress() const
    {
        return active().progress;
    }
    // Stops a running index build of the active dictionary; resume() starts it again.
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void resume();
    // Builds the active dictionary's search index again (Preferences → Search index).
    Q_INVOKABLE void rebuildIndex();
    // Opens a folder chosen in the folder dialog (a file: URL).
    Q_INVOKABLE void openCorpusUrl(const QUrl &url);
    Q_INVOKABLE void openOedUrl(const QUrl &url);

    // Opens a CALD3 corpus and its index from the cache, building it if
    // needed. It becomes active when no dictionary is, or with `activate`.
    Q_INVOKABLE void openCorpus(const QString &root, bool activate = false);
    // Opens an OED2 source (disc image, folder or OED2.DAT) the same way.
    Q_INVOKABLE void openOed(const QString &path, bool activate = false);
    // Forgets a source (Preferences → Dictionaries → Remove).
    Q_INVOKABLE void removeSource(Kind kind);
    // Makes `kind` the active dictionary; does nothing when it is not
    // configured. switchDictionary() goes to the other one.
    Q_INVOKABLE void switchTo(Kind kind);
    Q_INVOKABLE void switchDictionary();
    // Whether `kind` is configured and its source can be read now.
    Q_INVOKABLE bool reachable(Kind kind) const;
    QString oedDiscVersion() const;
    QString notice() const
    {
        return m_notice;
    }
    void setNotice(const QString &notice)
    {
        if (m_notice != notice) {
            m_notice = notice;
            Q_EMIT noticeChanged();
        }
    }

    // Opens a source with a given index file, synchronously (tests, benchmark).
    bool openCorpusWithIndex(const QString &root, const QString &indexFile);
    bool openOedWithIndex(const QString &source, const QString &indexFile);
    // Installs a ready backend as the source of its kind (tests).
    void installBackend(std::shared_ptr<const cald::DictionaryBackend> backend, bool activate);

    // The active dictionary, or null while it is not ready.
    std::shared_ptr<const cald::DictionaryBackend> backend() const
    {
        return active().backend;
    }
    std::shared_ptr<const cald::DictionaryBackend> backend(Kind kind) const
    {
        return source(kind).backend;
    }
    const cald::Corpus *corpus() const
    {
        return sharedCorpus().get();
    }
    // The CALD3 corpus while CALD3 is active (lookup jobs keep it alive).
    std::shared_ptr<const cald::Corpus> sharedCorpus() const;
    std::shared_ptr<const cald::SearchIndex> index() const;
    // The headword list of the active index (keeps the index alive).
    std::shared_ptr<const cald::Lexicon> lexicon() const;
    cald::LookupThread &lookup()
    {
        return *m_lookup;
    }
    cald::IndexManager *indexManager() const
    {
        return active().manager;
    }

    static Kind kindOf(cald::DictionaryKind kind)
    {
        return kind == cald::DictionaryKind::Oed2 ? Kind::Oed2 : Kind::Cald3;
    }

Q_SIGNALS:
    void readyChanged();
    // The CALD3 corpus that corpus() returns changed: opened, or made
    // available or unavailable by a switch.
    void corpusChanged();
    // A dictionary's source was opened anew (another folder or disc), so
    // positions saved for it no longer apply.
    void sourceReopened(Kind kind);
    void sourcesChanged();
    void activeChanged();
    void errorMessageChanged();
    void stateChanged();
    void progressChanged();
    // A source chosen in the settings could not be used; the previous
    // configuration is kept.
    void sourceRejected(Kind kind, const QString &message);
    void noticeChanged();

private:
    struct Source {
        QString path;
        std::shared_ptr<const cald::DictionaryBackend> backend;
        std::shared_ptr<cald::Corpus> corpus;   // CALD3, opened before its index is ready
        std::shared_ptr<const cald::Oed2Data> data; // OED2, the same
        cald::IndexManager *manager = nullptr;
        QString error;
        QString stage;
        qreal progress = 0;
    };
    Source &source(Kind kind)
    {
        return m_sources[kind == Kind::Oed2 ? 1 : 0];
    }
    const Source &source(Kind kind) const
    {
        return m_sources[kind == Kind::Oed2 ? 1 : 0];
    }
    const Source &active() const
    {
        return source(m_active);
    }
    void setError(Kind kind, const QString &message);
    void indexReady(Kind kind, std::shared_ptr<const cald::SearchIndex> index);
    void startManager(Kind kind);
    void cancelLookups();
    void emitActiveState();

    Source m_sources[2];
    Kind m_active = Kind::Cald3;
    QString m_notice;
    std::unique_ptr<cald::LookupThread> m_lookup;
};
