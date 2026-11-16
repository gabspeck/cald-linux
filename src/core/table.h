#pragma once

#include <QList>
#include <QString>

#include <memory>
#include <mutex>
#include <utility>

#include "compressedcolumn.h"
#include "inifile.h"
#include "mappedfile.h"

namespace cald {

/*
 * A source table (`*.skn` folder with config.cft): densely packed
 * little-endian records in `[DAT] PATH`, laid out in the order of the `$field`
 * keys. Integer fields are UBYTE/USHORT/U24/ULONG; DATA fields hold a byte
 * offset (of their `,OFFSET` width) into a `.tda` column, plain or zlib
 * compressed; LINK fields hold the first child row in another table, the next
 * record's value (or the child count) ending the range. PAGESIZE adds no
 * padding. Row 0 is a real record.
 *
 * All reads are bounds checked and throw CorpusError. Columns and linked
 * tables open on first use; a Table may be read from several threads.
 */
class Table
{
public:
    enum class Kind { UByte, UShort, U24, ULong, Data, Link };
    struct Field {
        QString name;
        Kind kind;
        int offset;
        int width;
    };

    // `root` is the corpus root every file must resolve into.
    Table(const QString &root, const QString &folder);
    ~Table();
    Table(const Table &) = delete;
    Table &operator=(const Table &) = delete;

    const QString &folder() const
    {
        return m_folder;
    }
    qint64 count() const
    {
        return m_count;
    }
    int recordWidth() const
    {
        return m_width;
    }
    const QList<Field> &fields() const
    {
        return m_fields;
    }
    // Index of a field; throws when the table has no such field.
    int fieldIndex(QStringView name) const;
    bool hasField(QStringView name) const;

    quint32 integer(qint64 row, int field) const;
    quint32 integer(qint64 row, QStringView name) const
    {
        return integer(row, fieldIndex(name));
    }

    // A zero-terminated UTF-8 string of an uncompressed DATA column.
    QString text(qint64 row, int field) const;
    QString text(qint64 row, QStringView name) const
    {
        return text(row, fieldIndex(name));
    }
    QByteArrayView textBytes(qint64 row, int field) const;

    // Byte range of a DATA field's value: its offset up to the next record's
    // offset, or the column size for the last record.
    std::pair<qint64, qint64> dataRange(qint64 row, int field) const;
    // Reads a DATA range from the field's column, compressed or not.
    QByteArray data(qint64 start, qint64 end, int field) const;

    // Child rows [first, end) of a LINK field.
    std::pair<qint64, qint64> linkRange(qint64 row, int field) const;
    const Table &linked(int field) const;

    // Column size in bytes (uncompressed size for compressed columns).
    qint64 columnSize(int field) const;
    const CompressedColumn *compressedColumn(int field) const;

private:
    struct Column {
        std::once_flag opened;
        std::unique_ptr<MappedFile> plain;
        std::unique_ptr<CompressedColumn> compressed;
        std::unique_ptr<Table> linked;
    };
    void checkRow(qint64 row) const;
    const Field &dataField(int field) const;
    Column &column(int field) const;

    QString m_root;
    QString m_folder;
    IniFile m_spec;
    QList<Field> m_fields;
    int m_width = 0;
    std::unique_ptr<MappedFile> m_records;
    qint64 m_count = 0;
    std::unique_ptr<Column[]> m_columns;
};

}
