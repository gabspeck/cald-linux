#pragma once

#include <QObject>
#include <QString>
#include <QThreadPool>

#include <atomic>
#include <memory>

#include "indexformat.h"

namespace cald {

class SearchIndex;

// The application's cache folder (~/.cache/cald3); shared by the
// application, cald-tool and cald-bench.
QString cacheFolder();
// The index file in `folder` for a corpus metadata identity.
QString indexPath(const QString &folder, const QByteArray &identity);
// The OED2 index file in `folder` for an OED2 source identity.
QString oed2IndexPath(const QString &folder, const QByteArray &identity);
// Deletes index files (and their lock files) in `folder` other than `keep`
// of the same dictionary: CALD3 "index-*.cidx" or OED2 "oed2-*.cidx".
void removeObsoleteIndexes(const QString &folder, const QString &keep);

/*
 * Keeps the search index of the selected corpus current. `start()` computes
 * the corpus identity on a background thread (stat only) and opens the
 * matching index in the cache folder; when it is missing, damaged, from
 * another format version or another corpus, a build starts in the
 * background with progress and cancellation. After a successful build,
 * index files of other corpora are deleted. Only files named
 * `index-*.cidx` (and their lock and partial files) in the cache folder are
 * ever touched. For an OED2 source (kind Oed2) the same holds with the OED2
 * identity, builder and `oed2-*.cidx` files.
 */
class IndexManager : public QObject
{
    Q_OBJECT
    Q_PROPERTY(State state READ state NOTIFY stateChanged)

public:
    enum class State { Idle, Checking, Building, Ready, Cancelled, Failed };
    Q_ENUM(State)

    IndexManager(QString corpusRoot, QString cacheFolder, QObject *parent = nullptr);
    // `source` is a CALD3 folder (Cald3) or an OED2 disc image, folder or
    // data file (Oed2).
    IndexManager(index::IndexKind kind, QString source, QString cacheFolder, QObject *parent = nullptr);
    ~IndexManager() override;

    State state() const
    {
        return m_state;
    }
    std::shared_ptr<const SearchIndex> index() const
    {
        return m_index;
    }
    QString errorMessage() const
    {
        return m_error;
    }

public Q_SLOTS:
    void start();
    // Builds even when the current index is valid.
    void rebuild();
    // Stops a running build; the previous index (if any) stays in use.
    void cancel();

Q_SIGNALS:
    void stateChanged(State state);
    void progress(const QString &stage, qint64 done, qint64 total);
    void ready(std::shared_ptr<const SearchIndex> index);
    void failed(const QString &message);

private:
    void setState(State state);
    void build(const QByteArray &identity);

    index::IndexKind m_kind = index::IndexKind::Cald3;
    QString m_corpusRoot;
    QString m_cacheFolder;
    State m_state = State::Idle;
    QString m_error;
    std::shared_ptr<const SearchIndex> m_index;
    std::shared_ptr<std::atomic<bool>> m_cancel;
    QThreadPool m_pool;
};

}
