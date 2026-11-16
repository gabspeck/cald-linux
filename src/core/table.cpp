#include "table.h"

#include <QDir>
#include <QStringDecoder>

#include <cstring>

#include "corpuserror.h"

namespace cald {

namespace {

int storageWidth(QStringView type)
{
    if (type == u"UBYTE") {
        return 1;
    }
    if (type == u"USHORT") {
        return 2;
    }
    if (type == u"U24") {
        return 3;
    }
    if (type == u"ULONG") {
        return 4;
    }
    return 0;
}

Table::Kind integerKind(int width)
{
    switch (width) {
    case 1:
        return Table::Kind::UByte;
    case 2:
        return Table::Kind::UShort;
    case 3:
        return Table::Kind::U24;
    default:
        return Table::Kind::ULong;
    }
}

}

Table::Table(const QString &root, const QString &folder)
    : m_root(root)
    , m_folder(containedPath(root, folder))
    , m_spec(IniFile::read(containedPath(root, m_folder + QStringLiteral("/config.cft"))))
{
    const IniFile::Section *dat = m_spec.section(u"DAT");
    if (!dat) {
        throw CorpusError(QStringLiteral("Missing [DAT] in %1/config.cft").arg(m_folder));
    }
    for (const IniFile::Entry &entry : dat->entries) {
        if (!entry.key.startsWith(u'$') || entry.key.contains(u',')) {
            continue;
        }
        // DATA and LINK store an offset of their ",OFFSET" width; integer
        // fields are as wide as their type unless ",OFFSET" says otherwise.
        const QString *storage = dat->find(QString(entry.key + QStringLiteral(",OFFSET")));
        const int width = storageWidth(storage ? *storage : entry.value);
        Kind kind = Kind::ULong;
        if (entry.value == u"DATA") {
            kind = Kind::Data;
        } else if (entry.value == u"LINK") {
            kind = Kind::Link;
        } else if (storageWidth(entry.value)) {
            kind = integerKind(width);
        } else {
            throw CorpusError(QStringLiteral("Unsupported field %1=%2 in %3").arg(entry.key, entry.value, m_folder));
        }
        if (!width) {
            throw CorpusError(QStringLiteral("Unsupported storage width for %1 in %2").arg(entry.key, m_folder));
        }
        m_fields.append({entry.key.mid(1), kind, m_width, width});
        m_width += width;
    }
    if (m_width == 0) {
        throw CorpusError(QStringLiteral("Empty table layout in %1").arg(m_folder));
    }
    m_records = std::make_unique<MappedFile>(containedPath(root, m_folder + u'/' + m_spec.require(u"DAT", u"PATH")));
    if (m_records->size() % m_width) {
        throw CorpusError(QStringLiteral("Partial record in %1: %2 bytes is not a multiple of the %3-byte record")
                              .arg(m_folder)
                              .arg(m_records->size())
                              .arg(m_width));
    }
    m_count = m_records->size() / m_width;
    m_columns = std::make_unique<Column[]>(size_t(m_fields.size()));
}

Table::~Table() = default;

int Table::fieldIndex(QStringView name) const
{
    for (qsizetype i = 0; i < m_fields.size(); ++i) {
        if (m_fields.at(i).name == name) {
            return int(i);
        }
    }
    throw CorpusError(QStringLiteral("Table %1 has no field %2").arg(m_folder, name));
}

bool Table::hasField(QStringView name) const
{
    return std::any_of(m_fields.cbegin(), m_fields.cend(), [&](const Field &f) { return f.name == name; });
}

void Table::checkRow(qint64 row) const
{
    if (row < 0 || row >= m_count) {
        throw CorpusError(QStringLiteral("Invalid row %1 in %2 (%3 rows)").arg(row).arg(m_folder).arg(m_count));
    }
}

quint32 Table::integer(qint64 row, int field) const
{
    checkRow(row);
    const Field &f = m_fields.at(field);
    const auto *bytes = reinterpret_cast<const uchar *>(m_records->all().data()) + row * m_width + f.offset;
    quint32 value = 0;
    for (int i = f.width - 1; i >= 0; --i) {
        value = (value << 8) | bytes[i];
    }
    return value;
}

const Table::Field &Table::dataField(int field) const
{
    const Field &f = m_fields.at(field);
    if (f.kind != Kind::Data) {
        throw CorpusError(QStringLiteral("Field %1 of %2 is not a DATA field").arg(f.name, m_folder));
    }
    return f;
}

Table::Column &Table::column(int field) const
{
    Column &column = m_columns[size_t(field)];
    std::call_once(column.opened, [&] {
        const Field &f = m_fields.at(field);
        const QString section = u'$' + f.name;
        if (f.kind == Kind::Link) {
            const QString target = m_spec.require(section, u"RSURL");
            if (!target.startsWith(u"native:")) {
                throw CorpusError(QStringLiteral("Unsupported link target %1 in %2").arg(target, m_folder));
            }
            column.linked = std::make_unique<Table>(m_root, m_folder + u'/' + target.mid(7) + QStringLiteral(".skn"));
            return;
        }
        const QString path = containedPath(m_root, m_folder + u'/' + m_spec.require(section, u"PATH"));
        const QString compression = m_spec.value(section, u"COMPRESSION");
        if (compression == u"ZIP") {
            column.compressed = std::make_unique<CompressedColumn>(
                path, containedPath(m_root, m_folder + u'/' + m_spec.require(section, u"CATALOG")));
        } else if (!compression.isEmpty()) {
            throw CorpusError(QStringLiteral("Unsupported compression %1 for %2").arg(compression, path));
        } else {
            column.plain = std::make_unique<MappedFile>(path);
        }
    });
    return column;
}

QByteArrayView Table::textBytes(qint64 row, int field) const
{
    const Field &f = dataField(field);
    const Column &c = column(field);
    if (!c.plain) {
        throw CorpusError(QStringLiteral("Text field %1 of %2 requires an uncompressed string column").arg(f.name, m_folder));
    }
    const qint64 start = integer(row, field);
    const QByteArrayView all = c.plain->all();
    if (start >= all.size()) {
        throw CorpusError(QStringLiteral("String offset out of range in %1/%2, row %3").arg(m_folder, f.name).arg(row));
    }
    const qint64 limit = qMin<qint64>(all.size() - start, MaxResourceBytes + 1);
    const void *end = std::memchr(all.data() + start, 0, size_t(limit));
    if (!end) {
        throw CorpusError(QStringLiteral("Unterminated string in %1/%2, row %3").arg(m_folder, f.name).arg(row));
    }
    return all.sliced(start, static_cast<const char *>(end) - (all.data() + start));
}

QString Table::text(qint64 row, int field) const
{
    const QByteArrayView bytes = textBytes(row, field);
    QStringDecoder decoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    QString value = decoder.decode(bytes);
    if (decoder.hasError()) {
        throw CorpusError(QStringLiteral("Invalid UTF-8 in %1/%2, row %3").arg(m_folder, m_fields.at(field).name).arg(row));
    }
    return value;
}

qint64 Table::columnSize(int field) const
{
    dataField(field);
    const Column &c = column(field);
    return c.plain ? c.plain->size() : c.compressed->size();
}

const CompressedColumn *Table::compressedColumn(int field) const
{
    dataField(field);
    return column(field).compressed.get();
}

std::pair<qint64, qint64> Table::dataRange(qint64 row, int field) const
{
    dataField(field);
    const qint64 start = integer(row, field);
    const qint64 end = row + 1 < m_count ? qint64(integer(row + 1, field)) : columnSize(field);
    if (start > end || end > columnSize(field)) {
        throw CorpusError(QStringLiteral("Invalid data range in %1/%2, row %3: %4:%5")
                              .arg(m_folder, m_fields.at(field).name)
                              .arg(row)
                              .arg(start)
                              .arg(end));
    }
    return {start, end};
}

QByteArray Table::data(qint64 start, qint64 end, int field) const
{
    dataField(field);
    const Column &c = column(field);
    if (c.compressed) {
        return c.compressed->read(start, end);
    }
    if (end - start > MaxResourceBytes) {
        throw CorpusError(QStringLiteral("Resource too large in %1: %2 bytes").arg(m_folder).arg(end - start));
    }
    return c.plain->bytes(start, end).toByteArray();
}

std::pair<qint64, qint64> Table::linkRange(qint64 row, int field) const
{
    const Field &f = m_fields.at(field);
    if (f.kind != Kind::Link) {
        throw CorpusError(QStringLiteral("Field %1 of %2 is not a LINK field").arg(f.name, m_folder));
    }
    const Table &target = linked(field);
    const qint64 start = integer(row, field);
    const qint64 end = row + 1 < m_count ? qint64(integer(row + 1, field)) : target.count();
    if (start > end || end > target.count()) {
        throw CorpusError(QStringLiteral("Invalid link range in %1/%2, row %3: %4:%5 of %6 rows")
                              .arg(m_folder, f.name)
                              .arg(row)
                              .arg(start)
                              .arg(end)
                              .arg(target.count()));
    }
    return {start, end};
}

const Table &Table::linked(int field) const
{
    const Field &f = m_fields.at(field);
    if (f.kind != Kind::Link) {
        throw CorpusError(QStringLiteral("Field %1 of %2 is not a LINK field").arg(f.name, m_folder));
    }
    return *column(field).linked;
}

}
