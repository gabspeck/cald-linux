#pragma once

#include <QObject>
#include <QtQml/qqmlregistration.h>

#include "dictionary.h"
#include "personaldata.h"
#include "personalrowsmodel.h"

// The personal library can fail independently of dictionary lookup. Later
// list/note models share this one storage thread and connection.
class PersonalLibrary : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool available READ available NOTIFY statusChanged FINAL)
    Q_PROPERTY(bool opening READ opening NOTIFY statusChanged FINAL)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY statusChanged FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY statusChanged FINAL)
    Q_PROPERTY(PersonalRowsModel *lists READ lists CONSTANT FINAL)
    Q_PROPERTY(PersonalRowsModel *entries READ entries CONSTANT FINAL)
    Q_PROPERTY(qint64 selectedList READ selectedList NOTIFY selectionChanged FINAL)
    Q_PROPERTY(QString selectedName READ selectedName NOTIFY selectionChanged FINAL)
    Q_PROPERTY(int selectedRow READ selectedRow WRITE setSelectedRow NOTIFY selectionChanged FINAL)
    Q_PROPERTY(PersonalRowsModel *notes READ notes CONSTANT FINAL)
    Q_PROPERTY(QStringList notedEntries READ notedEntries NOTIFY notesChanged FINAL)
    Q_PROPERTY(QString noteEntry READ noteEntry NOTIFY noteChanged FINAL)
    Q_PROPERTY(QString noteSense READ noteSense NOTIFY noteChanged FINAL)
    Q_PROPERTY(QString noteLabel READ noteLabel NOTIFY noteChanged FINAL)
    Q_PROPERTY(QString noteTitle READ noteTitle WRITE setNoteTitle NOTIFY noteChanged FINAL)
    Q_PROPERTY(QString noteBody READ noteBody WRITE setNoteBody NOTIFY noteChanged FINAL)
    Q_PROPERTY(bool noteExists READ noteExists NOTIFY notesChanged FINAL)

public:
    explicit PersonalLibrary(QObject *parent = nullptr);
    ~PersonalLibrary() override;
    static PersonalLibrary *instance();
    bool available() const { return m_data.state() == cald::PersonalData::State::Ready && m_corpus > 0; }
    bool opening() const { return m_data.state() == cald::PersonalData::State::Opening; }
    QString errorMessage() const { return m_data.errorMessage().isEmpty() ? m_error : m_data.errorMessage(); }
    bool busy() const { return m_busy; }
    PersonalRowsModel *lists() { return &m_lists; }
    PersonalRowsModel *entries() { return &m_entries; }
    qint64 selectedList() const { return m_selected; }
    QString selectedName() const;
    int selectedRow() const { return m_row; }
    void setSelectedRow(int row);
    cald::PersonalData &storage() { return m_data; }
    qint64 corpusId() const { return m_corpus; }
    // The corpus row of an open dictionary, or 0.
    qint64 corpusId(Dictionary::Kind kind) const;
    // The corpus row of a dictionary source by its identity, or 0 if unknown.
    qint64 corpusIdOf(const QByteArray &identity) const
    {
        return m_corpusIds.value(identity);
    }
    QByteArray identity() const { return m_identity; }

    Q_INVOKABLE void createList(const QString &name);
    Q_INVOKABLE void renameList(const QString &name);
    Q_INVOKABLE void deleteList();
    Q_INVOKABLE void selectList(qint64 id);
    Q_INVOKABLE void addEntry(const QString &entryId, const QString &senseId);
    Q_INVOKABLE void removeEntry();
    Q_INVOKABLE void openEntry();
    QString listText(bool selection) const;
    void reportError(const QString &error);
    PersonalRowsModel *notes() { return &m_notes; }
    QStringList notedEntries() const;
    QString noteEntry() const { return m_noteEntry; }
    QString noteSense() const { return m_noteSense; }
    QString noteLabel() const { return m_noteLabel; }
    QString noteTitle() const { return m_noteTitle; }
    QString noteBody() const { return m_noteBody; }
    bool noteExists() const;
    void setNoteTitle(const QString &title);
    void setNoteBody(const QString &body);
    void beginNote(const QString &entry, const QString &sense);
    void selectNote(int row);
    void saveNote();
    void deleteNote();
    void deleteAllNotes();
    void openNoteEntry();

Q_SIGNALS:
    void statusChanged();
    void selectionChanged();
    // Open an entry of `dictionary` (a Dictionary::Kind), switching to it
    // when it is not the active one.
    void entryRequested(const QString &entryId, const QString &senseId, const QString &query, int dictionary);
    void noteRequested(const QString &entryId, const QString &senseId);
    void notesChanged();
    void noteChanged();

private:
    cald::PersonalData m_data;
    PersonalRowsModel m_lists;
    PersonalRowsModel m_entries;
    PersonalRowsModel m_notes;
    QString m_noteEntry;
    QString m_noteSense;
    qint64 m_noteCorpus = 0; // the dictionary of the note being edited
    QString m_noteLabel;
    QString m_noteTitle;
    QString m_noteBody;
    QStringList m_notedEntries;
    QByteArray m_identity; // of the active dictionary
    QByteArray m_open;     // identities of the open dictionaries when bound
    QHash<QByteArray, qint64> m_corpusIds; // corpus rows by identity
    quint64 m_epoch = 0;
    qint64 m_corpus = 0;
    qint64 m_selected = -1;
    int m_row = -1;
    bool m_busy = false;
    QString m_error;
    void bindCorpus();
    void updateNotedEntries();
    void requestEntry(const QVariantMap &row);
    void startNote(qint64 corpus, const QString &entryId, const QString &senseId, const QString &label);
    void refresh(qint64 preferred);
    QString validName(const QString &name) const;
    void write(cald::PersonalData::Work work, const std::function<void()> &optimistic, bool selectResult = false);
};
