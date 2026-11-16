#include "webprinter.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPainter>
#include <QPdfDocument>
#include <QPrintPreviewDialog>
#include <QPrinter>
#include <QQmlEngine>
#include <QThreadPool>

void WebPrinter::fail(const QString &message)
{
    m_error = message;
    Q_EMIT errorMessageChanged();
}

void WebPrinter::preview(QObject *view, const QString &title)
{
    if (!m_path.isEmpty()) return;
    m_temp = std::make_shared<QTemporaryDir>();
    start(view, title, m_temp->filePath(QStringLiteral("exercise.pdf")), true);
}

void WebPrinter::exportPdf(QObject *view, const QString &title, const QString &path)
{
    start(view, title, path, false);
}

void WebPrinter::start(QObject *view, const QString &title, const QString &path, bool preview)
{
    if (!view || !m_path.isEmpty()) return;
    m_view = view;
    m_path = path;
    m_title = title;
    m_preview = preview;
    connect(view, &QObject::destroyed, this, [this, path] {
        if (m_path == path) m_path.clear();
    });
    fail({});
    connect(view, SIGNAL(pdfPrintingFinished(QString,bool)), this, SLOT(pdfFinished(QString,bool)), Qt::UniqueConnection);
    auto *engine = qmlEngine(view);
    if (!engine) { m_path.clear(); return; }
    const QByteArray encoded = QJsonDocument(QJsonArray{title}).toJson(QJsonDocument::Compact);
    const QString label = QString::fromUtf8(encoded.mid(1, encoded.size() - 2));
    // Print-only annotations preserve the screen, answers and frame state.
    // Chromium's frameset printing otherwise omits the picture's title.
    const QString script = QStringLiteral(
        "(()=>{const f=document.getElementById('pehead');const d=f?f.contentDocument:document;"
        "if(!d||!d.body)return '';d.querySelectorAll('[data-cald-print]').forEach(n=>n.remove());"
        "const style=d.createElement('style');style.dataset.caldPrint='yes';"
        "style.textContent='[data-cald-print-heading],[data-cald-print-source]{display:none}'"
        "+'@media print{[data-cald-print-heading],[data-cald-print-source]{display:block!important}'"
        "+'[data-cald-print-heading]{font-size:14pt;font-weight:bold}[data-cald-print-source]{font-size:8pt}}';"
        "d.head.appendChild(style);const h=d.createElement('div');h.dataset.caldPrint='yes';"
        "h.setAttribute('data-cald-print-heading','');h.textContent=%1;d.body.prepend(h);"
        "const s=d.createElement('div');s.dataset.caldPrint='yes';s.setAttribute('data-cald-print-source','');"
        "s.textContent='Cambridge Advanced Learner’s Dictionary, third edition © Cambridge University Press 2008';"
        "d.body.appendChild(s);return 'ready';})()").arg(label);
    QJSValue factory = engine->evaluate(QStringLiteral(
        "(function(receiver){return function(value){try{receiver.printPrepared(typeof value==='string'?value:'');}catch(e){}};})"));
    const QJSValue callback = factory.call({engine->newQObject(this)});
    if (!QMetaObject::invokeMethod(view, "runJavaScript", Q_ARG(QString, script), Q_ARG(QJSValue, callback))) {
        m_path.clear();
        fail(tr("The exercise could not be prepared for printing."));
    }
}

void WebPrinter::printPrepared(const QString &result)
{
    if (m_path.isEmpty()) return;
    if (!m_view || result != u"ready" || !QMetaObject::invokeMethod(m_view, "printToPdf", Q_ARG(QString, m_path))) {
        const QString path = m_path;
        m_path.clear();
        fail(tr("The exercise could not be prepared for printing."));
        Q_EMIT exported(path, false);
    }
}

void WebPrinter::pdfFinished(const QString &path, bool success)
{
    if (path != m_path) return;
    m_path.clear();
    if (m_view) {
        const QString cleanup = QStringLiteral("(()=>{const f=document.getElementById('pehead');const d=f?f.contentDocument:document;"
            "if(d)d.querySelectorAll('[data-cald-print]').forEach(n=>n.remove());})()");
        QMetaObject::invokeMethod(m_view, "runJavaScript", Q_ARG(QString, cleanup));
    }
    if (!success || QFileInfo(path).size() == 0) {
        fail(tr("The exercise could not be prepared for printing."));
        Q_EMIT exported(path, false);
        return;
    }
    Q_EMIT exported(path, true);
    if (!m_preview) return;
    const QString title = m_title;
    const auto storage = m_temp;
    QPointer<WebPrinter> self(this);
    QThreadPool::globalInstance()->start([self, path, title, storage] {
        Q_UNUSED(storage)
        QPdfDocument document;
        auto images = std::make_shared<QList<QImage>>();
        if (document.load(path) == QPdfDocument::Error::None) {
            for (int page = 0; page < document.pageCount(); ++page) {
                const QSize size = (document.pagePointSize(page) * (150.0 / 72.0)).toSize();
                images->append(document.render(page, size));
            }
        }
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, images, title] {
            if (!self) return;
            if (images->isEmpty()) {
                self->fail(tr("The print preview could not be prepared."));
                return;
            }
            auto printer = std::make_shared<QPrinter>(QPrinter::HighResolution);
            printer->setDocName(title);
            auto *preview = new QPrintPreviewDialog(printer.get());
            preview->setObjectName(QStringLiteral("exercisePrintPreview"));
            preview->setWindowTitle(title);
            preview->setAttribute(Qt::WA_DeleteOnClose);
            preview->setWindowModality(Qt::NonModal);
            connect(preview, &QPrintPreviewDialog::paintRequested, preview, [images, printer](QPrinter *target) {
                QPainter painter(target);
                for (qsizetype page = 0; page < images->size(); ++page) {
                    if (page > 0) target->newPage();
                    const QImage &image = images->at(page);
                    const QSize size = image.size().scaled(painter.viewport().size(), Qt::KeepAspectRatio);
                    painter.drawImage(QRect(painter.viewport().topLeft(), size), image);
                }
            });
            preview->show();
        }, Qt::QueuedConnection);
    });
}
