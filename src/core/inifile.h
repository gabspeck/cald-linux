#pragma once

#include <QList>
#include <QString>

namespace cald {

/*
 * The source's table and file-system configuration files (config.cft,
 * config.cff): `[section]` headers and `key = value` lines, UTF-8 with an
 * optional BOM. Key order matters (it is the record layout) and keys are case
 * sensitive. Duplicate sections or keys are errors, as are lines that are
 * neither. `;` and `#` start comment lines.
 */
class IniFile
{
public:
    struct Entry {
        QString key;
        QString value;
    };
    struct Section {
        QString name;
        QList<Entry> entries;

        const QString *find(QStringView key) const;
    };

    static IniFile read(const QString &path);
    static IniFile parse(const QByteArray &data, const QString &origin);

    const Section *section(QStringView name) const;
    // The value, or throws CorpusError naming the file, section and key.
    QString require(QStringView section, QStringView key) const;
    QString value(QStringView section, QStringView key, const QString &fallback = {}) const;

    const QString &origin() const
    {
        return m_origin;
    }

private:
    QString m_origin;
    QList<Section> m_sections;
};

}
