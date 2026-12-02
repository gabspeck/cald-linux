#include "dictionary.h"

#include <QFileInfo>
#include <QGuiApplication>

#include "cald3settings.h"
#include "corpus.h"
#include "corpuserror.h"
#include "corpuslocation.h"
#include "entrydocument.h"
#include "lexicon.h"
#include "lookupthread.h"
#include "oed2data.h"
#include "oed2index.h"
#include "oed2source.h"
#include "searchindex.h"

namespace {
Dictionary *s_instance = nullptr;
}

Dictionary::Dictionary(QObject *parent)
    : QObject(parent)
    , m_lookup(std::make_unique<cald::LookupThread>())
{
    Q_ASSERT(!s_instance);
    s_instance = this;
    // Fonts and shaping warmed once, so the first entry does not pay for them.
    cald::EntryStyle style;
    style.font = QGuiApplication::font();
    m_lookup->submit(cald::LookupThread::Warmup, [style](const cald::LookupThread::Cancelled &) {
        cald::warmTextLayout(style);
        return std::any();
    }, [](std::any, std::exception_ptr) {});
}

Dictionary::~Dictionary()
{
    m_lookup.reset(); // stop lookup work before the sources it reads go away
    s_instance = nullptr;
}

Dictionary *Dictionary::instance()
{
    return s_instance;
}

Dictionary *Dictionary::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
    return s_instance;
}

QString Dictionary::corpusRoot() const
{
    return source(Kind::Cald3).path;
}

QString Dictionary::oedSource() const
{
    return source(Kind::Oed2).path;
}

QString Dictionary::oedDiscVersion() const
{
    const auto oed = backend(Kind::Oed2);
    if (!oed) {
        return {};
    }
    // Discs are told apart by the SHA-256 of OED2.DAT (docs/oed2-format.md).
    if (oed->identity() == "9fc2550859ebf607311433c8e8b8f234af4af2ca1b740dbfb87b83ef936fdb1e") {
        return QStringLiteral("1.13");
    }
    return QStringLiteral("unrecognized");
}

QString Dictionary::activeName() const
{
    return m_active == Kind::Oed2 ? QStringLiteral("OED2") : QStringLiteral("CALD3");
}

QString Dictionary::activeTitle() const
{
    return m_active == Kind::Oed2 ? QStringLiteral("Oxford English Dictionary") : QStringLiteral("Cambridge Advanced Learner’s Dictionary");
}

int Dictionary::capabilities() const
{
    if (const auto active = backend()) {
        return int(active->capabilities().toInt());
    }
    // Before the index is ready the kind still says what will be offered.
    return m_active == Kind::Oed2 ? int(FullText) : int(Thesaurus | AdvancedFilters | Pictures | Study | Exercises | Audio | Practice | Supplements);
}

std::shared_ptr<const cald::Corpus> Dictionary::sharedCorpus() const
{
    if (m_active != Kind::Cald3) {
        return nullptr;
    }
    const Source &cald = source(Kind::Cald3);
    return cald.backend ? cald.backend->corpus() : nullptr;
}

std::shared_ptr<const cald::SearchIndex> Dictionary::index() const
{
    return backend() ? backend()->index() : nullptr;
}

std::shared_ptr<const cald::Lexicon> Dictionary::lexicon() const
{
    return backend() ? backend()->lexicon() : nullptr;
}

Dictionary::State Dictionary::state() const
{
    const Source &current = active();
    if (current.backend) {
        return State::Ready;
    }
    if (current.path.isEmpty() || (!current.corpus && !current.data)) {
        return current.error.isEmpty() || current.path.isEmpty() ? State::NoCorpus : State::Failed;
    }
    switch (current.manager ? current.manager->state() : cald::IndexManager::State::Idle) {
    case cald::IndexManager::State::Cancelled:
        return State::Cancelled;
    case cald::IndexManager::State::Failed:
        return State::Failed;
    default:
        return State::Preparing;
    }
}

bool Dictionary::isRebuilding() const
{
    const Source &current = active();
    if (!current.backend || !current.manager) {
        return false;
    }
    const auto state = current.manager->state();
    return state == cald::IndexManager::State::Checking || state == cald::IndexManager::State::Building;
}

void Dictionary::cancel()
{
    if (active().manager) {
        active().manager->cancel();
    }
}

void Dictionary::resume()
{
    if (active().manager) {
        active().manager->start();
    }
}

void Dictionary::rebuildIndex()
{
    // The current index stays in use; the new one replaces it when ready.
    if (active().manager && active().backend) {
        active().manager->rebuild();
    }
}

void Dictionary::openCorpusUrl(const QUrl &url)
{
    openCorpus(url.toLocalFile(), true);
}

void Dictionary::openOedUrl(const QUrl &url)
{
    openOed(url.toLocalFile(), true);
}

void Dictionary::setError(Kind kind, const QString &message)
{
    Source &target = source(kind);
    if (target.error != message) {
        target.error = message;
        if (kind == m_active) {
            Q_EMIT errorMessageChanged();
        }
    }
}

void Dictionary::cancelLookups()
{
    for (int channel : {cald::LookupThread::Search, cald::LookupThread::Entry, cald::LookupThread::EntryRest, cald::LookupThread::Prefetch,
                        cald::LookupThread::DiscoverySearch, cald::LookupThread::DiscoveryEntry, cald::LookupThread::DiscoveryEntryRest}) {
        m_lookup->cancel(channel);
    }
}

void Dictionary::emitActiveState()
{
    Q_EMIT readyChanged();
    Q_EMIT stateChanged();
    Q_EMIT progressChanged();
    Q_EMIT errorMessageChanged();
}

void Dictionary::startManager(Kind kind)
{
    Source &target = source(kind);
    delete target.manager;
    target.manager = new cald::IndexManager(kind == Kind::Oed2 ? cald::index::IndexKind::Oed2 : cald::index::IndexKind::Cald3, target.path,
                                            cald::cacheFolder(), this);
    connect(target.manager, &cald::IndexManager::ready, this, [this, kind](std::shared_ptr<const cald::SearchIndex> index) {
        indexReady(kind, std::move(index));
    });
    connect(target.manager, &cald::IndexManager::failed, this, [this, kind](const QString &message) { setError(kind, message); });
    connect(target.manager, &cald::IndexManager::stateChanged, this, [this, kind] {
        if (kind == m_active) {
            Q_EMIT stateChanged();
        }
    });
    connect(target.manager, &cald::IndexManager::progress, this, [this, kind](const QString &stage, qint64 done, qint64 total) {
        Source &updated = source(kind);
        updated.stage = stage;
        updated.progress = total > 0 ? qreal(done) / qreal(total) : 0;
        if (kind == m_active) {
            Q_EMIT progressChanged();
        }
    });
    target.manager->start();
}

void Dictionary::openCorpus(const QString &root, bool activate)
{
    std::shared_ptr<cald::Corpus> corpus;
    try {
        corpus = std::make_shared<cald::Corpus>(root);
    } catch (const cald::CorpusError &error) {
        if (hasCald()) {
            // The previous folder stays in use; the message says why.
            setError(Kind::Cald3, error.message());
            Q_EMIT sourceRejected(Kind::Cald3, error.message());
            return;
        }
        source(Kind::Cald3).path = root;
        setError(Kind::Cald3, error.message());
        Q_EMIT sourceRejected(Kind::Cald3, error.message());
        Q_EMIT stateChanged();
        return;
    }
    Source &cald = source(Kind::Cald3);
    const bool replaced = !cald.path.isEmpty();
    if (m_active == Kind::Cald3) {
        cancelLookups();
    }
    cald.path = corpus->root();
    cald.corpus = std::move(corpus);
    cald.backend.reset();
    setError(Kind::Cald3, {});
    // CALD3 becomes active unless OED2 is configured and active.
    const Kind before = m_active;
    if (activate || !(m_active == Kind::Oed2 && hasOed())) {
        m_active = Kind::Cald3;
    }
    Q_EMIT sourcesChanged();
    if (replaced) {
        Q_EMIT sourceReopened(Kind::Cald3);
    }
    if (before != m_active) {
        Q_EMIT activeChanged();
    }
    Q_EMIT corpusChanged();
    emitActiveState();
    startManager(Kind::Cald3);
}

void Dictionary::openOed(const QString &path, bool activate)
{
    std::shared_ptr<const cald::Oed2Data> data;
    QString canonical;
    try {
        const cald::Oed2Location location = cald::locateOed2(path);
        data = std::make_shared<cald::Oed2Data>(cald::mapOed2(location));
        canonical = QFileInfo(path).canonicalFilePath();
    } catch (const cald::CorpusError &error) {
        if (!hasOed() && activate && !hasCald()) {
            source(Kind::Oed2).path = path;
            setError(Kind::Oed2, error.message());
        }
        Q_EMIT sourceRejected(Kind::Oed2, error.message());
        return;
    }
    Source &oed = source(Kind::Oed2);
    const bool replaced = !oed.path.isEmpty() && oed.path != canonical;
    if (m_active == Kind::Oed2) {
        cancelLookups();
    }
    oed.path = canonical;
    oed.data = std::move(data);
    oed.backend.reset();
    setError(Kind::Oed2, {});
    const Kind before = m_active;
    if (activate || !hasCald()) {
        m_active = Kind::Oed2;
    }
    Q_EMIT sourcesChanged();
    if (replaced) {
        Q_EMIT sourceReopened(Kind::Oed2);
    }
    if (before != m_active) {
        Q_EMIT activeChanged();
        Q_EMIT corpusChanged();
    }
    emitActiveState();
    startManager(Kind::Oed2);
}

void Dictionary::removeSource(Kind kind)
{
    Source &target = source(kind);
    if (target.path.isEmpty()) {
        return;
    }
    if (kind == m_active) {
        cancelLookups();
    }
    delete target.manager;
    target = Source();
    if (kind == Kind::Cald3) {
        Settings::setCorpusFolder(QString());
    } else {
        Settings::setOedSource(QString());
    }
    Settings::self()->save();
    Q_EMIT sourcesChanged();
    Q_EMIT sourceReopened(kind);
    if (kind == m_active) {
        const Kind other = kind == Kind::Oed2 ? Kind::Cald3 : Kind::Oed2;
        if (!source(other).path.isEmpty()) {
            m_active = other;
        }
        Q_EMIT activeChanged();
        Q_EMIT corpusChanged();
        emitActiveState();
    }
}

bool Dictionary::reachable(Kind kind) const
{
    const Source &target = source(kind);
    if (target.path.isEmpty()) {
        return false;
    }
    if (kind == Kind::Cald3) {
        try {
            cald::corpusRoot(target.path);
            return true;
        } catch (const cald::CorpusError &) {
            return false;
        }
    }
    try {
        cald::locateOed2(target.path);
        return true;
    } catch (const cald::CorpusError &) {
        return false;
    }
}

void Dictionary::switchTo(Kind kind)
{
    if (kind == m_active || source(kind).path.isEmpty()) {
        return;
    }
    // Requests of the dictionary being left are not delivered; jobs that
    // are running keep their backend until they finish.
    cancelLookups();
    m_active = kind;
    Settings::setActiveDictionary(kind == Kind::Oed2 ? Settings::EnumActiveDictionary::Oed2 : Settings::EnumActiveDictionary::Cald3);
    Settings::self()->save();
    Q_EMIT activeChanged();
    Q_EMIT corpusChanged();
    emitActiveState();
}

void Dictionary::switchDictionary()
{
    switchTo(m_active == Kind::Oed2 ? Kind::Cald3 : Kind::Oed2);
}

bool Dictionary::openCorpusWithIndex(const QString &root, const QString &indexFile)
{
    try {
        auto corpus = std::make_shared<cald::Corpus>(root);
        auto index = std::shared_ptr<const cald::SearchIndex>(cald::SearchIndex::open(indexFile, cald::metadataIdentity(corpus->root())));
        Source &cald = source(Kind::Cald3);
        delete cald.manager;
        cald.manager = nullptr;
        cald.path = corpus->root();
        cald.corpus = corpus;
        installBackend(std::make_shared<cald::Cald3Backend>(corpus, std::move(index)), m_active == Kind::Cald3 || !isReady());
    } catch (const cald::CorpusError &error) {
        setError(Kind::Cald3, error.message());
        return false;
    } catch (const cald::IndexError &error) {
        setError(Kind::Cald3, error.message());
        return false;
    }
    return true;
}

bool Dictionary::openOedWithIndex(const QString &path, const QString &indexFile)
{
    try {
        const cald::Oed2Location location = cald::locateOed2(path);
        auto data = std::make_shared<const cald::Oed2Data>(cald::mapOed2(location));
        auto index = std::shared_ptr<const cald::SearchIndex>(
            cald::SearchIndex::open(indexFile, cald::oed2MetadataIdentity(location), false, cald::index::IndexKind::Oed2));
        Source &oed = source(Kind::Oed2);
        delete oed.manager;
        oed.manager = nullptr;
        oed.path = QFileInfo(path).canonicalFilePath();
        oed.data = data;
        installBackend(std::make_shared<cald::Oed2Backend>(oed.path, data, std::move(index)), m_active == Kind::Oed2 || !isReady());
    } catch (const cald::CorpusError &error) {
        setError(Kind::Oed2, error.message());
        return false;
    } catch (const cald::IndexError &error) {
        setError(Kind::Oed2, error.message());
        return false;
    }
    return true;
}

void Dictionary::installBackend(std::shared_ptr<const cald::DictionaryBackend> backend, bool activate)
{
    const Kind kind = kindOf(backend->kind());
    Source &target = source(kind);
    // A source opened anew invalidates its old positions even when the
    // entries happen to have the same ids.
    const bool replaced = target.backend != nullptr;
    if (kind == m_active) {
        cancelLookups();
    }
    if (target.path.isEmpty()) {
        target.path = backend->source();
    }
    target.backend = std::move(backend);
    setError(kind, {});
    const Kind before = m_active;
    if (activate) {
        m_active = kind;
    }
    Q_EMIT sourcesChanged();
    if (replaced) {
        Q_EMIT sourceReopened(kind);
    }
    if (before != m_active) {
        Q_EMIT activeChanged();
    }
    if (kind == Kind::Cald3 || before != m_active) {
        Q_EMIT corpusChanged();
    }
    emitActiveState();
}

void Dictionary::indexReady(Kind kind, std::shared_ptr<const cald::SearchIndex> index)
{
    Source &target = source(kind);
    if (kind == m_active) {
        cancelLookups();
    }
    try {
        if (kind == Kind::Cald3) {
            target.backend = std::make_shared<cald::Cald3Backend>(target.corpus, std::move(index));
            // The folder is remembered once it has opened.
            if (Settings::corpusFolder() != target.path) {
                Settings::setCorpusFolder(target.path);
                Settings::self()->save();
            }
        } else {
            target.backend = std::make_shared<cald::Oed2Backend>(target.path, target.data, std::move(index));
            if (Settings::oedSource() != target.path) {
                Settings::setOedSource(target.path);
                Settings::self()->save();
            }
        }
    } catch (const cald::CorpusError &error) {
        setError(kind, error.message());
        return;
    }
    if (kind == Kind::Cald3) {
        Q_EMIT corpusChanged();
    }
    if (kind == m_active) {
        emitActiveState();
    }
    Q_EMIT sourcesChanged();
}
