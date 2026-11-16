#pragma once

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>

#include <memory>
#include <mutex>

#include "virtualfiles.h"

namespace cald {

class SearchIndex;

/*
 * The original CALD3 folder, read in place and never written. Collections
 * are the virtual file systems under cald3.data ("fs", "fs/include",
 * "extra/vending", ...), opened on first use; a Corpus may be used from
 * several threads.
 */
class Corpus
{
public:
    // Throws CorpusError when `root` is not a CALD3 folder (see corpusRoot()).
    explicit Corpus(const QString &root);
    ~Corpus();

    // The 13 collections of the supplied distribution.
    static const QStringList &collectionNames();

    const QString &root() const
    {
        return m_root;
    }
    const VirtualFiles &collection(const QString &name) const;
    // File row of a resource, or -1. With an index attached this is a hash
    // lookup in the index; otherwise the collection's path map is built on
    // first use.
    qint64 find(const QString &collection, const QString &path) const;
    QByteArray read(const QString &collection, const QString &path) const;
    // Attaches the corpus's search index for path lookups (or detaches it).
    void setIndex(std::shared_ptr<const SearchIndex> index);
    // A member of a ZIP resource inside a collection (the help ZIP).
    QByteArray zipMember(const QString &collection, const QString &path, const QString &member) const;
    // A file of an original chrome package (chrome://<package>/<member>).
    QByteArray chromeMember(const QString &package, const QString &member) const;
    // A file of the original chrome://custom package (cald3.data/custom.jar).
    QByteArray customMember(const QString &member) const;

private:
    QString m_root;
    mutable std::mutex m_mutex;
    mutable QHash<QString, std::shared_ptr<VirtualFiles>> m_collections;
    std::shared_ptr<const SearchIndex> m_index;
};

}
