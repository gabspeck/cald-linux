#pragma once

#include <QAbstractListModel>
#include <QTemporaryFile>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

#include <memory>
#include <vector>

#include "catalogs.h"

/*
 * The study pages: the topics of the original Study Pages popup and the PDF
 * of the one open. QtPdf reads documents from files, so the PDF is copied
 * from the corpus into a private temporary file on the thread pool; the file
 * is removed when another topic opens or the page closes.
 */
class StudyBrowser : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool ready READ isReady NOTIFY readyChanged FINAL)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY errorMessageChanged FINAL)
    Q_PROPERTY(int currentRow READ currentRow NOTIFY documentChanged FINAL)
    Q_PROPERTY(QString title READ title NOTIFY documentChanged FINAL)
    // file: URL of the open document, for PdfDocument.source; empty until ready.
    Q_PROPERTY(QUrl document READ document NOTIFY documentChanged FINAL)

public:
    enum Role { TitleRole = Qt::UserRole + 1, SectionRole, GroupRole, RowRole };

    explicit StudyBrowser(QObject *parent = nullptr);
    ~StudyBrowser() override;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    bool isReady() const
    {
        return m_loaded;
    }
    QString errorMessage() const
    {
        return m_error;
    }
    int currentRow() const
    {
        return m_current;
    }
    QString title() const;
    QUrl document() const;

    Q_INVOKABLE void load();
    // Opens a topic by its original group and row (entry study links), or the
    // first topic for -1.
    Q_INVOKABLE void open(int group, int row);
    Q_INVOKABLE void openRow(int row);
    // Releases the document (the page closed).
    Q_INVOKABLE void close();
    // Prepares a nonmodal print preview; false when no document is available.
    Q_INVOKABLE bool print();
    // Renders every page of `pdf` into a PDF file (print output checks).
    static bool printTo(const QString &pdf, const QString &output, const QString &title);

Q_SIGNALS:
    void readyChanged();
    void errorMessageChanged();
    void documentChanged();

private:
    void setError(const QString &message);
    void show(int index);

    std::vector<cald::StudyTopic> m_topics;
    bool m_loaded = false;
    bool m_loading = false;
    int m_pendingGroup = -2;
    int m_pendingRow = 0;
    int m_current = -1;
    std::unique_ptr<QTemporaryFile> m_file;
    quint64 m_generation = 0;
    QString m_error;
};
