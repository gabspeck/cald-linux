#include <QTemporaryDir>
#include <QTest>

#include "corpuserror.h"
#include "fixtures.h"
#include "table.h"

using cald::CorpusError;
using cald::Table;
using Range = std::pair<qint64, qint64>;

class TableTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    static constexpr int Rows = 300;

    QString root() const
    {
        return m_dir.path();
    }

    // 300 records with one field of each kind. NAME is "row<i>"; KIDS links
    // row 0 to an empty range and row i >= 1 to child i - 1.
    QString writeTable(const QString &name, quint32 linkOverride = 0)
    {
        const QString folder = root() + u'/' + name;
        fixtures::write(folder + QStringLiteral("/config.cft"),
                        "[GENERAL]\n\n[DAT]\nPATH = t.dat\n$A = UBYTE\n$B = USHORT\n$C = U24\n$D = ULONG\n"
                        "$NAME = DATA\n$NAME,OFFSET = U24\n$KIDS = LINK\n$KIDS,OFFSET = USHORT\nPAGESIZE = 256\n\n"
                        "[$NAME]\nPATH = NAME.tda\n\n[$KIDS]\nRSURL = native:KIDS\n");
        QByteArray records;
        QByteArray names;
        for (int i = 0; i < Rows; ++i) {
            const quint32 kids = linkOverride && i == 10 ? linkOverride : quint32(qMax(0, i - 1));
            records += fixtures::littleEndian(i & 0xff, 1) + fixtures::littleEndian(i * 7, 2) + fixtures::littleEndian(0x10000 + i, 3)
                + fixtures::littleEndian(0x01000000u + quint32(i), 4) + fixtures::littleEndian(quint32(names.size()), 3)
                + fixtures::littleEndian(kids, 2);
            names += "row" + QByteArray::number(i) + '\0';
        }
        fixtures::write(folder + QStringLiteral("/t.dat"), records);
        fixtures::write(folder + QStringLiteral("/NAME.tda"), names);
        fixtures::write(folder + QStringLiteral("/KIDS.skn/config.cft"), "[DAT]\nPATH = k.dat\n$V = UBYTE\n");
        QByteArray kids;
        for (int i = 0; i < Rows - 1; ++i) {
            kids += char(i % 200);
        }
        fixtures::write(folder + QStringLiteral("/KIDS.skn/k.dat"), kids);
        return folder;
    }

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
    }

    void layoutAndCount()
    {
        Table table(root(), writeTable(QStringLiteral("layout.skn")));
        QCOMPARE(table.count(), Rows);
        QCOMPARE(table.recordWidth(), 1 + 2 + 3 + 4 + 3 + 2);
        QCOMPARE(table.fields().size(), 6);
        QCOMPARE(table.fields().at(4).name, QStringLiteral("NAME"));
        QCOMPARE(table.fields().at(4).kind, Table::Kind::Data);
        QCOMPARE(table.fields().at(4).width, 3);
    }

    void integerWidths_data()
    {
        QTest::addColumn<int>("row");
        QTest::newRow("first record") << 0;
        QTest::newRow("record 255") << 255;
        QTest::newRow("record 256") << 256;
        QTest::newRow("last record") << Rows - 1;
    }

    void integerWidths()
    {
        QFETCH(int, row);
        Table table(root(), writeTable(QStringLiteral("ints.skn")));
        QCOMPARE(table.integer(row, u"A"), quint32(row & 0xff));
        QCOMPARE(table.integer(row, u"B"), quint32(row * 7));
        QCOMPARE(table.integer(row, u"C"), quint32(0x10000 + row));
        QCOMPARE(table.integer(row, u"D"), quint32(0x01000000u + row));
        QCOMPARE(table.text(row, u"NAME"), QStringLiteral("row%1").arg(row));
    }

    void linkRanges()
    {
        Table table(root(), writeTable(QStringLiteral("links.skn")));
        const int kids = table.fieldIndex(u"KIDS");
        QCOMPARE(table.linkRange(0, kids), Range(0, 0)); // empty range is valid
        QCOMPARE(table.linkRange(1, kids), Range(0, 1));
        QCOMPARE(table.linkRange(256, kids), Range(255, 256));
        // The child table size ends the last range.
        QCOMPARE(table.linkRange(Rows - 1, kids), Range(Rows - 2, Rows - 1));
        QCOMPARE(table.linked(kids).integer(255, u"V"), quint32(255 % 200));
    }

    void outOfRangeLink()
    {
        Table table(root(), writeTable(QStringLiteral("badlink.skn"), 5000));
        const int kids = table.fieldIndex(u"KIDS");
        QVERIFY_THROWS_EXCEPTION(CorpusError, table.linkRange(9, kids)); // ends at 5000 > 299 children
        QVERIFY_THROWS_EXCEPTION(CorpusError, table.linkRange(10, kids)); // starts past the end
        QCOMPARE(table.linkRange(12, kids), Range(11, 12));
    }

    void invalidRows()
    {
        Table table(root(), writeTable(QStringLiteral("rows.skn")));
        QVERIFY_THROWS_EXCEPTION(CorpusError, table.integer(-1, u"A"));
        QVERIFY_THROWS_EXCEPTION(CorpusError, table.integer(Rows, u"A"));
        QVERIFY_THROWS_EXCEPTION(CorpusError, table.fieldIndex(u"MISSING"));
    }

    void partialRecord()
    {
        const QString folder = writeTable(QStringLiteral("partial.skn"));
        QFile dat(folder + QStringLiteral("/t.dat"));
        QVERIFY(dat.open(QIODevice::Append));
        dat.write("x");
        dat.close();
        QVERIFY_THROWS_EXCEPTION(CorpusError, Table(root(), folder));
    }

    void unterminatedString()
    {
        const QString folder = writeTable(QStringLiteral("unterminated.skn"));
        QByteArray names = "row0";
        fixtures::write(folder + QStringLiteral("/NAME.tda"), names);
        Table table(root(), folder);
        QVERIFY_THROWS_EXCEPTION(CorpusError, table.text(0, u"NAME"));
        QVERIFY_THROWS_EXCEPTION(CorpusError, table.text(1, u"NAME")); // offset past the column
    }

    void unsupportedField()
    {
        const QString folder = root() + QStringLiteral("/unsupported.skn");
        fixtures::write(folder + QStringLiteral("/config.cft"), "[DAT]\nPATH = t.dat\n$X = FLOAT\n");
        fixtures::write(folder + QStringLiteral("/t.dat"), "abcd");
        QVERIFY_THROWS_EXCEPTION(CorpusError, Table(root(), folder));
        fixtures::write(folder + QStringLiteral("/config.cft"), "[DAT]\nPATH = t.dat\n$X = DATA\n");
        QVERIFY_THROWS_EXCEPTION(CorpusError, Table(root(), folder)); // DATA without an offset width
    }

    void escapeIsRefused()
    {
        // A record file that is a symlink to a file outside the corpus root.
        QTemporaryDir outside;
        fixtures::write(outside.path() + QStringLiteral("/secret.dat"), "abcd");
        const QString folder = root() + QStringLiteral("/escape.skn");
        fixtures::write(folder + QStringLiteral("/config.cft"), "[DAT]\nPATH = t.dat\n$A = UBYTE\n");
        QVERIFY(QFile::link(outside.path() + QStringLiteral("/secret.dat"), folder + QStringLiteral("/t.dat")));
        QVERIFY_THROWS_EXCEPTION(CorpusError, Table(root(), folder));
    }
};

QTEST_GUILESS_MAIN(TableTest)
#include "tst_table.moc"
