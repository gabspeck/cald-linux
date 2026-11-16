#include "workload.h"

#include <QAbstractTextDocumentLayout>
#include <QElapsedTimer>
#include <QList>
#include <QTextCursor>
#include <QTextDocument>
#include <QXmlStreamReader>

#include <zlib.h>

namespace bench {

namespace {

// Entry-like XML: nested blocks with headwords, labels, definitions and
// examples. A small linear congruential generator keeps it deterministic.
QByteArray syntheticEntries()
{
    quint32 state = 12345;
    auto next = [&state] {
        state = state * 1103515245u + 12345u;
        return (state >> 16) & 0x7fff;
    };
    static const char *const words[] = {"look", "after", "something", "carefully", "people", "write", "the", "a", "decision",
                                        "formal", "informal", "especially", "about", "when", "group", "money", "wide"};
    auto phrase = [&](int count) {
        QByteArray text;
        for (int i = 0; i < count; ++i) {
            text += words[next() % std::size(words)];
            text += ' ';
        }
        return text;
    };
    QByteArray xml = "<entries>";
    for (int entry = 0; entry < 60; ++entry) {
        xml += "<entry id=\"e" + QByteArray::number(entry) + "\"><head><hw>" + phrase(1) + "</hw><pron>/lʊk/</pron></head>";
        for (int sense = 0; sense < 12; ++sense) {
            xml += "<sense id=\"s" + QByteArray::number(entry * 100 + sense) + "\"><gram>[T]</gram><def>" + phrase(14) + "</def>";
            for (int example = 0; example < 3; ++example) {
                xml += "<eg>" + phrase(10) + "</eg>";
            }
            xml += "</sense>";
        }
        xml += "</entry>";
    }
    return xml + "</entries>";
}

struct Block {
    QByteArray compressed;
    uLong size;
};

QList<Block> compressBlocks(const QByteArray &data)
{
    QList<Block> blocks;
    for (qsizetype offset = 0; offset < data.size(); offset += 65536) {
        const QByteArray chunk = data.mid(offset, 65536);
        uLongf length = compressBound(uLong(chunk.size()));
        QByteArray out(qsizetype(length), Qt::Uninitialized);
        compress2(reinterpret_cast<Bytef *>(out.data()), &length, reinterpret_cast<const Bytef *>(chunk.constData()), uLong(chunk.size()), 6);
        out.resize(qsizetype(length));
        blocks.append({out, uLong(chunk.size())});
    }
    return blocks;
}

}

qint64 runCalibrationWorkload()
{
    static const QByteArray xml = syntheticEntries();
    static const QList<Block> blocks = compressBlocks(xml);

    QElapsedTimer timer;
    timer.start();

    QByteArray inflated;
    for (int round = 0; round < 4; ++round) {
        inflated.clear();
        for (const Block &block : blocks) {
            QByteArray out(qsizetype(block.size), Qt::Uninitialized);
            uLongf length = block.size;
            uncompress(reinterpret_cast<Bytef *>(out.data()), &length, reinterpret_cast<const Bytef *>(block.compressed.constData()),
                       uLong(block.compressed.size()));
            inflated += out;
        }
    }

    QTextDocument document;
    QTextCursor cursor(&document);
    QTextCharFormat plain;
    QTextCharFormat headword;
    headword.setFontWeight(QFont::Bold);
    QTextCharFormat example;
    example.setFontItalic(true);
    QXmlStreamReader reader(inflated);
    const QTextCharFormat *format = &plain;
    while (!reader.atEnd()) {
        switch (reader.readNext()) {
        case QXmlStreamReader::StartElement:
            if (reader.name() == u"hw") {
                format = &headword;
            } else if (reader.name() == u"eg") {
                format = &example;
            } else if (reader.name() == u"sense" || reader.name() == u"entry") {
                cursor.insertBlock();
            }
            break;
        case QXmlStreamReader::EndElement:
            format = &plain;
            break;
        case QXmlStreamReader::Characters:
            cursor.insertText(reader.text().toString(), *format);
            break;
        default:
            break;
        }
    }
    document.setTextWidth(800);
    volatile qreal height = document.documentLayout()->documentSize().height();
    Q_UNUSED(height)
    return timer.nsecsElapsed();
}

}
