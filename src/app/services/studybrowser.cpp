#include "studybrowser.h"

#include <QCoreApplication>
#include <QBuffer>
#include <QDir>
#include <QPainter>
#include <QPdfDocument>
#include <QPointer>
#include <QPrintPreviewDialog>
#include <QPrinter>
#include <QStandardPaths>
#include <QThread>
#include <QThreadPool>

#include "corpus.h"
#include "corpuserror.h"
#include "dictionary.h"
#include "residentmemory.h"

namespace {

// Renders every page of `document` onto `printer`, scaled to the page.
void paintPage(QPainter &painter, const QImage &image, const QString &title)
{
    const QRect viewport = painter.viewport();
    const int footer = qMax(36, viewport.height() / 35);
    const QRect area = viewport.adjusted(0, footer, 0, -footer);
    const QSize size = image.size().scaled(area.size(), Qt::KeepAspectRatio);
    painter.drawImage(QRect(area.topLeft() + QPoint((area.width() - size.width()) / 2, 0), size), image);
    painter.setPen(Qt::black);
    painter.drawText(viewport.adjusted(0, 0, 0, -viewport.height() + footer), Qt::AlignLeft | Qt::AlignVCenter, title);
    QFont font = painter.font();
    font.setPointSize(8);
    painter.setFont(font);
    painter.drawText(viewport.adjusted(0, viewport.height() - footer, 0, 0), Qt::AlignLeft | Qt::AlignVCenter,
        QStringLiteral("Cambridge Advanced Learner’s Dictionary, third edition. © Cambridge University Press 2008"));
}

bool render(QPdfDocument &document, QPrinter &printer)
{
    QPainter painter;
    if (document.status() != QPdfDocument::Status::Ready || !painter.begin(&printer)) {
        return false;
    }
    for (int page = 0; page < document.pageCount(); ++page) {
        if (page > 0 && !printer.newPage()) {
            return false;
        }
        const QRect area = painter.viewport();
        const QSizeF points = document.pagePointSize(page);
        const QSize size = points.scaled(area.size(), Qt::KeepAspectRatio).toSize();
        const QImage image = document.render(page, size);
        paintPage(painter, image, printer.docName());
    }
    return painter.end();
}

}

StudyBrowser::StudyBrowser(QObject *parent)
    : QAbstractListModel(parent)
{
    if (Dictionary *dictionary = Dictionary::instance()) {
        connect(dictionary, &Dictionary::corpusChanged, this, [this] {
            close();
            beginResetModel();
            m_topics.clear();
            m_loaded = false;
            endResetModel();
            Q_EMIT readyChanged();
        });
    }
}

StudyBrowser::~StudyBrowser() = default;

int StudyBrowser::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_topics.size());
}

QVariant StudyBrowser::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount()) {
        return {};
    }
    const cald::StudyTopic &topic = m_topics[size_t(index.row())];
    switch (role) {
    case Qt::DisplayRole:
    case TitleRole:
        return topic.title;
    case SectionRole:
        return topic.group == 0 ? tr("Vocabulary, grammar and pronunciation") : tr("General information");
    case GroupRole:
        return topic.group;
    case RowRole:
        return topic.row;
    default:
        return {};
    }
}

QHash<int, QByteArray> StudyBrowser::roleNames() const
{
    return {{TitleRole, "title"}, {SectionRole, "section"}, {GroupRole, "group"}, {RowRole, "topicRow"}};
}

QString StudyBrowser::title() const
{
    return m_current >= 0 && m_current < rowCount() ? m_topics[size_t(m_current)].title : QString();
}

QUrl StudyBrowser::document() const
{
    return m_file ? QUrl::fromLocalFile(m_file->fileName()) : QUrl();
}

void StudyBrowser::setError(const QString &message)
{
    if (m_error != message) {
        m_error = message;
        Q_EMIT errorMessageChanged();
    }
}

void StudyBrowser::load()
{
    if (m_loaded || m_loading) {
        return;
    }
    Dictionary *dictionary = Dictionary::instance();
    const auto corpus = dictionary ? dictionary->sharedCorpus() : nullptr;
    if (!corpus) {
        setError(tr("No dictionary is open."));
        return;
    }
    m_loading = true;
    QPointer<StudyBrowser> self(this);
    QThreadPool::globalInstance()->start([self, corpus] {
        std::vector<cald::StudyTopic> topics;
        QString error;
        try {
            topics = cald::studyTopics(*corpus);
        } catch (const cald::CorpusError &failure) {
            error = failure.message();
        }
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, topics = std::move(topics), error] {
            if (!self) {
                return;
            }
            self->m_loading = false;
            self->beginResetModel();
            self->m_topics = topics;
            self->endResetModel();
            self->m_loaded = error.isEmpty();
            self->setError(error.isEmpty() ? QString() : tr("The study pages could not be listed: %1").arg(error));
            Q_EMIT self->readyChanged();
            if (self->m_pendingGroup != -2) {
                const int group = self->m_pendingGroup;
                self->m_pendingGroup = -2;
                self->open(group, self->m_pendingRow);
            }
        }, Qt::QueuedConnection);
    });
}

void StudyBrowser::open(int group, int row)
{
    if (!m_loaded) {
        m_pendingGroup = group;
        m_pendingRow = row;
        load();
        return;
    }
    for (size_t i = 0; i < m_topics.size(); ++i) {
        if (m_topics[i].group == group && m_topics[i].row == row) {
            show(int(i));
            return;
        }
    }
    if (m_current < 0) {
        show(0);
    }
}

void StudyBrowser::openRow(int row)
{
    if (row >= 0 && row < rowCount()) {
        show(row);
    }
}

void StudyBrowser::show(int index)
{
    if (index == m_current && m_file) {
        ++m_generation; // supersede any other pending topic without reloading this one
        return;
    }
    Dictionary *dictionary = Dictionary::instance();
    const auto corpus = dictionary ? dictionary->sharedCorpus() : nullptr;
    if (!corpus || index < 0 || index >= rowCount()) {
        return;
    }
    const quint64 generation = ++m_generation;
    const QString path = m_topics[size_t(index)].path;
    const QString title = m_topics[size_t(index)].title;
    QThread *gui = thread();
    QPointer<StudyBrowser> self(this);
    QThreadPool::globalInstance()->start([self, corpus, path, title, generation, gui, index] {
        auto file = std::make_shared<std::unique_ptr<QTemporaryFile>>();
        QString error;
        try {
            const QByteArray data = corpus->read(QStringLiteral("study_pages"), path);
            const QString folder = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
            QDir().mkpath(folder);
            *file = std::make_unique<QTemporaryFile>(QDir(folder).filePath(QStringLiteral("study-XXXXXX.pdf")));
            if (!(*file)->open() || (*file)->write(data) != data.size() || !(*file)->flush()) {
                error = tr("The study page could not be prepared in %1.").arg(folder);
                file->reset();
            } else {
                (*file)->close();
                (*file)->moveToThread(gui);
            }
        } catch (const cald::CorpusError &failure) {
            error = failure.message();
        }
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, index, generation, file, error, title] {
            if (!self || generation != self->m_generation) {
                return; // another topic was chosen meanwhile
            }
            if (!error.isEmpty()) {
                self->setError(tr("“%1” could not be opened: %2").arg(title, error));
                return;
            }
            self->setError({});
            self->m_file = std::move(*file);
            self->m_current = index;
            Q_EMIT self->documentChanged();
        }, Qt::QueuedConnection);
    });
}

void StudyBrowser::close()
{
    ++m_generation;
    if (m_file) {
        m_file.reset(); // removes the temporary copy
        Q_EMIT documentChanged();
        cald::releaseIdleMemoryLater(); // after the PDF view lets go of it
    }
}

bool StudyBrowser::print()
{
    if (!m_file) return false;
    QFile source(m_file->fileName());
    if (!source.open(QIODevice::ReadOnly)) return false;
    // Snapshot the file: changing or closing the topic remains independent.
    const QByteArray bytes = source.readAll();
    const QString heading = title();
    QPointer<StudyBrowser> self(this);
    QThreadPool::globalInstance()->start([self, bytes, heading] {
        QBuffer buffer;
        buffer.setData(bytes);
        buffer.open(QIODevice::ReadOnly);
        QPdfDocument pdf;
        pdf.load(&buffer);
        auto images = std::make_shared<QList<QImage>>();
        for (int page = 0; page < pdf.pageCount(); ++page) {
            const QSize size = (pdf.pagePointSize(page) * (150.0 / 72.0)).toSize();
            images->append(pdf.render(page, size));
        }
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, images, heading] {
            if (!self) return;
            if (images->isEmpty()) { self->setError(tr("The study print preview could not be prepared.")); return; }
            auto printer = std::make_shared<QPrinter>(QPrinter::HighResolution);
            printer->setDocName(heading);
            auto *preview = new QPrintPreviewDialog(printer.get());
            preview->setObjectName(QStringLiteral("studyPrintPreview"));
            preview->setWindowTitle(heading);
            preview->setAttribute(Qt::WA_DeleteOnClose);
            preview->setWindowModality(Qt::NonModal);
            connect(preview, &QPrintPreviewDialog::paintRequested, preview, [images, printer, heading](QPrinter *target) {
                QPainter painter(target);
                for (qsizetype page = 0; page < images->size(); ++page) {
                    if (page > 0) target->newPage();
                    paintPage(painter, images->at(page), heading);
                }
            });
            preview->show();
        }, Qt::QueuedConnection);
    });
    return true;
}

bool StudyBrowser::printTo(const QString &pdfFile, const QString &output, const QString &title)
{
    QPdfDocument pdf;
    if (pdf.load(pdfFile) != QPdfDocument::Error::None) {
        return false;
    }
    QPrinter printer(QPrinter::HighResolution);
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setOutputFileName(output);
    printer.setDocName(title);
    printer.setResolution(150);
    return render(pdf, printer);
}
