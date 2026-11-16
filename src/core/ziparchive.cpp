#include "ziparchive.h"

#include <QtEndian>

#include <zlib.h>

#include "compressedcolumn.h"
#include "corpuserror.h"

namespace cald {

namespace {

constexpr quint32 EndOfCentralDirectory = 0x06054b50;
constexpr quint32 CentralHeader = 0x02014b50;
constexpr quint32 LocalHeader = 0x04034b50;

}

ZipArchive::ZipArchive(QByteArray data, const QString &origin)
    : m_data(std::move(data))
    , m_origin(origin)
{
    auto fail = [&](const QString &what) {
        return CorpusError(QStringLiteral("Malformed ZIP archive %1: %2").arg(m_origin, what));
    };
    auto u16 = [&](qsizetype at) {
        if (at < 0 || at + 2 > m_data.size()) {
            throw fail(QStringLiteral("truncated"));
        }
        return qFromLittleEndian<quint16>(m_data.constData() + at);
    };
    auto u32 = [&](qsizetype at) {
        if (at < 0 || at + 4 > m_data.size()) {
            throw fail(QStringLiteral("truncated"));
        }
        return qFromLittleEndian<quint32>(m_data.constData() + at);
    };
    // The end record is 22 bytes plus a comment of up to 65535 bytes.
    qsizetype end = -1;
    for (qsizetype at = m_data.size() - 22; at >= 0 && at >= m_data.size() - 22 - 65535; --at) {
        if (u32(at) == EndOfCentralDirectory) {
            end = at;
            break;
        }
    }
    if (end < 0) {
        throw fail(QStringLiteral("no end of central directory"));
    }
    const quint16 count = u16(end + 10);
    qsizetype at = u32(end + 16);
    for (quint16 i = 0; i < count; ++i) {
        if (u32(at) != CentralHeader) {
            throw fail(QStringLiteral("bad central directory entry %1").arg(i));
        }
        const quint16 flags = u16(at + 8);
        Member m{QString(), u16(at + 10), u32(at + 16), u32(at + 20), u32(at + 24), u32(at + 42)};
        const quint16 nameLength = u16(at + 28);
        const quint16 extraLength = u16(at + 30);
        const quint16 commentLength = u16(at + 32);
        if (at + 46 + nameLength > m_data.size()) {
            throw fail(QStringLiteral("truncated name"));
        }
        m.name = QString::fromUtf8(m_data.constData() + at + 46, nameLength);
        if (flags & 0x1) {
            throw fail(QStringLiteral("encrypted member %1").arg(m.name));
        }
        if (m.size == 0xffffffff || m.compressedSize == 0xffffffff || m.localHeader == 0xffffffff) {
            throw fail(QStringLiteral("ZIP64 member %1").arg(m.name));
        }
        m_members.append(m);
        at += 46 + nameLength + extraLength + commentLength;
    }
}

QStringList ZipArchive::names() const
{
    QStringList names;
    for (const Member &m : m_members) {
        names.append(m.name);
    }
    return names;
}

bool ZipArchive::contains(const QString &name) const
{
    return std::any_of(m_members.cbegin(), m_members.cend(), [&](const Member &m) { return m.name == name; });
}

const ZipArchive::Member &ZipArchive::member(const QString &name) const
{
    for (const Member &m : m_members) {
        if (m.name == name) {
            return m;
        }
    }
    throw CorpusError(QStringLiteral("Missing member %1 in %2").arg(name, m_origin));
}

QByteArray ZipArchive::read(const QString &name) const
{
    const Member &m = member(name);
    auto fail = [&](const QString &what) {
        return CorpusError(QStringLiteral("Cannot read %1 from %2: %3").arg(name, m_origin, what));
    };
    if (m.size > MaxResourceBytes) {
        throw fail(QStringLiteral("member is too large"));
    }
    const qsizetype header = m.localHeader;
    if (header + 30 > m_data.size() || qFromLittleEndian<quint32>(m_data.constData() + header) != LocalHeader) {
        throw fail(QStringLiteral("bad local header"));
    }
    const qsizetype start = header + 30 + qFromLittleEndian<quint16>(m_data.constData() + header + 26)
        + qFromLittleEndian<quint16>(m_data.constData() + header + 28);
    if (start + qsizetype(m.compressedSize) > m_data.size()) {
        throw fail(QStringLiteral("truncated data"));
    }
    QByteArray out;
    if (m.method == 0) {
        if (m.compressedSize != m.size) {
            throw fail(QStringLiteral("stored size mismatch"));
        }
        out = m_data.mid(start, m.size);
    } else if (m.method == 8) {
        out.resize(qsizetype(m.size));
        z_stream stream{};
        if (inflateInit2(&stream, -MAX_WBITS) != Z_OK) {
            throw fail(QStringLiteral("cannot initialize zlib"));
        }
        stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(m_data.constData() + start));
        stream.avail_in = m.compressedSize;
        stream.next_out = reinterpret_cast<Bytef *>(out.data());
        stream.avail_out = m.size;
        const int status = ::inflate(&stream, Z_FINISH);
        const bool exact = status == Z_STREAM_END && stream.avail_out == 0;
        inflateEnd(&stream);
        if (!exact) {
            throw fail(QStringLiteral("invalid deflate data"));
        }
    } else {
        throw fail(QStringLiteral("unsupported compression method %1").arg(m.method));
    }
    if (crc32(0, reinterpret_cast<const Bytef *>(out.constData()), uInt(out.size())) != m.crc) {
        throw fail(QStringLiteral("CRC mismatch"));
    }
    return out;
}

}
