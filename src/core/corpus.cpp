#include "corpus.h"

#include <QFile>
#include <QFileInfo>

#include "corpuserror.h"
#include "corpuslocation.h"
#include "mappedfile.h"
#include "searchindex.h"
#include "ziparchive.h"

namespace cald {

Corpus::Corpus(const QString &root)
    : m_root(corpusRoot(root))
{
}

Corpus::~Corpus() = default;

const QStringList &Corpus::collectionNames()
{
    static const QStringList names{
        QStringLiteral("fs"),        QStringLiteral("popup_fs"),        QStringLiteral("fs/include"),    QStringLiteral("as"),
        QStringLiteral("st"),        QStringLiteral("pict"),            QStringLiteral("thumb"),         QStringLiteral("sound"),
        QStringLiteral("study_pages"), QStringLiteral("exercises"),    QStringLiteral("help"),          QStringLiteral("extra/wordbuild"),
        QStringLiteral("extra/vending"),
    };
    return names;
}

const VirtualFiles &Corpus::collection(const QString &name) const
{
    std::lock_guard lock(m_mutex);
    if (auto it = m_collections.constFind(name); it != m_collections.cend()) {
        return **it;
    }
    // "extra/vending" lives in cald3.data/extra.skn/vending.skn.
    QString folder = m_root + QStringLiteral("/cald3.data");
    for (QStringView part : QStringView(cleanPath(name)).split(u'/')) {
        folder += u'/' + part + QStringLiteral(".skn");
    }
    auto files = std::make_shared<VirtualFiles>(m_root, folder, name);
    m_collections.insert(name, files);
    return *files;
}

void Corpus::setIndex(std::shared_ptr<const SearchIndex> index)
{
    std::lock_guard lock(m_mutex);
    m_index = std::move(index);
}

qint64 Corpus::find(const QString &collectionName, const QString &path) const
{
    std::shared_ptr<const SearchIndex> index;
    {
        std::lock_guard lock(m_mutex);
        index = m_index;
    }
    const qsizetype position = collectionNames().indexOf(collectionName);
    if (index && position >= 0) {
        return index->findPath(int(position), cleanPath(path));
    }
    return collection(collectionName).find(path);
}

QByteArray Corpus::read(const QString &collectionName, const QString &path) const
{
    const qint64 row = find(collectionName, path);
    if (row < 0) {
        throw CorpusError(QStringLiteral("Missing resource %1 in %2").arg(path, collectionName));
    }
    return collection(collectionName).content(row);
}

QByteArray Corpus::zipMember(const QString &collectionName, const QString &path, const QString &member) const
{
    const ZipArchive archive(read(collectionName, path), collectionName + u':' + path);
    return archive.read(cleanPath(member));
}

QByteArray Corpus::customMember(const QString &member) const
{
    const QString path = containedPath(m_root, m_root + QStringLiteral("/cald3.data/custom.jar"));
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        throw CorpusError(QStringLiteral("Cannot read %1: %2").arg(path, file.errorString()));
    }
    return ZipArchive(file.readAll(), QStringLiteral("cald3.data/custom.jar")).read(QStringLiteral("custom/content/") + cleanPath(member));
}

QByteArray Corpus::chromeMember(const QString &package, const QString &member) const
{
    static const QHash<QString, QString> jars{
        {QStringLiteral("cald3"), QStringLiteral("chrome/cald3.jar")},
        {QStringLiteral("plugs"), QStringLiteral("chrome/plugs.jar")},
    };
    const auto jar = jars.constFind(package);
    if (jar == jars.cend()) {
        throw CorpusError(QStringLiteral("Unknown chrome package: %1").arg(package));
    }
    static const QStringList allowed{QStringLiteral(".css"), QStringLiteral(".js"),  QStringLiteral(".gif"), QStringLiteral(".png"),
                                     QStringLiteral(".jpg"), QStringLiteral(".xul"), QStringLiteral(".xml"), QStringLiteral(".html"),
                                     QStringLiteral(".htm")};
    const QString name = package + u'/' + cleanPath(member);
    if (std::none_of(allowed.cbegin(), allowed.cend(), [&](const QString &suffix) { return name.endsWith(suffix, Qt::CaseInsensitive); })) {
        throw CorpusError(QStringLiteral("Unsupported chrome resource: %1").arg(member));
    }
    const QString path = containedPath(m_root, m_root + u'/' + *jar);
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        throw CorpusError(QStringLiteral("Cannot read %1: %2").arg(path, file.errorString()));
    }
    return ZipArchive(file.readAll(), *jar).read(name);
}

}
