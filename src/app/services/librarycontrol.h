#pragma once

#include <QObject>
#include <QtQml/qqmlregistration.h>
#include <QPointer>
#include <QQuickItem>

#include <memory>

#include "personallibrary.h"

class LibraryControl : public QObject
{
    Q_OBJECT
    QML_ELEMENT
public:
    using QObject::QObject;
    PersonalLibrary *library() const;
    Q_INVOKABLE void createList(const QString &name) { if (auto *lib = library()) lib->createList(name); }
    Q_INVOKABLE void renameList(const QString &name) { if (auto *lib = library()) lib->renameList(name); }
    Q_INVOKABLE void deleteList() { if (auto *lib = library()) lib->deleteList(); }
    Q_INVOKABLE void addEntry(const QString &entry, const QString &sense) { if (auto *lib = library()) lib->addEntry(entry, sense); }
    Q_INVOKABLE void removeEntry() { if (auto *lib = library()) lib->removeEntry(); }
    Q_INVOKABLE void openEntry() { if (auto *lib = library()) lib->openEntry(); }
    Q_INVOKABLE void setSelectedRow(int row) { if (auto *lib = library()) lib->setSelectedRow(row); }
    Q_INVOKABLE int listIndex(qint64 id) const { return library() ? library()->lists()->indexOfId(id) : -1; }
    Q_INVOKABLE void selectListAt(int index)
    {
        if (auto *lib = library()) lib->selectList(lib->lists()->row(index).value(QStringLiteral("rowId")).toLongLong());
    }
    Q_INVOKABLE void copyList(bool selection);
    Q_INVOKABLE void printList(bool selection);
    Q_INVOKABLE void setPageActions(QObject *menu, QObject *page);
    Q_INVOKABLE void showPage(QObject *pageStack, QQuickItem *page);
    Q_INVOKABLE void hidePage(QObject *pageStack);
    // Closes every page above the window's columns.
    Q_INVOKABLE void hideAllPages(QObject *pageStack);
    Q_INVOKABLE void beginNote(const QString &entry, const QString &sense) { if (auto *lib = library()) lib->beginNote(entry, sense); }
    Q_INVOKABLE void selectNote(int row) { if (auto *lib = library()) lib->selectNote(row); }
    Q_INVOKABLE void setNoteTitle(const QString &text) { if (auto *lib = library()) lib->setNoteTitle(text); }
    Q_INVOKABLE void setNoteBody(const QString &text) { if (auto *lib = library()) lib->setNoteBody(text); }
    Q_INVOKABLE void saveNote() { if (auto *lib = library()) lib->saveNote(); }
    Q_INVOKABLE void deleteNote() { if (auto *lib = library()) lib->deleteNote(); }
    Q_INVOKABLE void deleteAllNotes() { if (auto *lib = library()) lib->deleteAllNotes(); }
    Q_INVOKABLE void openNoteEntry() { if (auto *lib = library()) lib->openNoteEntry(); }
    Q_INVOKABLE void handleEntryAction(const QString &href);
private Q_SLOTS:
    void repairShownPage();

private:
    QPointer<QObject> m_pendingStack;
    QPointer<QQuickItem> m_pendingPage;
    std::shared_ptr<QMetaObject::Connection> m_pendingConnection;

public:
    // The same document used for preview, for automated output verification.
    static bool writePdf(const QString &text, const QString &title, const QString &path);
};
