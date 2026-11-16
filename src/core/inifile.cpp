#include "inifile.h"

#include <QFile>
#include <QStringDecoder>

#include "corpuserror.h"

namespace cald {

const QString *IniFile::Section::find(QStringView key) const
{
    for (const Entry &entry : entries) {
        if (entry.key == key) {
            return &entry.value;
        }
    }
    return nullptr;
}

IniFile IniFile::read(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        throw CorpusError(QStringLiteral("Cannot read table configuration %1: %2").arg(path, file.errorString()));
    }
    return parse(file.readAll(), path);
}

IniFile IniFile::parse(const QByteArray &data, const QString &origin)
{
    QStringDecoder decoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    const QString text = decoder.decode(data);
    if (decoder.hasError()) {
        throw CorpusError(QStringLiteral("Invalid UTF-8 in table configuration %1").arg(origin));
    }
    IniFile result;
    result.m_origin = origin;
    int lineNumber = 0;
    for (QStringView line : QStringView(text).split(u'\n')) {
        ++lineNumber;
        line = line.trimmed();
        if (lineNumber == 1 && line.startsWith(QChar(0xFEFF))) {
            line = line.mid(1).trimmed();
        }
        if (line.isEmpty() || line.startsWith(u';') || line.startsWith(u'#')) {
            continue;
        }
        auto fail = [&](const QString &what) {
            return CorpusError(QStringLiteral("%1 in table configuration %2, line %3").arg(what, origin).arg(lineNumber));
        };
        if (line.startsWith(u'[')) {
            if (!line.endsWith(u']') || line.size() < 3) {
                throw fail(QStringLiteral("Malformed section header"));
            }
            const QString name = line.mid(1, line.size() - 2).trimmed().toString();
            if (result.section(name)) {
                throw fail(QStringLiteral("Duplicate section [%1]").arg(name));
            }
            result.m_sections.append({name, {}});
            continue;
        }
        const qsizetype equals = line.indexOf(u'=');
        if (equals <= 0 || result.m_sections.isEmpty()) {
            throw fail(QStringLiteral("Line is neither a section nor a key"));
        }
        Section &section = result.m_sections.last();
        const QString key = line.left(equals).trimmed().toString();
        if (section.find(key)) {
            throw fail(QStringLiteral("Duplicate key %1").arg(key));
        }
        section.entries.append({key, line.mid(equals + 1).trimmed().toString()});
    }
    return result;
}

const IniFile::Section *IniFile::section(QStringView name) const
{
    for (const Section &section : m_sections) {
        if (section.name == name) {
            return &section;
        }
    }
    return nullptr;
}

QString IniFile::require(QStringView sectionName, QStringView key) const
{
    const Section *found = section(sectionName);
    const QString *value = found ? found->find(key) : nullptr;
    if (!value) {
        throw CorpusError(QStringLiteral("Missing [%1] %2 in table configuration %3").arg(sectionName, key, m_origin));
    }
    return *value;
}

QString IniFile::value(QStringView sectionName, QStringView key, const QString &fallback) const
{
    const Section *found = section(sectionName);
    const QString *value = found ? found->find(key) : nullptr;
    return value ? *value : fallback;
}

}
