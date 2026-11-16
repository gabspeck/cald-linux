#include "personallibrary.h"

#include <QDateTime>
#include <QPointer>
#include <QSet>

#include "dictionary.h"
#include "normalize.h"
#include "searchindex.h"

namespace {
PersonalLibrary *s_library = nullptr;
using Store = cald::PersonalData;

QString nameKey(const QString &name)
{
    return name.normalized(QString::NormalizationForm_KC).toCaseFolded();
}

QVariantList members(QSqlDatabase &db, qint64 list, const std::shared_ptr<const cald::SearchIndex> &index)
{
    QVariantList rows;
    QSet<QString> wanted;
    auto query = Store::execute(db, QStringLiteral("SELECT entry_id, sense_id FROM list_item WHERE list_id = ? ORDER BY position"), {list});
    while (query.next()) {
        const QString entry = query.value(0).toString();
        const QString sense = query.value(1).toString();
        wanted.insert(sense.isEmpty() ? entry : sense);
        rows.append(QVariantMap{{QStringLiteral("entryId"), entry}, {QStringLiteral("senseId"), sense}});
    }
    // Resolve source display labels on the storage thread, once per list.
    // The mapped index stays alive through the request; no UI-thread scan.
    QHash<QString, QString> labels;
    for (const auto &record : index->records(cald::index::Dictionary)) {
        if (wanted.isEmpty()) {
            break;
        }
        const QString id = index->string(record.sourceId);
        if (wanted.remove(id)) {
            labels.insert(id, cald::plainText(index->string(record.display)).simplified());
        }
    }
    for (QVariant &value : rows) {
        QVariantMap row = value.toMap();
        const QString entry = row.value(QStringLiteral("entryId")).toString();
        const QString sense = row.value(QStringLiteral("senseId")).toString();
        QString label = labels.value(sense.isEmpty() ? entry : sense);
        if (label.isEmpty()) {
            const quint32 anchor = index->findAnchor(entry.toUtf8());
            label = anchor != cald::index::NoEntry
                ? cald::plainText(index->string(index->entries()[index->anchors()[anchor].entry].title)).simplified()
                : PersonalLibrary::tr("Unavailable entry %1").arg(entry);
        }
        row.insert(QStringLiteral("label"), label);
        value = row;
    }
    return rows;
}
}

PersonalLibrary::PersonalLibrary(QObject *parent)
    : QObject(parent)
{
    Q_ASSERT(!s_library);
    s_library = this;
    connect(&m_notes, &PersonalRowsModel::countChanged, this, [this] {
        QSet<QString> entries;
        for (const QVariant &value : m_notes.rows()) {
            entries.insert(value.toMap().value(QStringLiteral("entryId")).toString());
        }
        m_notedEntries = entries.values();
        m_notedEntries.sort();
        Q_EMIT notesChanged();
    });
    connect(&m_data, &Store::stateChanged, this, &PersonalLibrary::bindCorpus);
    if (Dictionary *dictionary = Dictionary::instance()) {
        connect(dictionary, &Dictionary::readyChanged, this, &PersonalLibrary::bindCorpus);
    }
}

PersonalLibrary::~PersonalLibrary()
{
    s_library = nullptr;
}

PersonalLibrary *PersonalLibrary::instance()
{
    return s_library;
}

void PersonalLibrary::reportError(const QString &error)
{
    m_error = error;
    Q_EMIT statusChanged();
}

void PersonalLibrary::bindCorpus()
{
    Dictionary *dictionary = Dictionary::instance();
    const QByteArray identity = dictionary && dictionary->isReady() ? dictionary->index()->contentHash() : QByteArray();
    if (!identity.isEmpty() && identity == m_identity) {
        Q_EMIT statusChanged();
        return;
    }
    ++m_epoch;
    m_identity.clear();
    m_corpus = 0;
    m_selected = -1;
    m_row = -1;
    m_busy = false;
    m_lists.replace({});
    m_entries.replace({});
    m_notes.replace({});
    m_noteEntry.clear();
    m_noteSense.clear();
    m_noteLabel.clear();
    m_noteTitle.clear();
    m_noteBody.clear();
    Q_EMIT notesChanged();
    Q_EMIT noteChanged();
    Q_EMIT selectionChanged();
    Q_EMIT statusChanged();
    if (m_data.state() != Store::State::Ready || identity.isEmpty()) {
        return;
    }
    m_identity = identity;
    m_busy = true;
    Q_EMIT statusChanged();
    const quint64 epoch = m_epoch;
    QPointer<PersonalLibrary> self(this);
    m_data.transact([identity](QSqlDatabase &db) -> QVariant {
        const QString hash = QString::fromLatin1(identity);
        Store::execute(db, QStringLiteral("INSERT INTO corpus(identity) VALUES(?) ON CONFLICT(identity) DO NOTHING"), {hash});
        auto query = Store::execute(db, QStringLiteral("SELECT id FROM corpus WHERE identity = ?"), {hash});
        if (!query.next()) {
            throw cald::PersonalDataError(QStringLiteral("The personal corpus could not be selected."));
        }
        return query.value(0);
    }, [self, epoch](QVariant id, QString error) {
        if (!self || self->m_epoch != epoch) {
            return;
        }
        if (!error.isEmpty()) {
            self->m_identity.clear();
            self->m_busy = false;
            self->reportError(error);
            return;
        }
        self->m_corpus = id.toLongLong();
        self->refresh(-1);
    });
}

QString PersonalLibrary::selectedName() const
{
    for (const QVariant &value : m_lists.rows()) {
        const auto row = value.toMap();
        if (row.value(QStringLiteral("rowId")).toLongLong() == m_selected) {
            return row.value(QStringLiteral("name")).toString();
        }
    }
    return {};
}

void PersonalLibrary::setSelectedRow(int row)
{
    const int valid = row >= 0 && row < m_entries.rowCount() ? row : -1;
    if (m_row != valid) {
        m_row = valid;
        Q_EMIT selectionChanged();
    }
}

void PersonalLibrary::refresh(qint64 preferred)
{
    const auto index = Dictionary::instance()->index();
    const qint64 corpus = m_corpus;
    const quint64 epoch = m_epoch;
    m_busy = true;
    Q_EMIT statusChanged();
    QPointer<PersonalLibrary> self(this);
    m_data.transact([corpus, preferred, index](QSqlDatabase &db) {
        QVariantList lists;
        qint64 selected = -1;
        auto query = Store::execute(db, QStringLiteral("SELECT id, name FROM list WHERE corpus_id = ? ORDER BY name_key, id"), {corpus});
        while (query.next()) {
            const qint64 id = query.value(0).toLongLong();
            lists.append(QVariantMap{{QStringLiteral("rowId"), id}, {QStringLiteral("name"), query.value(1)}});
            if (selected < 0 || id == preferred) {
                selected = id;
            }
        }
        QVariantList notes;
        auto saved = Store::execute(db, QStringLiteral("SELECT entry_id, sense_id, title, body, modified FROM note "
                                                       "WHERE corpus_id = ? ORDER BY modified DESC, entry_id, sense_id"), {corpus});
        while (saved.next()) {
            const QString entry = saved.value(0).toString();
            const QString title = saved.value(2).toString();
            const QString body = saved.value(3).toString();
            const quint32 anchor = index->findAnchor(entry.toUtf8());
            const QString headword = anchor == cald::index::NoEntry ? tr("Unavailable entry %1").arg(entry)
                : cald::plainText(index->string(index->entries()[index->anchors()[anchor].entry].title)).simplified();
            const QString summary = (title.isEmpty() ? body : title).section(u'\n', 0, 0).left(160);
            notes.append(QVariantMap{{QStringLiteral("entryId"), entry}, {QStringLiteral("senseId"), saved.value(1)},
                                     {QStringLiteral("title"), title}, {QStringLiteral("body"), body},
                                     {QStringLiteral("modified"), saved.value(4)}, {QStringLiteral("label"), QString(headword + QStringLiteral(" — ") + summary)}});
        }
        return QVariantMap{{QStringLiteral("lists"), lists}, {QStringLiteral("selected"), selected},
                           {QStringLiteral("entries"), members(db, selected, index)}, {QStringLiteral("notes"), notes}};
    }, [self, epoch](QVariant value, QString error) {
        if (!self || self->m_epoch != epoch) {
            return;
        }
        self->m_busy = false;
        if (!error.isEmpty()) {
            self->reportError(error);
            return;
        }
        const auto state = value.toMap();
        self->m_lists.replace(state.value(QStringLiteral("lists")).toList());
        self->m_selected = state.value(QStringLiteral("selected")).toLongLong();
        self->m_entries.replace(state.value(QStringLiteral("entries")).toList());
        self->m_notes.replace(state.value(QStringLiteral("notes")).toList());
        self->m_row = self->m_entries.rowCount() > 0 ? 0 : -1;
        self->m_error.clear();
        Q_EMIT self->selectionChanged();
        Q_EMIT self->statusChanged();
        Q_EMIT self->notesChanged();
    });
}

QString PersonalLibrary::validName(const QString &given) const
{
    const QString name = given.trimmed();
    if (name.isEmpty() || name.size() > 100) {
        return tr("Enter a list name between 1 and 100 characters.");
    }
    for (const QVariant &value : m_lists.rows()) {
        const auto row = value.toMap();
        if (row.value(QStringLiteral("rowId")).toLongLong() != m_selected
            && nameKey(row.value(QStringLiteral("name")).toString()) == nameKey(name)) {
            return tr("A list with that name already exists. Choose another name.");
        }
    }
    return {};
}

void PersonalLibrary::write(Store::Work work, const std::function<void()> &optimistic, bool selectResult)
{
    if (!available() || m_busy) {
        return;
    }
    const QVariantList lists = m_lists.rows();
    const QVariantList entries = m_entries.rows();
    const QVariantList notes = m_notes.rows();
    const QString noteTitle = m_noteTitle;
    const QString noteBody = m_noteBody;
    const qint64 selected = m_selected;
    const int row = m_row;
    const quint64 epoch = m_epoch;
    m_busy = true;
    m_error.clear();
    optimistic();
    Q_EMIT selectionChanged();
    Q_EMIT statusChanged();
    QPointer<PersonalLibrary> self(this);
    m_data.transact(std::move(work), [self, epoch, lists, entries, notes, noteTitle, noteBody, selected, row, selectResult](QVariant value, QString error) {
        if (!self || self->m_epoch != epoch) {
            return;
        }
        if (!error.isEmpty()) {
            self->m_lists.replace(lists);
            self->m_entries.replace(entries);
            self->m_notes.replace(notes);
            self->m_noteTitle = noteTitle;
            self->m_noteBody = noteBody;
            Q_EMIT self->noteChanged();
            Q_EMIT self->notesChanged();
            self->m_selected = selected;
            self->m_row = row;
            self->m_busy = false;
            self->reportError(error);
            Q_EMIT self->selectionChanged();
            return;
        }
        self->refresh(selectResult ? value.toLongLong() : self->m_selected);
    });
}

void PersonalLibrary::createList(const QString &given)
{
    const QString error = validName(given);
    const QString name = given.trimmed();
    // Creation also checks the selected list, which rename may keep unchanged.
    bool duplicate = false;
    for (const QVariant &value : m_lists.rows()) {
        duplicate |= nameKey(value.toMap().value(QStringLiteral("name")).toString()) == nameKey(name);
    }
    if (!error.isEmpty() || duplicate) {
        reportError(error.isEmpty() ? tr("A list with that name already exists. Choose another name.") : error);
        return;
    }
    const qint64 corpus = m_corpus;
    write([corpus, name](QSqlDatabase &db) -> QVariant {
        return Store::execute(db, QStringLiteral("INSERT INTO list(corpus_id, name, name_key, created) VALUES(?, ?, ?, ?)"),
                              {corpus, name, nameKey(name), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}).lastInsertId();
    }, [this, name] {
        QVariantList rows = m_lists.rows();
        rows.append(QVariantMap{{QStringLiteral("rowId"), -2}, {QStringLiteral("name"), name}});
        m_lists.replace(rows);
        m_selected = -2;
        m_entries.replace({});
        m_row = -1;
    }, true);
}

void PersonalLibrary::renameList(const QString &given)
{
    if (m_selected <= 0) {
        return;
    }
    if (const QString error = validName(given); !error.isEmpty()) {
        reportError(error);
        return;
    }
    const QString name = given.trimmed();
    const qint64 selected = m_selected;
    const qint64 corpus = m_corpus;
    write([selected, corpus, name](QSqlDatabase &db) -> QVariant {
        Store::execute(db, QStringLiteral("UPDATE list SET name = ?, name_key = ? WHERE id = ? AND corpus_id = ?"),
                       {name, nameKey(name), selected, corpus});
        return {};
    }, [this, selected, name] {
        QVariantList rows = m_lists.rows();
        for (QVariant &value : rows) {
            auto row = value.toMap();
            if (row.value(QStringLiteral("rowId")).toLongLong() == selected) {
                row.insert(QStringLiteral("name"), name);
                value = row;
            }
        }
        m_lists.replace(rows);
    });
}

void PersonalLibrary::deleteList()
{
    if (m_selected <= 0) {
        return;
    }
    const qint64 selected = m_selected;
    const qint64 corpus = m_corpus;
    write([selected, corpus](QSqlDatabase &db) -> QVariant {
        Store::execute(db, QStringLiteral("DELETE FROM list WHERE id = ? AND corpus_id = ?"), {selected, corpus});
        return {};
    }, [this, selected] {
        QVariantList rows = m_lists.rows();
        rows.removeIf([selected](const QVariant &value) { return value.toMap().value(QStringLiteral("rowId")).toLongLong() == selected; });
        m_lists.replace(rows);
        m_entries.replace({});
        m_selected = -1;
        m_row = -1;
    });
}

void PersonalLibrary::selectList(qint64 id)
{
    if (!available() || m_busy || id == m_selected) {
        return;
    }
    refresh(id);
}

void PersonalLibrary::addEntry(const QString &entryId, const QString &senseId)
{
    if (m_selected <= 0 || !available() || m_busy) {
        return;
    }
    const auto index = Dictionary::instance()->index();
    const quint32 entry = index->findAnchor(entryId.toUtf8());
    const quint32 sense = senseId.isEmpty() ? entry : index->findAnchor(senseId.toUtf8());
    if (entry == cald::index::NoEntry || sense == cald::index::NoEntry || index->anchors()[entry].entry != index->anchors()[sense].entry) {
        reportError(tr("That entry or meaning is unavailable in this dictionary."));
        return;
    }
    for (const QVariant &value : m_entries.rows()) {
        const auto row = value.toMap();
        if (row.value(QStringLiteral("entryId")).toString() == entryId && row.value(QStringLiteral("senseId")).toString() == senseId) {
            return; // repeated additions do not duplicate a saved meaning
        }
    }
    const qint64 selected = m_selected;
    const QString label = cald::plainText(index->string(index->entries()[index->anchors()[entry].entry].title)).simplified();
    write([selected, entryId, senseId](QSqlDatabase &db) -> QVariant {
        Store::execute(db, QStringLiteral("INSERT INTO list_item(list_id, entry_id, sense_id, position) "
                                         "VALUES(?, ?, ?, (SELECT coalesce(max(position), -1) + 1 FROM list_item WHERE list_id = ?))"),
                       {selected, entryId, senseId.isNull() ? QStringLiteral("") : senseId, selected});
        return {};
    }, [this, entryId, senseId, label] {
        QVariantList rows = m_entries.rows();
        rows.append(QVariantMap{{QStringLiteral("entryId"), entryId}, {QStringLiteral("senseId"), senseId}, {QStringLiteral("label"), label}});
        m_entries.replace(rows);
        m_row = int(rows.size()) - 1;
    });
}

void PersonalLibrary::removeEntry()
{
    const auto row = m_entries.row(m_row);
    if (row.isEmpty() || m_selected <= 0) {
        return;
    }
    const qint64 selected = m_selected;
    const int position = m_row;
    write([selected, row](QSqlDatabase &db) -> QVariant {
        Store::execute(db, QStringLiteral("DELETE FROM list_item WHERE list_id = ? AND entry_id = ? AND sense_id = ?"),
                       {selected, row.value(QStringLiteral("entryId")), row.value(QStringLiteral("senseId"))});
        return {};
    }, [this, position] {
        QVariantList rows = m_entries.rows();
        rows.removeAt(position);
        m_entries.replace(rows);
        m_row = qMin(position, int(rows.size()) - 1);
    });
}

void PersonalLibrary::openEntry()
{
    const auto row = m_entries.row(m_row);
    if (row.isEmpty() || m_busy) {
        return;
    }
    const QString entryId = row.value(QStringLiteral("entryId")).toString();
    const auto index = Dictionary::instance()->index();
    const quint32 anchor = index->findAnchor(entryId.toUtf8());
    if (anchor == cald::index::NoEntry) {
        reportError(tr("That entry is unavailable in this dictionary."));
        return;
    }
    const QString query = cald::plainText(index->string(index->entries()[index->anchors()[anchor].entry].title)).simplified();
    Q_EMIT entryRequested(entryId, row.value(QStringLiteral("senseId")).toString(), query);
}

QString PersonalLibrary::listText(bool selection) const
{
    QStringList lines{selectedName()};
    if (selection) {
        const QString label = m_entries.row(m_row).value(QStringLiteral("label")).toString();
        if (label.isEmpty()) {
            return {};
        }
        lines.append(label);
    } else {
        for (const QVariant &value : m_entries.rows()) {
            lines.append(value.toMap().value(QStringLiteral("label")).toString());
        }
    }
    lines.append(QStringLiteral("\nCambridge Advanced Learner’s Dictionary · Third edition · © Cambridge University Press 2008"));
    return lines.join(u'\n');
}

QStringList PersonalLibrary::notedEntries() const
{
    return m_notedEntries;
}

bool PersonalLibrary::noteExists() const
{
    for (const QVariant &value : m_notes.rows()) {
        const auto row = value.toMap();
        if (row.value(QStringLiteral("entryId")).toString() == m_noteEntry
            && row.value(QStringLiteral("senseId")).toString() == m_noteSense) {
            return true;
        }
    }
    return false;
}

void PersonalLibrary::setNoteTitle(const QString &title)
{
    if (!m_busy && m_noteTitle != title) {
        m_noteTitle = title;
        Q_EMIT noteChanged();
    }
}

void PersonalLibrary::setNoteBody(const QString &body)
{
    if (!m_busy && m_noteBody != body) {
        m_noteBody = body;
        Q_EMIT noteChanged();
    }
}

void PersonalLibrary::beginNote(const QString &entryId, const QString &senseId)
{
    if (!available() || m_busy) {
        return;
    }
    const auto index = Dictionary::instance()->index();
    const quint32 entry = index->findAnchor(entryId.toUtf8());
    const quint32 sense = senseId.isEmpty() ? entry : index->findAnchor(senseId.toUtf8());
    if (entry == cald::index::NoEntry || sense == cald::index::NoEntry || index->anchors()[entry].entry != index->anchors()[sense].entry) {
        reportError(tr("That entry or meaning is unavailable in this dictionary."));
        return;
    }
    m_noteEntry = entryId;
    m_noteSense = senseId == entryId || senseId.isNull() ? QStringLiteral("") : senseId;
    m_noteLabel = cald::plainText(index->string(index->entries()[index->anchors()[entry].entry].title)).simplified();
    m_noteTitle.clear();
    m_noteBody.clear();
    for (const QVariant &value : m_notes.rows()) {
        const auto row = value.toMap();
        if (row.value(QStringLiteral("entryId")).toString() == m_noteEntry && row.value(QStringLiteral("senseId")).toString() == m_noteSense) {
            m_noteTitle = row.value(QStringLiteral("title")).toString();
            m_noteBody = row.value(QStringLiteral("body")).toString();
            break;
        }
    }
    m_error.clear();
    Q_EMIT noteChanged();
    Q_EMIT notesChanged();
    Q_EMIT statusChanged();
}

void PersonalLibrary::selectNote(int row)
{
    const auto note = m_notes.row(row);
    if (!note.isEmpty()) {
        beginNote(note.value(QStringLiteral("entryId")).toString(), note.value(QStringLiteral("senseId")).toString());
    }
}

void PersonalLibrary::saveNote()
{
    if (m_noteEntry.isEmpty()) {
        return;
    }
    if (m_noteTitle.trimmed().isEmpty() && m_noteBody.trimmed().isEmpty()) {
        deleteNote();
        return;
    }
    const qint64 corpus = m_corpus;
    const QString entry = m_noteEntry;
    const QString sense = m_noteSense;
    const QString title = m_noteTitle.isNull() ? QStringLiteral("") : m_noteTitle;
    const QString body = m_noteBody.isNull() ? QStringLiteral("") : m_noteBody;
    const QString modified = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    write([corpus, entry, sense, title, body, modified](QSqlDatabase &db) -> QVariant {
        Store::execute(db, QStringLiteral("INSERT INTO note(corpus_id, entry_id, sense_id, title, body, modified) VALUES(?, ?, ?, ?, ?, ?) "
                                         "ON CONFLICT(corpus_id, entry_id, sense_id) DO UPDATE SET title = excluded.title, body = excluded.body, modified = excluded.modified"),
                       {corpus, entry, sense, title, body, modified});
        return {};
    }, [this, entry, sense, title, body, modified] {
        QVariantList rows = m_notes.rows();
        rows.removeIf([entry, sense](const QVariant &value) {
            const auto row = value.toMap();
            return row.value(QStringLiteral("entryId")).toString() == entry && row.value(QStringLiteral("senseId")).toString() == sense;
        });
        rows.append(QVariantMap{{QStringLiteral("entryId"), entry}, {QStringLiteral("senseId"), sense}, {QStringLiteral("title"), title},
                                {QStringLiteral("body"), body}, {QStringLiteral("modified"), modified}, {QStringLiteral("label"), QString(m_noteLabel + QStringLiteral(" — ") + title)}});
        m_notes.replace(rows);
    });
}

void PersonalLibrary::deleteNote()
{
    if (!noteExists()) {
        return;
    }
    const qint64 corpus = m_corpus;
    const QString entry = m_noteEntry;
    const QString sense = m_noteSense;
    write([corpus, entry, sense](QSqlDatabase &db) -> QVariant {
        Store::execute(db, QStringLiteral("DELETE FROM note WHERE corpus_id = ? AND entry_id = ? AND sense_id = ?"), {corpus, entry, sense});
        return {};
    }, [this, entry, sense] {
        QVariantList rows = m_notes.rows();
        rows.removeIf([entry, sense](const QVariant &value) {
            const auto row = value.toMap();
            return row.value(QStringLiteral("entryId")).toString() == entry && row.value(QStringLiteral("senseId")).toString() == sense;
        });
        m_notes.replace(rows);
        m_noteTitle.clear();
        m_noteBody.clear();
        Q_EMIT noteChanged();
    });
}

void PersonalLibrary::deleteAllNotes()
{
    const qint64 corpus = m_corpus;
    write([corpus](QSqlDatabase &db) -> QVariant {
        Store::execute(db, QStringLiteral("DELETE FROM note WHERE corpus_id = ?"), {corpus});
        return {};
    }, [this] {
        m_notes.replace({});
        m_noteTitle.clear();
        m_noteBody.clear();
        Q_EMIT noteChanged();
    });
}

void PersonalLibrary::openNoteEntry()
{
    if (!m_noteEntry.isEmpty() && !m_busy) {
        Q_EMIT entryRequested(m_noteEntry, m_noteSense, m_noteLabel);
    }
}
