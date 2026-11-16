#include "librarycontrol.h"

#include <QAbstractTextDocumentLayout>
#include <QClipboard>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMetaMethod>
#include <QPointer>
#include <QPrintPreviewDialog>
#include <QPrinter>
#include <QQmlEngine>
#include <QQmlListReference>
#include <QTextDocument>
#include <QThreadPool>

#include <memory>

#include "entrylinks.h"
#include "corpuserror.h"

namespace {
std::unique_ptr<QTextDocument> document(const QString &text, const QString &title, const QFont &font)
{
    auto doc = std::make_unique<QTextDocument>();
    doc->setDefaultFont(font);
    doc->setMetaInformation(QTextDocument::DocumentTitle, title);
    doc->setPlainText(text);
    return doc;
}
}

PersonalLibrary *LibraryControl::library() const
{
    if (QQmlEngine *engine = qmlEngine(this)) {
        return engine->singletonInstance<PersonalLibrary *>("io.gabriels.cald3.services", "PersonalLibrary");
    }
    return PersonalLibrary::instance();
}

void LibraryControl::setPageActions(QObject *menu, QObject *page)
{
    QQmlListReference target(menu, "children");
    const QQmlListReference source(page, "actions");
    if (!target.isValid() || !source.isValid()) return;
    target.clear();
    for (qsizetype i = 0; i < source.count(); ++i) target.append(source.at(i));
}

void LibraryControl::showPage(QObject *pageStack, QQuickItem *page)
{
    QObject *layers = pageStack ? pageStack->property("layers").value<QObject *>() : nullptr;
    // A page pushed again while its closing transition still runs is left
    // transparent by that transition: make it opaque once the layers settle.
    if (layers && page && layers->property("busy").toBool()) {
        if (m_pendingConnection) {
            QObject::disconnect(*m_pendingConnection);
        }
        const QMetaMethod busyChanged = layers->metaObject()->method(layers->metaObject()->indexOfSignal("busyChanged()"));
        m_pendingConnection = std::make_shared<QMetaObject::Connection>(
            QObject::connect(layers, busyChanged, this, metaObject()->method(metaObject()->indexOfSlot("repairShownPage()"))));
        m_pendingStack = pageStack;
        m_pendingPage = page;
    }
    if (!layers || !QMetaObject::invokeMethod(layers, "pushItem", Q_ARG(QQuickItem *, page))) {
        if (auto *lib = library()) {
            lib->reportError(tr("The list page could not be opened. Restart CALD3 and try again."));
        }
    }
}

void LibraryControl::repairShownPage()
{
    QObject *layers = m_pendingStack ? m_pendingStack->property("layers").value<QObject *>() : nullptr;
    if (layers && layers->property("busy").toBool()) {
        return; // still settling
    }
    if (m_pendingConnection) {
        QObject::disconnect(*m_pendingConnection);
        m_pendingConnection.reset();
    }
    if (m_pendingPage && m_pendingPage->isVisible() && m_pendingPage->opacity() < 1) {
        m_pendingPage->setOpacity(1);
    }
    m_pendingStack.clear();
    m_pendingPage.clear();
}

void LibraryControl::hidePage(QObject *pageStack)
{
    QObject *layers = pageStack ? pageStack->property("layers").value<QObject *>() : nullptr;
    if (layers) {
        QMetaObject::invokeMethod(layers, "popCurrentItem");
    }
}

void LibraryControl::hideAllPages(QObject *pageStack)
{
    QObject *layers = pageStack ? pageStack->property("layers").value<QObject *>() : nullptr;
    while (layers && layers->property("depth").toInt() > 1) {
        QMetaObject::invokeMethod(layers, "popCurrentItem");
    }
}

void LibraryControl::handleEntryAction(const QString &href)
{
    if (auto *lib = library()) {
        try {
            const auto link = cald::parseEntryLink(href);
            if (link.kind == cald::EntryLink::Kind::Action && link.target == u"note") {
                Q_EMIT lib->noteRequested(link.args.value(QStringLiteral("id")), link.args.value(QStringLiteral("sense")));
            }
        } catch (const cald::CorpusError &error) {
            lib->reportError(error.message());
        }
    }
}

void LibraryControl::copyList(bool selection)
{
    if (PersonalLibrary *lib = library()) {
        QGuiApplication::clipboard()->setText(lib->listText(selection));
    }
}

bool LibraryControl::writePdf(const QString &text, const QString &title, const QString &path)
{
    QPrinter printer(QPrinter::HighResolution);
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setOutputFileName(path);
    printer.setDocName(title);
    auto doc = document(text, title, QGuiApplication::font());
    doc->print(&printer);
    return printer.printerState() != QPrinter::Error && QFileInfo(path).size() > 0;
}

void LibraryControl::printList(bool selection)
{
    PersonalLibrary *lib = library();
    if (!lib || lib->busy() || lib->entries()->rowCount() == 0) {
        return;
    }
    const QString text = lib->listText(selection);
    if (text.isEmpty()) {
        return;
    }
    const QString title = lib->selectedName();
    const QFont font = QGuiApplication::font();
    QThread *gui = thread();
    QPointer<LibraryControl> self(this);
    // Build and paginate before opening the native preview. The preview owns
    // the prepared document and changes neither lists nor reading history.
    QThreadPool::globalInstance()->start([self, text, title, font, gui] {
        auto prepared = document(text, title, font);
        prepared->setPageSize(QSizeF(540, 770));
        (void)prepared->documentLayout()->documentSize();
        prepared->moveToThread(gui);
        const std::shared_ptr<QTextDocument> doc(prepared.release(), [](QTextDocument *value) { value->deleteLater(); });
        if (!self) {
            return;
        }
        QMetaObject::invokeMethod(self, [self, doc, title] {
            if (!self) {
                return;
            }
            auto printer = std::make_shared<QPrinter>(QPrinter::HighResolution);
            printer->setDocName(title);
            auto *preview = new QPrintPreviewDialog(printer.get());
            preview->setObjectName(QStringLiteral("listPrintPreview"));
            preview->setWindowTitle(title);
            preview->setAttribute(Qt::WA_DeleteOnClose);
            preview->setWindowModality(Qt::NonModal);
            connect(preview, &QPrintPreviewDialog::paintRequested, preview, [doc, printer](QPrinter *target) { doc->print(target); });
            preview->show();
        });
    });
}
