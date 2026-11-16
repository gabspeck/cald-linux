#pragma once

#include <QObject>
#include <QTextLayout>
#include <QImage>
#include <QtQml/qqmlregistration.h>

#include "entrycontroller.h"
#include "picturebrowser.h"
#include "searchmodel.h"

struct OutputParagraph {
    QString text;
    QList<QTextLayout::FormatRange> formats;
    qreal indent = 0;
    QImage image;
};
struct OutputContent {
    QString title;
    QList<OutputParagraph> paragraphs;
    QString imagePath;
    std::shared_ptr<const cald::Corpus> corpus;
};

// Snapshots contain content only: preview/copy never changes navigation,
// selection, personal data, or the live entry's progressive layout.
class OutputControl : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY errorChanged FINAL)
public:
    using QObject::QObject;
    QString errorMessage() const { return m_error; }
    Q_INVOKABLE void copySelection(EntryView *view);
    Q_INVOKABLE void copyEntry(EntryController *controller);
    Q_INVOKABLE void copyResults(SearchModel *model, int row = -1);
    Q_INVOKABLE void printSelection(EntryView *view, const QString &title);
    Q_INVOKABLE void printEntry(EntryController *controller);
    Q_INVOKABLE void printResults(SearchModel *model, int row = -1);
    Q_INVOKABLE void printPicture(PictureBrowser *pictures);

    // The same snapshots and PDF preparation used by the visible commands.
    static OutputContent entry(EntryController *controller);
    static OutputContent results(SearchModel *model, int row = -1);
    static OutputContent selection(EntryView *view, const QString &title);
    static OutputContent picture(PictureBrowser *pictures);
    static bool writePdf(const OutputContent &content, const QString &path);
Q_SIGNALS:
    void errorChanged();
    void copied();
private:
    void submit(OutputContent content, bool copy, bool plainSelection = false);
    QString m_error;
};
