#include "oed.h"

#include <QJsonObject>

#include "corpuserror.h"
#include "indexmanager.h"
#include "oed2index.h"
#include "oed2source.h"
#include "searchindex.h"

namespace bench {

QString oedProblem(const QString &source, const QString &index, QString *indexFile)
{
    if (source.isEmpty()) {
        return QStringLiteral("no OED2 disc (use --oed or CALD_OED): OED2 budgets not measured");
    }
    try {
        const cald::Oed2Location location = cald::locateOed2(source);
        const QByteArray identity = cald::oed2MetadataIdentity(location);
        const QString path = index.isEmpty() ? cald::oed2IndexPath(cald::cacheFolder(), identity) : index;
        if (indexFile) {
            *indexFile = path;
        }
        const auto opened = cald::SearchIndex::open(path, index.isEmpty() ? identity : QByteArray(), false, cald::index::IndexKind::Oed2);
        if (opened->counts().value(u"entries").toInteger() != 291588) {
            return QStringLiteral("the OED2 index is not of the complete supplied disc");
        }
    } catch (const cald::CorpusError &error) {
        return QStringLiteral("OED2 disc unusable: %1").arg(error.message());
    } catch (const cald::IndexError &error) {
        return QStringLiteral("no current OED2 search index (run cald-tool oed-build-index): %1").arg(error.message());
    }
    return {};
}

}
