#pragma once

#include <QObject>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

/*
 * Requests from pages created on first use (SMART, advanced search,
 * pictures) to the main window. Every PageRouter shares one channel: a page
 * calls its router's methods, and the main window's router emits them as
 * signals. (Calls and signals on QML page types cannot compile to C++.)
 */
class PageRouter : public QObject
{
    Q_OBJECT
    QML_ELEMENT
public:
    explicit PageRouter(QObject *parent = nullptr);

    // Open an entry at a meaning in the main window.
    Q_INVOKABLE void openEntry(const QString &entryId, const QString &focus, const QString &context, const QString &highlight);
    // Look up a word (double-clicked on a page) in the main window.
    Q_INVOKABLE void lookUp(const QString &text);
    // Show a SMART category.
    Q_INVOKABLE void openCategory(const QString &code, const QStringList &also);

    // From the main window to its pages: show a category, a picture (-1 for
    // the one last shown), or practise a word.
    Q_INVOKABLE void showCategory(const QString &code, const QStringList &also);
    Q_INVOKABLE void showPicture(int tocRow, const QString &area);
    Q_INVOKABLE void showPractice(const QString &word, const QString &ukPath, const QString &usPath);
    // A study page by its original group and row (-1: the one last shown).
    Q_INVOKABLE void showStudy(int group, int row);
    // A help topic: a page's route ("smart", "exercises"), a native topic,
    // an original help path, or "" for the welcome page.
    Q_INVOKABLE void showHelp(const QString &route);

Q_SIGNALS:
    void entryRequested(const QString &entryId, const QString &focus, const QString &context, const QString &highlight);
    void lookupRequested(const QString &text);
    void categoryRequested(const QString &code, const QStringList &also);
    void categoryShown(const QString &code, const QStringList &also);
    void pictureShown(int tocRow, const QString &area);
    void practiceShown(const QString &word, const QString &ukPath, const QString &usPath);
    void studyShown(int group, int row);
    void helpShown(const QString &route);
};
