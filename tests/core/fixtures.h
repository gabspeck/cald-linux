#pragma once

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QString>
#include <QtEndian>

#include <tuple>

#include <zlib.h>

// Helpers that write synthetic source tables and archives for tests.
namespace fixtures {

// A byte literal including embedded zeros ("a\0" is two bytes).
template<size_t N>
QByteArray raw(const char (&literal)[N])
{
    return QByteArray(literal, qsizetype(N - 1));
}

inline void write(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(data) != data.size()) {
        qFatal("cannot write fixture %s", qPrintable(path));
    }
}

inline QByteArray littleEndian(quint32 value, int width)
{
    QByteArray bytes;
    for (int i = 0; i < width; ++i) {
        bytes.append(char((value >> (8 * i)) & 0xff));
    }
    return bytes;
}

inline QByteArray deflate(const QByteArray &data)
{
    uLongf length = compressBound(uLong(data.size()));
    QByteArray out(qsizetype(length), Qt::Uninitialized);
    compress2(reinterpret_cast<Bytef *>(out.data()), &length, reinterpret_cast<const Bytef *>(data.constData()), uLong(data.size()), 6);
    out.resize(qsizetype(length));
    return out;
}

// Writes `<path>` and `<path>.tdz` as a compressed column of `blocks`.
inline void writeCompressedColumn(const QString &path, const QList<QByteArray> &blocks)
{
    QByteArray archive;
    QByteArray catalog;
    for (const QByteArray &block : blocks) {
        const QByteArray compressed = deflate(block);
        archive += compressed;
        catalog += littleEndian(quint32(block.size()), 4) + littleEndian(quint32(compressed.size()), 4);
    }
    write(path, archive);
    write(path + QStringLiteral(".tdz"), catalog);
}

// The two files that make a folder a CALD3 folder.
inline void writeCorpusMarkers(const QString &root)
{
    write(root + QStringLiteral("/cald3.data/headwd.skn/config.cft"), "[DAT]\n");
    write(root + QStringLiteral("/chrome/cald3.jar"), "");
}

// cald3.data/<collection path>.skn as a virtual file system with the given
// directories (name, parent row) and files (name, directory row, payload
// including its zero separator). The content column is split into two blocks.
inline void writeCollection(const QString &root, const QString &collection, const QList<std::pair<QByteArray, int>> &dirs,
                            const QList<std::tuple<QByteArray, int, QByteArray>> &files)
{
    QString folder = root + QStringLiteral("/cald3.data");
    for (const QString &part : collection.split(u'/')) {
        folder += u'/' + part + QStringLiteral(".skn");
    }
    write(folder + QStringLiteral("/config.cff"),
          "[DIRTABLE]\nRSURL = native:dirs\nNAMEFIELD = NAME\nPARENTFIELD = PARENT\n\n"
          "[FILETABLE]\nRSURL = native:files\nNAMEFIELD = NAME\nPARENTFIELD = A_DIRS\nCONTENTFIELD = CONTENT\n");
    write(folder + QStringLiteral("/dirs.skn/config.cft"),
          "[DAT]\nPATH = dirs.dat\n$NAME = DATA\n$NAME,OFFSET = USHORT\n$PARENT = USHORT\n\n[$NAME]\nPATH = NAME.tda\n");
    QByteArray dirRecords;
    QByteArray dirNames;
    for (const auto &[dirName, parent] : dirs) {
        dirRecords += littleEndian(quint32(dirNames.size()), 2) + littleEndian(quint32(parent), 2);
        dirNames += dirName + '\0';
    }
    write(folder + QStringLiteral("/dirs.skn/dirs.dat"), dirRecords);
    write(folder + QStringLiteral("/dirs.skn/NAME.tda"), dirNames);
    write(folder + QStringLiteral("/files.skn/config.cft"),
          "[DAT]\nPATH = files.dat\n$CONTENT = DATA\n$CONTENT,OFFSET = ULONG\n$NAME = DATA\n$NAME,OFFSET = U24\n"
          "$A_DIRS = USHORT\n\n[$CONTENT]\nPATH = CONTENT.tda\nCOMPRESSION = ZIP\nCATALOG = CONTENT.tda.tdz\n\n"
          "[$NAME]\nPATH = NAME.tda\n");
    QByteArray fileRecords;
    QByteArray fileNames;
    QByteArray content;
    for (const auto &[fileName, parent, payload] : files) {
        fileRecords += littleEndian(quint32(content.size()), 4) + littleEndian(quint32(fileNames.size()), 3) + littleEndian(quint32(parent), 2);
        fileNames += fileName + '\0';
        content += payload;
    }
    write(folder + QStringLiteral("/files.skn/files.dat"), fileRecords);
    write(folder + QStringLiteral("/files.skn/NAME.tda"), fileNames);
    QList<QByteArray> blocks{content.left(7)};
    if (content.size() > 7) {
        blocks.append(content.mid(7));
    }
    writeCompressedColumn(folder + QStringLiteral("/files.skn/CONTENT.tda"), blocks);
}

}
