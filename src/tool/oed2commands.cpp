#include "oed2commands.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QTextStream>

#include "corpuserror.h"
#include "oed2data.h"
#include "oed2entities.h"
#include "oed2source.h"
#include "oed2validation.h"

namespace oed2tool {

namespace {

QTextStream &err()
{
    static QTextStream stream(stderr);
    return stream;
}

// A non-negative number, or -1 when `text` is not one.
qint64 number(const QString &text)
{
    bool ok = false;
    const qint64 value = text.toLongLong(&ok);
    return ok && value >= 0 ? value : -1;
}

// Writes `bytes` to stdout unchanged (SGML is 7-bit, the mapped text UTF-8).
void out(const QByteArray &bytes)
{
    static QFile stdoutFile;
    if (!stdoutFile.isOpen()) {
        stdoutFile.open(stdout, QIODevice::WriteOnly);
    }
    stdoutFile.write(bytes);
}

// Maps entities in text printed piece by piece: an entity cut at the end of
// one piece is held back and completed by the next.
class UnicodeWriter
{
public:
    void write(const QByteArray &piece)
    {
        QByteArray text = m_pending + piece;
        m_pending.clear();
        const qsizetype amp = text.lastIndexOf('&');
        if (amp >= 0 && text.indexOf('.', amp) < 0 && text.size() - amp < 32) {
            m_pending = text.mid(amp);
            text.truncate(amp);
        }
        out(cald::mapOed2Entities(text).text.toUtf8());
    }
    void finish()
    {
        out(cald::mapOed2Entities(m_pending).text.toUtf8());
        m_pending.clear();
    }

private:
    QByteArray m_pending;
};

std::unique_ptr<cald::Oed2Data> openSource(const Options &options, int &status, cald::Oed2Location *located = nullptr)
{
    const cald::Oed2Discovery discovery = cald::discoverOed2(options.oed, QString());
    if (discovery.source == cald::Oed2Discovery::Source::None || !discovery.problem.isEmpty()) {
        err() << (discovery.problem.isEmpty() ? QStringLiteral("No OED2 source: use --oed PATH or set CALD_OED to the disc image, "
                                                               "the mounted disc or OED2.DAT.")
                                              : discovery.problem)
              << '\n';
        status = 66;
        return {};
    }
    if (located) {
        *located = discovery.location;
    }
    auto data = std::make_unique<cald::Oed2Data>(cald::mapOed2(discovery.location));
    if (data->truncation()) {
        err() << data->truncationMessage() << '\n';
    }
    return data;
}

int decode(const Options &options)
{
    const bool byWords = !options.words.isEmpty();
    if (byWords == !options.block.isEmpty() || (!options.record.isEmpty() && options.block.isEmpty())) {
        err() << "Usage: cald-tool oed-decode (--block N [--record R] | --words A:B) [--unicode] [--oed PATH]\n";
        return 64;
    }
    int status = 0;
    const auto data = openSource(options, status);
    if (!data) {
        return status;
    }
    if (byWords) {
        const QStringList range = options.words.split(u':');
        const qint64 first = range.size() == 2 ? number(range.at(0)) : -1;
        const qint64 end = range.size() == 2 ? number(range.at(1)) : -1;
        if (first < 0 || end < first || end > data->wordCount()) {
            err() << "Invalid word range " << options.words << ": use A:B with 0 <= A <= B <= " << data->wordCount() << ".\n";
            return 64;
        }
        // One block at a time, so the whole text can be printed in bounded memory.
        UnicodeWriter unicode;
        qint64 at = first;
        while (at < end) {
            const cald::Oed2Data::BlockInfo info = data->blockInfo(data->blockOfWord(quint32(at)));
            const qint64 next = qMin<qint64>(end, qint64(info.firstWord) + info.words);
            const QByteArray text = data->text(quint32(at), quint32(next));
            options.unicode ? unicode.write(text) : out(text);
            at = next;
        }
        if (options.unicode) {
            unicode.finish();
        }
        return 0;
    }
    const qint64 block = number(options.block);
    if (block < 0 || block >= data->blockCount()) {
        err() << "Invalid block " << options.block << ": blocks are 0 to " << data->blockCount() - 1 << ".\n";
        return 64;
    }
    if (!options.record.isEmpty()) {
        const qint64 record = number(options.record);
        if (record < 0 || record >= data->header().recordsPerBlock) {
            err() << "Invalid record " << options.record << ": records are 0 to " << data->header().recordsPerBlock - 1 << ".\n";
            return 64;
        }
        const QByteArray text = data->record(block, record);
        out(options.unicode ? cald::mapOed2Entities(text).text.toUtf8() : text);
        return 0;
    }
    const QByteArray text = data->block(block).text;
    out(options.unicode ? cald::mapOed2Entities(text).text.toUtf8() : text);
    return 0;
}

int validate(const Options &options)
{
    if (!options.block.isEmpty() || !options.record.isEmpty() || !options.words.isEmpty() || options.unicode) {
        err() << "Usage: cald-tool oed-validate [--report FILE] [--oed PATH]\n";
        return 64;
    }
    int status = 0;
    cald::Oed2Location location;
    const auto data = openSource(options, status, &location);
    if (!data) {
        return status;
    }
    QString target;
    if (!options.report.isEmpty()) {
        target = QFileInfo(options.report).absoluteFilePath();
        const QString canonicalTarget = QFileInfo(QFileInfo(target).absolutePath()).canonicalFilePath() + u'/' + QFileInfo(target).fileName();
        const QString folder = QFileInfo(location.path).absolutePath();
        if (canonicalTarget == location.path || (location.form == cald::Oed2Location::Form::Folder && canonicalTarget.startsWith(folder + u'/'))) {
            err() << "Write the report outside the OED2 source.\n";
            return 64;
        }
    }
    const QJsonObject report = cald::validateOed2(*data, [](qsizetype done, qsizetype total) {
        if (done % 256 == 0 || done == total) {
            err() << "\rblocks: " << done << " / " << total << (done == total ? "\n" : "") << Qt::flush;
        }
    });
    const QByteArray json = QJsonDocument(report).toJson();
    if (!target.isEmpty()) {
        QSaveFile file(target);
        if (!file.open(QIODevice::WriteOnly) || file.write(json) != json.size() || !file.commit()) {
            err() << "Cannot write report: " << target << '\n';
            return 73;
        }
    }
    out(json);
    const qsizetype errors = report.value(u"errors").toArray().size();
    const qint64 tagErrors = report.value(u"tag_error_count").toInteger();
    if (errors || tagErrors) {
        err() << errors << " blocks have errors and " << tagErrors << " tag errors were found; see \"errors\" and \"tag_errors\" in the report.\n";
    }
    return report.value(u"ok").toBool() ? 0 : 1;
}

}

bool handles(const QString &command)
{
    return command == u"oed-decode" || command == u"oed-validate";
}

int run(const QStringList &arguments, const Options &options)
{
    if (arguments.size() != 1) {
        err() << "Usage: cald-tool " << arguments.value(0) << " takes no positional arguments.\n";
        return 64;
    }
    if (arguments.at(0) == u"oed-decode") {
        return decode(options);
    }
    return validate(options);
}

}
