#include "oed2entities.h"

#include <QFile>

#include <algorithm>

#include "corpuserror.h"

namespace cald {

namespace {

QString unescape(QByteArrayView field)
{
    QByteArray out;
    out.reserve(field.size());
    for (qsizetype i = 0; i < field.size(); ++i) {
        if (field[i] == '\\' && i + 1 < field.size()) {
            const char next = field[++i];
            out.append(next == 't' ? '\t' : next == 'n' ? '\n' : next);
        } else {
            out.append(field[i]);
        }
    }
    return QString::fromUtf8(out);
}

bool isNameByte(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

}

Oed2Entities Oed2Entities::parse(const QByteArray &tsv)
{
    static const QHash<QByteArray, Kind> kinds{{"char", Kind::Char},       {"combining", Kind::Combining}, {"quote", Kind::Quote},
                                               {"spacing", Kind::Spacing}, {"editorial", Kind::Editorial}, {"described", Kind::Described},
                                               {"marker", Kind::Marker},   {"unknown", Kind::Unknown}};
    Oed2Entities table;
    int lineNumber = 0;
    for (const QByteArray &line : tsv.split('\n')) {
        ++lineNumber;
        if (line.isEmpty() || line.startsWith('#')) {
            continue;
        }
        const QList<QByteArray> fields = line.split('\t');
        auto fail = [&](const QString &reason) {
            return CorpusError(QStringLiteral("OED2 entity table, line %1: %2").arg(lineNumber).arg(reason));
        };
        if (fields.size() != 4 || fields[0].isEmpty() || !std::all_of(fields[0].cbegin(), fields[0].cend(), isNameByte)) {
            throw fail(QStringLiteral("expected name, replacement, kind and evidence separated by tabs"));
        }
        const auto kind = kinds.constFind(fields[2]);
        if (kind == kinds.cend()) {
            throw fail(QStringLiteral("unknown kind \"%1\"").arg(QString::fromUtf8(fields[2])));
        }
        Entity entity{unescape(fields[1]), *kind, QString::fromUtf8(fields[3])};
        const bool empty = entity.kind == Kind::Unknown || entity.kind == Kind::Marker;
        if (empty != entity.replacement.isEmpty()) {
            throw fail(entity.kind == Kind::Unknown  ? QStringLiteral("an unknown entity has a replacement")
                       : entity.kind == Kind::Marker ? QStringLiteral("a marker has a replacement")
                                                     : QStringLiteral("a mapped entity has no replacement"));
        }
        if (entity.kind == Kind::Described
            && (entity.replacement.size() < 3 || !entity.replacement.startsWith(u'[') || !entity.replacement.endsWith(u']'))) {
            throw fail(QStringLiteral("a description must be in square brackets"));
        }
        if (table.m_entities.contains(fields[0])) {
            throw fail(QStringLiteral("duplicate entity \"%1\"").arg(QString::fromUtf8(fields[0])));
        }
        table.m_entities.insert(fields[0], entity);
    }
    return table;
}

const Oed2Entities &Oed2Entities::builtin()
{
    static const Oed2Entities table = [] {
        QFile file(QStringLiteral(":/cald/oed2-entities.tsv"));
        if (!file.open(QIODevice::ReadOnly)) {
            throw CorpusError(QStringLiteral("The OED2 entity table is missing from this build"));
        }
        return parse(file.readAll());
    }();
    return table;
}

const Oed2Entities::Entity *Oed2Entities::find(QByteArrayView name) const
{
    const auto it = m_entities.constFind(name.toByteArray());
    return it == m_entities.cend() ? nullptr : &it.value();
}

Oed2MappedText mapOed2Entities(QByteArrayView sgml, const Oed2Entities &entities)
{
    Oed2MappedText result;
    QString text;
    text.reserve(sgml.size());
    qsizetype plain = 0; // start of the bytes not yet copied
    for (qsizetype i = 0; i < sgml.size(); ++i) {
        if (sgml[i] != '&') {
            continue;
        }
        qsizetype end = i + 1;
        while (end < sgml.size() && isNameByte(sgml[end])) {
            ++end;
        }
        if (end == i + 1 || end >= sgml.size() || sgml[end] != '.') {
            continue; // a bare "&" (as in phonetic transcriptions) is text
        }
        const QByteArrayView name = sgml.sliced(i + 1, end - i - 1);
        const Oed2Entities::Entity *entity = entities.find(name);
        if (!entity || entity->kind == Oed2Entities::Kind::Unknown) {
            ++result.unmapped[name.toByteArray()];
            i = end;
            continue;
        }
        text += QString::fromUtf8(sgml.sliced(plain, i - plain));
        text += entity->replacement;
        plain = end + 1;
        i = end;
    }
    text += QString::fromUtf8(sgml.sliced(plain));
    result.text = text.normalized(QString::NormalizationForm_C);
    return result;
}

}
