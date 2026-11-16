#include "dictionary.h"

#include <QGuiApplication>

#include "corpus.h"
#include "corpuserror.h"
#include "corpuslocation.h"
#include "cald3settings.h"
#include "entrydocument.h"
#include "lexicon.h"
#include "lookupthread.h"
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
    m_lookup.reset(); // stop lookup work before the corpus it reads goes away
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

Dictionary::State Dictionary::state() const
{
    if (m_corpus && m_index) {
        return State::Ready;
    }
    if (!m_corpus) {
        return State::NoCorpus;
    }
    switch (m_manager ? m_manager->state() : cald::IndexManager::State::Idle) {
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
    if (!m_index || !m_manager) {
        return false;
    }
    const auto state = m_manager->state();
    return state == cald::IndexManager::State::Checking || state == cald::IndexManager::State::Building;
}

void Dictionary::cancel()
{
    if (m_manager) {
        m_manager->cancel();
    }
}

void Dictionary::resume()
{
    if (m_manager) {
        m_manager->start();
    }
}

void Dictionary::rebuildIndex()
{
    // The current index stays in use; the new one replaces it when ready.
    if (m_manager && m_index) {
        m_manager->rebuild();
    }
}

void Dictionary::openCorpusUrl(const QUrl &url)
{
    openCorpus(url.toLocalFile());
}

QString Dictionary::corpusRoot() const
{
    return m_corpus ? m_corpus->root() : QString();
}

void Dictionary::setError(const QString &message)
{
    if (m_error != message) {
        m_error = message;
        Q_EMIT errorMessageChanged();
    }
}

void Dictionary::openCorpus(const QString &root)
{
    try {
        m_corpus = std::make_shared<cald::Corpus>(root);
    } catch (const cald::CorpusError &error) {
        setError(error.message());
        Q_EMIT stateChanged();
        return;
    }
    m_index.reset();
    m_lexicon.reset();
    for (int channel : {cald::LookupThread::Search, cald::LookupThread::Entry, cald::LookupThread::EntryRest, cald::LookupThread::Prefetch,
                        cald::LookupThread::DiscoverySearch, cald::LookupThread::DiscoveryEntry, cald::LookupThread::DiscoveryEntryRest}) {
        m_lookup->cancel(channel);
    }
    setError({});
    delete m_manager;
    m_manager = new cald::IndexManager(m_corpus->root(), cald::cacheFolder(), this);
    connect(m_manager, &cald::IndexManager::ready, this, &Dictionary::indexReady);
    connect(m_manager, &cald::IndexManager::failed, this, &Dictionary::setError);
    connect(m_manager, &cald::IndexManager::stateChanged, this, &Dictionary::stateChanged);
    connect(m_manager, &cald::IndexManager::progress, this, [this](const QString &stage, qint64 done, qint64 total) {
        m_stage = stage;
        m_progress = total > 0 ? qreal(done) / qreal(total) : 0;
        Q_EMIT progressChanged();
    });
    Q_EMIT corpusChanged();
    Q_EMIT readyChanged();
    Q_EMIT stateChanged();
    m_manager->start();
}

bool Dictionary::openCorpusWithIndex(const QString &root, const QString &indexFile)
{
    try {
        auto corpus = std::make_shared<cald::Corpus>(root);
        auto index = std::shared_ptr<const cald::SearchIndex>(cald::SearchIndex::open(indexFile, cald::metadataIdentity(corpus->root())));
        for (int channel : {cald::LookupThread::Search, cald::LookupThread::Entry, cald::LookupThread::EntryRest, cald::LookupThread::Prefetch,
                        cald::LookupThread::DiscoverySearch, cald::LookupThread::DiscoveryEntry, cald::LookupThread::DiscoveryEntryRest}) {
            m_lookup->cancel(channel);
        }
        delete m_manager;
        m_manager = nullptr;
        m_corpus = std::move(corpus);
        m_index.reset();
        m_lexicon.reset();
        setError({});
        Q_EMIT corpusChanged();
        indexReady(std::move(index));
    } catch (const cald::CorpusError &error) {
        setError(error.message());
        return false;
    } catch (const cald::IndexError &error) {
        setError(error.message());
        return false;
    }
    return true;
}

void Dictionary::indexReady(std::shared_ptr<const cald::SearchIndex> index)
{
    m_index = std::move(index);
    m_corpus->setIndex(m_index);
    // The folder is remembered once it has opened.
    if (Settings::corpusFolder() != m_corpus->root()) {
        Settings::setCorpusFolder(m_corpus->root());
        Settings::self()->save();
    }
    m_lexicon = std::shared_ptr<const cald::Lexicon>(new cald::Lexicon(*m_index), [keep = m_index](const cald::Lexicon *lexicon) { delete lexicon; });
    Q_EMIT readyChanged();
    Q_EMIT stateChanged();
}
