#include "outputcontrol.h"

#include <QAbstractTextDocumentLayout>
#include <QClipboard>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMimeData>
#include <QPointer>
#include <QPrintPreviewDialog>
#include <QPrinter>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextImageFormat>
#include <QThreadPool>
#include <QUrl>

#include "corpus.h"
#include "corpuserror.h"
#include "dictionary.h"

namespace {
const QString attribution = QStringLiteral("Cambridge Advanced Learner’s Dictionary, third edition. © Cambridge University Press 2008");

std::unique_ptr<QTextDocument> document(const OutputContent &content, const QFont &font)
{
    auto doc = std::make_unique<QTextDocument>();
    doc->setDefaultFont(font);
    doc->setMetaInformation(QTextDocument::DocumentTitle, content.title);
    doc->setDocumentMargin(16);
    doc->setPageSize(QSizeF(540, 770));
    QTextCursor cursor(doc.get());
    QTextCharFormat heading;
    heading.setFontWeight(QFont::Bold);
    heading.setFontPointSize(15);
    cursor.insertText(content.title, heading);
    cursor.insertBlock();
    int imageNumber = 0;
    auto insertImage = [&](const QImage &image) {
        if (image.isNull()) return;
        const QUrl url(QStringLiteral("cald-print-image:%1").arg(imageNumber++));
        doc->addResource(QTextDocument::ImageResource, url, image);
        QTextImageFormat format;
        format.setName(url.toString());
        const QSize fitted = image.size().scaled(QSize(490, 600), Qt::KeepAspectRatio);
        format.setWidth(fitted.width());
        format.setHeight(fitted.height());
        cursor.insertImage(format);
        cursor.insertBlock();
    };
    if (!content.imagePath.isEmpty() && content.corpus) {
        const auto image = QImage::fromData(content.corpus->read(QStringLiteral("pict"), content.imagePath));
        if (image.isNull()) throw cald::CorpusError(QStringLiteral("The picture could not be decoded for printing."));
        insertImage(image);
    }
    for (const auto &paragraph : content.paragraphs) {
        QTextBlockFormat block;
        block.setLeftMargin(qBound<qreal>(0, paragraph.indent, 120));
        block.setBottomMargin(5);
        cursor.setBlockFormat(block);
        cursor.setCharFormat(QTextCharFormat());
        const int start = cursor.position();
        QString text = paragraph.text;
        // Reserved icon cells become spaces; no interactive controls are
        // printed, while source emphasis and paragraph boundaries remain.
        text.replace(QChar(cald::EntryIconSlot), u' ');
        text.replace(QChar(cald::EntryIconGap), u' ');
        cursor.insertText(text);
        for (const auto &range : paragraph.formats) {
            QTextCursor formatted(doc.get());
            formatted.setPosition(start + qBound(0, range.start, int(text.size())));
            formatted.setPosition(start + qBound(0, range.start + range.length, int(text.size())), QTextCursor::KeepAnchor);
            QTextCharFormat format = range.format;
            // Paper always has a light background, independent of the app's
            // current light/dark theme.
            if (format.foreground().style() != Qt::NoBrush && format.foreground().color().lightness() > 170)
                format.setForeground(format.foreground().color().darker(220));
            format.clearBackground();
            formatted.mergeCharFormat(format);
        }
        cursor.movePosition(QTextCursor::End);
        cursor.insertBlock();
        insertImage(paragraph.image);
    }
    cursor.setCharFormat(QTextCharFormat());
    cursor.insertBlock();
    cursor.insertText(attribution);
    (void)doc->documentLayout()->documentSize();
    return doc;
}
}

OutputContent OutputControl::entry(EntryController *controller)
{
    OutputContent content;
    if (!controller || !controller->document()) return content;
    content.title = controller->title();
    for (const auto &paragraph : controller->document()->paragraphs)
        content.paragraphs.append({paragraph.text, paragraph.formats, paragraph.indent, paragraph.image});
    return content;
}

OutputContent OutputControl::selection(EntryView *view, const QString &title)
{
    OutputContent content;
    if (!view || !view->hasSelection()) return content;
    content.title = title;
    for (const auto &line : view->selectedText().split(u'\n')) content.paragraphs.append({line, {}, 0, {}});
    return content;
}

OutputContent OutputControl::results(SearchModel *model, int row)
{
    OutputContent content;
    if (!model || model->rowCount() == 0) return content;
    content.title = tr("Results for “%1”").arg(model->query());
    const int first = row >= 0 ? row : 0;
    const int last = row >= 0 ? qMin(row + 1, model->rowCount()) : qMin(1000, model->rowCount());
    for (int i = first; i < last; ++i) {
        const QString text = model->data(model->index(i), SearchModel::DisplayRole).toString();
        QTextCharFormat format;
        const QColor color(model->data(model->index(i), SearchModel::ColourRole).toString());
        if (color.isValid()) format.setForeground(color);
        content.paragraphs.append({text, {{0, int(text.size()), format}}, 0, {}});
    }
    return content;
}

OutputContent OutputControl::picture(PictureBrowser *pictures)
{
    OutputContent content;
    auto *dictionary = Dictionary::instance();
    if (!pictures || pictures->image().isEmpty() || !dictionary) return content;
    content.title = pictures->title();
    content.imagePath = QUrl(pictures->image()).path().mid(QStringLiteral("/pict/").size());
    content.corpus = dictionary->sharedCorpus();
    return content;
}

bool OutputControl::writePdf(const OutputContent &content, const QString &path)
{
    if (content.title.isEmpty()) return false;
    try {
        auto doc = document(content, QGuiApplication::font());
        QPrinter printer(QPrinter::HighResolution);
        printer.setOutputFormat(QPrinter::PdfFormat);
        printer.setOutputFileName(path);
        printer.setDocName(content.title);
        doc->print(&printer);
        return printer.printerState() != QPrinter::Error && QFileInfo(path).size() > 0;
    } catch (const std::exception &) { return false; }
}

void OutputControl::submit(OutputContent content, bool copy, bool plainSelection)
{
    if (content.title.isEmpty()) return;
    const QFont font = QGuiApplication::font();
    QThread *gui = thread();
    QPointer<OutputControl> self(this);
    QThreadPool::globalInstance()->start([self, content = std::move(content), copy, plainSelection, font, gui] {
        std::shared_ptr<QTextDocument> prepared;
        QString error;
        try {
            auto doc = document(content, font);
            doc->moveToThread(gui);
            prepared = std::shared_ptr<QTextDocument>(doc.release(), [](QTextDocument *value) { value->deleteLater(); });
        } catch (const std::exception &failure) { error = QString::fromLocal8Bit(failure.what()); }
        if (!self) return;
        QMetaObject::invokeMethod(self, [self, prepared, content, error, copy, plainSelection] {
            if (!self) return;
            self->m_error = error;
            Q_EMIT self->errorChanged();
            if (!prepared) return;
            if (copy) {
                auto *mime = new QMimeData;
                QString plain = prepared->toPlainText();
                if (plainSelection) {
                    QStringList lines;
                    for (const auto &paragraph : content.paragraphs) lines.append(paragraph.text);
                    plain = lines.join(u'\n'); // preserve the exact selected words
                }
                mime->setText(plain);
                mime->setHtml(prepared->toHtml());
                QGuiApplication::clipboard()->setMimeData(mime);
                Q_EMIT self->copied();
                return;
            }
            auto printer = std::make_shared<QPrinter>(QPrinter::HighResolution);
            printer->setDocName(content.title);
            auto *preview = new QPrintPreviewDialog(printer.get());
            preview->setObjectName(QStringLiteral("contentPrintPreview"));
            preview->setWindowTitle(content.title);
            preview->setAttribute(Qt::WA_DeleteOnClose);
            preview->setWindowModality(Qt::NonModal);
            connect(preview, &QPrintPreviewDialog::paintRequested, preview, [prepared, printer](QPrinter *target) { prepared->print(target); });
            preview->show();
        }, Qt::QueuedConnection);
    });
}

void OutputControl::copySelection(EntryView *view) { submit(selection(view, tr("Selected Dictionary Text")), true, true); }
void OutputControl::copyEntry(EntryController *controller) { submit(entry(controller), true); }
void OutputControl::copyResults(SearchModel *model, int row) { submit(results(model, row), true); }
void OutputControl::printSelection(EntryView *view, const QString &title) { submit(selection(view, title), false); }
void OutputControl::printEntry(EntryController *controller) { submit(entry(controller), false); }
void OutputControl::printResults(SearchModel *model, int row) { submit(results(model, row), false); }
void OutputControl::printPicture(PictureBrowser *pictures) { submit(picture(pictures), false); }
