#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

namespace cald {

/*
 * Read-only ZIP archive over bytes in memory: the source's chrome jars and the
 * ZIP inside the help collection. Stored and deflated members, no ZIP64 or
 * encryption. Members are read with size and CRC-32 checks.
 */
class ZipArchive
{
public:
    // `origin` names the archive in error messages. Throws CorpusError for a
    // malformed central directory.
    ZipArchive(QByteArray data, const QString &origin);

    QStringList names() const;
    bool contains(const QString &name) const;
    QByteArray read(const QString &name) const;

private:
    struct Member {
        QString name;
        quint16 method;
        quint32 crc;
        quint32 compressedSize;
        quint32 size;
        quint32 localHeader;
    };
    const Member &member(const QString &name) const;

    QByteArray m_data;
    QString m_origin;
    QList<Member> m_members;
};

}
