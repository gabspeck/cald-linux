#include "indexmanager.h"

#include <QDir>
#include <QPointer>
#include <QStandardPaths>

#include "corpuserror.h"
#include "corpuslocation.h"
#include "oed2index.h"
#include "oed2source.h"
#include "searchindex.h"

namespace cald {

QString cacheFolder()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/cald3");
}

QString indexPath(const QString &folder, const QByteArray &identity)
{
    return folder + QStringLiteral("/index-") + QString::fromLatin1(identity.left(16)) + QStringLiteral(".cidx");
}

QString oed2IndexPath(const QString &folder, const QByteArray &identity)
{
    return folder + QStringLiteral("/oed2-") + QString::fromLatin1(identity.left(16)) + QStringLiteral(".cidx");
}

void removeObsoleteIndexes(const QString &folder, const QString &keep)
{
    const QDir dir(folder);
    const QString kept = QFileInfo(keep).fileName();
    const QString prefix = kept.startsWith(u"oed2-") ? QStringLiteral("oed2-") : QStringLiteral("index-");
    for (const QString &name : dir.entryList({prefix + QStringLiteral("*.cidx"), prefix + QStringLiteral("*.cidx.lock")}, QDir::Files)) {
        if (name != kept && name != kept + QStringLiteral(".lock")) {
            QFile::remove(dir.filePath(name));
        }
    }
}

namespace {

// Identity of the source, from stat only; throws CorpusError when it is gone.
QByteArray sourceIdentity(index::IndexKind kind, const QString &source)
{
    return kind == index::IndexKind::Oed2 ? oed2MetadataIdentity(locateOed2(source)) : metadataIdentity(corpusRoot(source));
}

QString sourceIndexPath(index::IndexKind kind, const QString &folder, const QByteArray &identity)
{
    return kind == index::IndexKind::Oed2 ? oed2IndexPath(folder, identity) : indexPath(folder, identity);
}

}

IndexManager::IndexManager(QString corpusRoot, QString cacheFolder, QObject *parent)
    : IndexManager(index::IndexKind::Cald3, std::move(corpusRoot), std::move(cacheFolder), parent)
{
}

IndexManager::IndexManager(index::IndexKind kind, QString source, QString cacheFolder, QObject *parent)
    : QObject(parent)
    , m_kind(kind)
    , m_corpusRoot(std::move(source))
    , m_cacheFolder(std::move(cacheFolder))
    , m_cancel(std::make_shared<std::atomic<bool>>(false))
{
    m_pool.setMaxThreadCount(1);
    m_pool.setObjectName(QStringLiteral("cald-index"));
}

IndexManager::~IndexManager()
{
    m_cancel->store(true);
    m_pool.waitForDone();
}

void IndexManager::setState(State state)
{
    if (m_state != state) {
        m_state = state;
        Q_EMIT stateChanged(state);
    }
}

void IndexManager::start()
{
    if (m_state == State::Checking || m_state == State::Building) {
        return;
    }
    setState(State::Checking);
    QPointer<IndexManager> self(this);
    const QString root = m_corpusRoot;
    m_pool.start([self, root, cacheFolder = m_cacheFolder, kind = m_kind] {
        QByteArray identity;
        std::shared_ptr<const SearchIndex> index;
        QString error;
        try {
            identity = sourceIdentity(kind, root);
            const QString path = sourceIndexPath(kind, cacheFolder, identity);
            if (QFile::exists(path)) {
                try {
                    index = SearchIndex::open(path, identity, false, kind);
                } catch (const IndexError &) {
                    // Damaged, other format or corpus: rebuilt below.
                }
            }
        } catch (const CorpusError &e) {
            error = e.message();
        }
        QMetaObject::invokeMethod(self, [self, identity, index, error] {
            if (!self) {
                return;
            }
            if (!error.isEmpty()) {
                self->m_error = error;
                self->setState(State::Failed);
                Q_EMIT self->failed(error);
            } else if (index) {
                self->m_index = index;
                self->setState(State::Ready);
                Q_EMIT self->ready(index);
            } else {
                self->build(identity);
            }
        });
    });
}

void IndexManager::rebuild()
{
    if (m_state == State::Checking || m_state == State::Building) {
        return;
    }
    QPointer<IndexManager> self(this);
    const QString root = m_corpusRoot;
    setState(State::Checking);
    m_pool.start([self, root, kind = m_kind] {
        QByteArray identity;
        QString error;
        try {
            identity = sourceIdentity(kind, root);
        } catch (const CorpusError &e) {
            error = e.message();
        }
        QMetaObject::invokeMethod(self, [self, identity, error] {
            if (!self) {
                return;
            }
            if (!error.isEmpty()) {
                self->m_error = error;
                self->setState(State::Failed);
                Q_EMIT self->failed(error);
            } else {
                self->build(identity);
            }
        });
    });
}

void IndexManager::cancel()
{
    m_cancel->store(true);
}

void IndexManager::build(const QByteArray &identity)
{
    m_cancel->store(false);
    setState(State::Building);
    QPointer<IndexManager> self(this);
    const QString path = sourceIndexPath(m_kind, m_cacheFolder, identity);
    auto cancel = m_cancel;
    m_pool.start([self, root = m_corpusRoot, path, identity, cancel, kind = m_kind] {
        IndexBuildOptions options;
        options.cancel = cancel.get();
        options.progress = [self](const QString &stage, qint64 done, qint64 total) {
            QMetaObject::invokeMethod(self, [self, stage, done, total] {
                if (self) {
                    Q_EMIT self->progress(stage, done, total);
                }
            });
        };
        std::shared_ptr<const SearchIndex> index;
        QString error;
        bool cancelled = false;
        try {
            if (kind == index::IndexKind::Oed2) {
                buildOed2Index(root, path, options);
            } else {
                buildIndex(root, path, options);
            }
            index = SearchIndex::open(path, identity, false, kind);
        } catch (const IndexCancelled &) {
            cancelled = true;
        } catch (const IndexError &e) {
            error = e.message();
        } catch (const CorpusError &e) {
            error = e.message();
        }
        QMetaObject::invokeMethod(self, [self, index, error, cancelled, path] {
            if (!self) {
                return;
            }
            if (index) {
                removeObsoleteIndexes(self->m_cacheFolder, path);
                self->m_index = index;
                self->setState(State::Ready);
                Q_EMIT self->ready(index);
            } else if (cancelled) {
                self->setState(self->m_index ? State::Ready : State::Cancelled);
            } else {
                self->m_error = error;
                self->setState(self->m_index ? State::Ready : State::Failed);
                Q_EMIT self->failed(error);
            }
        });
    });
}

}
