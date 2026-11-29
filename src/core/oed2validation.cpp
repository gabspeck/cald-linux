#include "oed2validation.h"

#include <QHash>
#include <QJsonArray>
#include <QList>

#include "corpuserror.h"
#include "oed2data.h"
#include "oed2entities.h"

namespace cald {

namespace {

bool isNameByte(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

// Scans the SGML stream block by block. A tag or entity cut by a block
// boundary is carried to the next block.
class StreamChecker
{
public:
    explicit StreamChecker(const Oed2Entities &entities)
        : m_entities(entities)
    {
    }

    // `text` continues the stream; `block` and `firstWord` locate problems.
    void feed(QByteArray text, qsizetype block, quint32 firstWord)
    {
        m_block = block;
        m_word = firstWord;
        if (!m_carry.isEmpty()) {
            text.prepend(m_carry);
            m_carry.clear();
        }
        qsizetype i = 0;
        while (i < text.size()) {
            const char c = text[i];
            if (c == '<') {
                const qsizetype close = text.indexOf('>', i);
                if (close < 0) {
                    m_carry = text.mid(i);
                    return;
                }
                tag(QByteArrayView(text).sliced(i + 1, close - i - 1));
                i = close + 1;
            } else if (c == '&') {
                qsizetype end = i + 1;
                while (end < text.size() && isNameByte(text[end])) {
                    ++end;
                }
                if (end == text.size()) {
                    m_carry = text.mid(i);
                    return;
                }
                if (end > i + 1 && text[end] == '.') {
                    entity(QByteArrayView(text).sliced(i + 1, end - i - 1));
                    i = end + 1;
                } else {
                    ++i;
                }
            } else {
                ++i;
            }
        }
    }

    void finish()
    {
        if (!m_carry.isEmpty()) {
            problem(QStringLiteral("the text ends inside \"%1\"").arg(QString::fromLatin1(m_carry.left(40))));
        }
        for (qsizetype i = m_open.size() - 1; i >= 0; --i) {
            problem(QStringLiteral("<%1> is never closed").arg(QString::fromLatin1(m_open.at(i))));
            if (m_tagErrors.size() >= 100) {
                break;
            }
        }
    }

    qint64 entries = 0;
    qint64 entityOccurrences = 0;
    QHash<QByteArray, qint64> entityNames;
    QHash<QByteArray, qint64> unmapped;
    QJsonArray m_tagErrors;
    qint64 tagErrorCount = 0;

private:
    void tag(QByteArrayView inside)
    {
        const bool closing = inside.startsWith('/');
        qsizetype end = closing ? 1 : 0;
        while (end < inside.size() && isNameByte(inside[end])) {
            ++end;
        }
        const QByteArray name = inside.sliced(closing ? 1 : 0, end - (closing ? 1 : 0)).toByteArray();
        if (name.isEmpty()) {
            problem(QStringLiteral("malformed tag <%1>").arg(QString::fromLatin1(inside.left(40))));
            return;
        }
        if (!closing) {
            m_open.append(name);
            if (name == "e") {
                ++entries;
            }
            return;
        }
        if (!m_open.isEmpty() && m_open.last() == name) {
            m_open.removeLast();
            return;
        }
        // Resynchronize on the nearest matching open tag, if any.
        const qsizetype match = m_open.lastIndexOf(name);
        if (match < 0) {
            problem(QStringLiteral("</%1> closes no open element").arg(QString::fromLatin1(name)));
            return;
        }
        problem(QStringLiteral("</%1> closes <%2>, which is still open").arg(QString::fromLatin1(name), QString::fromLatin1(m_open.last())));
        m_open.resize(match);
    }

    void entity(QByteArrayView name)
    {
        ++entityOccurrences;
        const QByteArray key = name.toByteArray();
        ++entityNames[key];
        const Oed2Entities::Entity *entity = m_entities.find(name);
        if (!entity || entity->kind == Oed2Entities::Kind::Unknown) {
            ++unmapped[key];
        }
    }

    void problem(const QString &message)
    {
        ++tagErrorCount;
        if (m_tagErrors.size() < 100) {
            m_tagErrors.append(QJsonObject{{QStringLiteral("block"), qint64(m_block)}, {QStringLiteral("word"), qint64(m_word)},
                                           {QStringLiteral("message"), message}});
        }
    }

    const Oed2Entities &m_entities;
    QByteArray m_carry;
    QList<QByteArray> m_open;
    qsizetype m_block = 0;
    quint32 m_word = 0;
};

}

QJsonObject validateOed2(const Oed2Data &data, const std::function<void(qsizetype, qsizetype)> &progress)
{
    StreamChecker checker(Oed2Entities::builtin());
    QJsonArray errors;
    qint64 words = 0;
    qint64 decodedBytes = 0;
    qint64 fullBlocks = 0;
    quint64 expectedWord = 0;
    bool streamBroken = false;
    const qsizetype count = data.blockCount();
    for (qsizetype i = 0; i < count; ++i) {
        const qint64 offset = data.header().offset + qint64(data.header().blockSize) * (i + 1);
        auto fail = [&](const QString &message) {
            errors.append(QJsonObject{{QStringLiteral("block"), qint64(i)}, {QStringLiteral("offset"), offset}, {QStringLiteral("message"), message}});
        };
        try {
            const Oed2Data::BlockInfo info = data.blockInfo(i);
            if (info.firstWord != expectedWord) {
                fail(QStringLiteral("starts at word %1, but the previous block ends at word %2").arg(info.firstWord).arg(expectedWord));
            }
            expectedWord = quint64(info.firstWord) + info.words;
            const Oed2Data::DecodedBlock decoded = data.block(i);
            words += decoded.wordStarts.size();
            decodedBytes += decoded.text.size();
            fullBlocks += decoded.impliedFinalMarker ? 1 : 0;
            if (!streamBroken) {
                checker.feed(decoded.text, i, info.firstWord);
            }
        } catch (const CorpusError &error) {
            fail(error.message());
            // The stream has a gap: tag balance after it would only repeat
            // this error.
            streamBroken = true;
        }
        if (progress) {
            progress(i + 1, count);
        }
    }
    if (!streamBroken) {
        checker.finish();
    }
    if (expectedWord != data.wordCount() && data.readableBlocks() == count) {
        errors.append(QJsonObject{{QStringLiteral("block"), qint64(count - 1)},
                                  {QStringLiteral("offset"), data.header().offset + qint64(data.header().blockSize) * count},
                                  {QStringLiteral("message"), QStringLiteral("the blocks hold %1 words, the header describes %2").arg(expectedWord).arg(data.wordCount())}});
    }
    QJsonObject unmapped;
    qint64 unmappedOccurrences = 0;
    for (auto it = checker.unmapped.cbegin(); it != checker.unmapped.cend(); ++it) {
        unmapped.insert(QString::fromLatin1(it.key()), it.value());
        unmappedOccurrences += it.value();
    }
    QJsonObject report{
        {QStringLiteral("source"), data.label()},
        {QStringLiteral("blocks"), qint64(count)},
        {QStringLiteral("readable_blocks"), qint64(data.readableBlocks())},
        {QStringLiteral("words"), words},
        {QStringLiteral("header_words"), qint64(data.wordCount())},
        {QStringLiteral("decoded_bytes"), decodedBytes},
        {QStringLiteral("full_blocks"), fullBlocks},
        {QStringLiteral("entries"), checker.entries},
        {QStringLiteral("entity_occurrences"), checker.entityOccurrences},
        {QStringLiteral("entity_names"), qint64(checker.entityNames.size())},
        {QStringLiteral("unmapped_entities"), unmapped},
        {QStringLiteral("unmapped_occurrences"), unmappedOccurrences},
        {QStringLiteral("tag_error_count"), checker.tagErrorCount},
        {QStringLiteral("tag_errors"), checker.m_tagErrors},
        {QStringLiteral("errors"), errors},
    };
    if (data.truncation()) {
        report.insert(QStringLiteral("truncation"), data.truncationMessage());
    }
    report.insert(QStringLiteral("ok"), errors.isEmpty() && checker.tagErrorCount == 0 && !data.truncation());
    return report;
}

}
