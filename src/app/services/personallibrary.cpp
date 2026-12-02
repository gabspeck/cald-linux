#include "personallibrary.h"

#include <QDateTime>
#include <QPointer>
#include <QSet>

#include "dictionary.h"
#include "normalize.h"
#include "dictionarybackend.h"
#include "oed2index.h"
#include "searchindex.h"

namespace {
PersonalLibrary *s_library = nullptr;
using Store = cald::PersonalData;

QString nameKey(const QString &name)
{
    return name.normalized(QString::NormalizationForm_KC).toCaseFolded();
}

// The open dictionaries, by Dictionary::Kind, for labelling saved items.
struct Backends {
    std::shared_ptr<const cald::DictionaryBackend> byKind[2];

    static Backends current()
    {
        Backends backends;
        if (Dictionary *dictionary = Dictionary::instance()) {
            backends.byKind[0] = dictionary->backend(Dictionary::Kind::Cald3);
            backends.byKind[1] = dictionary->backend(Dictionary::Kind::Oed2);
        }
        return backends;
    }
    // The open backend whose index has this content hash.
    std::shared_ptr<const cald::DictionaryBackend> find(const QString &identity) const
    {
        for (const auto &backend : byKind) {
            if (backend && QString::fromLatin1(backend->identity()) == identity) {
                return backend;
            }
        }
        return nullptr;
    }
};

int kindNumber(const QString &kind)
{
    return kind == u"oed2" ? int(Dictionary::Kind::Oed2) : int(Dictionary::Kind::Cald3);
}

// Fills "label", "dictionary" (a Dictionary::Kind, or -1 when that
// dictionary is not open) and "dictionaryLabel" of rows that carry
// "identity", "kind", "corpusLabel", "entryId" and "senseId". CALD3 senses
// take their result display, as the list showed before; OED2 items their
// headwords, part of speech and sense number.
void labelItems(QVariantList &rows, const Backends &backends)
{
    QHash<QString, QSet<QString>> wanted; // CALD3 identity -> sense or entry ids
    for (const QVariant &value : std::as_const(rows)) {
        const auto row = value.toMap();
        const auto backend = backends.find(row.value(QStringLiteral("identity")).toString());
        if (backend && backend->kind() == cald::DictionaryKind::Cald3) {
            const QString sense = row.value(QStringLiteral("senseId")).toString();
            wanted[row.value(QStringLiteral("identity")).toString()].insert(sense.isEmpty() ? row.value(QStringLiteral("entryId")).toString() : sense);
        }
    }
    QHash<QString, QString> displays;
    for (auto it = wanted.begin(); it != wanted.end(); ++it) {
        const auto index = backends.find(it.key())->index();
        for (const auto &record : index->records(cald::index::Dictionary)) {
            if (it->isEmpty()) {
                break;
            }
            const QString id = index->string(record.sourceId);
            if (it->remove(id)) {
                displays.insert(it.key() + u'/' + id, cald::plainText(index->string(record.display)).simplified());
            }
        }
    }
    for (QVariant &value : rows) {
        QVariantMap row = value.toMap();
        const QString identity = row.value(QStringLiteral("identity")).toString();
        const QString entry = row.value(QStringLiteral("entryId")).toString();
        const QString sense = row.value(QStringLiteral("senseId")).toString();
        const auto backend = backends.find(identity);
        QString label;
        if (backend && backend->hasEntry(entry)) {
            label = displays.value(identity + u'/' + (sense.isEmpty() ? entry : sense));
            if (label.isEmpty()) {
                label = cald::plainText(backend->entryLabel(entry, sense)).simplified();
            }
        } else {
            label = PersonalLibrary::tr("Unavailable entry %1").arg(entry);
        }
        row.insert(QStringLiteral("label"), label);
        row.insert(QStringLiteral("dictionary"), backend ? int(Dictionary::kindOf(backend->kind())) : -1);
        row.insert(QStringLiteral("dictionaryLabel"), row.value(QStringLiteral("corpusLabel")));
        value = row;
    }
}

QVariantList members(QSqlDatabase &db, qint64 list, const Backends &backends)
{
    QVariantList rows;
    auto query = Store::execute(db, QStringLiteral("SELECT i.corpus_id, c.identity, c.kind, c.label, i.entry_id, i.sense_id "
                                                   "FROM list_item i JOIN corpus c ON c.id = i.corpus_id WHERE i.list_id = ? ORDER BY i.position"),
                                {list});
    while (query.next()) {
        rows.append(QVariantMap{{QStringLiteral("corpusId"), query.value(0)}, {QStringLiteral("identity"), query.value(1)},
                                {QStringLiteral("kind"), query.value(2)}, {QStringLiteral("corpusLabel"), query.value(3)},
                                {QStringLiteral("entryId"), query.value(4)}, {QStringLiteral("senseId"), query.value(5)}});
    }
    labelItems(rows, backends);
    return rows;
}
}

PersonalLibrary::PersonalLibrary(QObject *parent)
    : QObject(parent)
{
    Q_ASSERT(!s_library);
    s_library = this;
    connect(&m_notes, &PersonalRowsModel::countChanged, this, &PersonalLibrary::updateNotedEntries);
    connect(&m_data, &Store::stateChanged, this, &PersonalLibrary::bindCorpus);
    if (Dictionary *dictionary = Dictionary::instance()) {
        connect(dictionary, &Dictionary::readyChanged, this, &PersonalLibrary::bindCorpus);
        connect(dictionary, &Dictionary::sourcesChanged, this, &PersonalLibrary::bindCorpus);
        connect(dictionary, &Dictionary::activeChanged, this, &PersonalLibrary::bindCorpus);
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

void PersonalLibrary::updateNotedEntries()
{
    // The entries of the active dictionary that have a note.
    QSet<QString> entries;
    for (const QVariant &value : m_notes.rows()) {
        const auto row = value.toMap();
        if (row.value(QStringLiteral("corpusId")).toLongLong() == m_corpus) {
            entries.insert(row.value(QStringLiteral("entryId")).toString());
        }
    }
    m_notedEntries = entries.values();
    m_notedEntries.sort();
    Q_EMIT notesChanged();
}

void PersonalLibrary::bindCorpus()
{
    Dictionary *dictionary = Dictionary::instance();
    const QByteArray identity = dictionary && dictionary->isReady() ? dictionary->index()->contentHash() : QByteArray();
    const Backends backends = Backends::current();
    QByteArray open; // the identities of every open dictionary
    for (const auto &backend : backends.byKind) {
        open += (backend ? backend->identity() : QByteArray()) + ';';
    }
    // Lists are shared: a switch only changes which dictionary new items go to.
    if (!identity.isEmpty() && open == m_open && m_corpusIds.contains(identity)) {
        if (identity != m_identity) {
            m_identity = identity;
            m_corpus = m_corpusIds.value(identity);
            updateNotedEntries();
        }
        Q_EMIT statusChanged();
        return;
    }
    ++m_epoch;
    m_identity.clear();
    m_open.clear();
    m_corpusIds.clear();
    m_corpus = 0;
    m_selected = -1;
    m_row = -1;
    m_busy = false;
    m_lists.replace({});
    m_entries.replace({});
    m_notes.replace({});
    m_noteEntry.clear();
    m_noteSense.clear();
    m_noteCorpus = 0;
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
    m_open = open;
    m_busy = true;
    Q_EMIT statusChanged();
    const quint64 epoch = m_epoch;
    QList<std::tuple<QString, QString, QString>> corpora; // identity, kind, label
    for (const auto &backend : backends.byKind) {
        if (backend) {
            corpora.append({QString::fromLatin1(backend->identity()), backend->kind() == cald::DictionaryKind::Oed2 ? QStringLiteral("oed2") : QStringLiteral("cald3"),
                            backend->name()});
        }
    }
    QPointer<PersonalLibrary> self(this);
    m_data.transact([corpora](QSqlDatabase &db) -> QVariant {
        QVariantMap ids;
        for (const auto &[hash, kind, label] : corpora) {
            Store::execute(db, QStringLiteral("INSERT INTO corpus(identity, kind, label) VALUES(?, ?, ?) "
                                             "ON CONFLICT(identity) DO UPDATE SET kind = excluded.kind, label = excluded.label"),
                           {hash, kind, label});
            auto query = Store::execute(db, QStringLiteral("SELECT id FROM corpus WHERE identity = ?"), {hash});
            if (!query.next()) {
                throw cald::PersonalDataError(QStringLiteral("The personal corpus could not be selected."));
            }
            ids.insert(hash, query.value(0));
        }
        // Every known source, open or not: history pages keep the row of the
        // source they were opened from after it is replaced or removed.
        auto known = Store::execute(db, QStringLiteral("SELECT identity, id FROM corpus"));
        while (known.next()) {
            if (!ids.contains(known.value(0).toString())) {
                ids.insert(known.value(0).toString(), known.value(1));
            }
        }
        return ids;
    }, [self, epoch](QVariant value, QString error) {
        if (!self || self->m_epoch != epoch) {
            return;
        }
        if (!error.isEmpty()) {
            self->m_identity.clear();
            self->m_open.clear();
            self->m_busy = false;
            self->reportError(error);
            return;
        }
        const QVariantMap ids = value.toMap();
        for (auto it = ids.cbegin(); it != ids.cend(); ++it) {
            self->m_corpusIds.insert(it.key().toLatin1(), it.value().toLongLong());
        }
        self->m_corpus = self->m_corpusIds.value(self->m_identity);
        self->refresh(-1);
    });
}

qint64 PersonalLibrary::corpusId(Dictionary::Kind kind) const
{
    Dictionary *dictionary = Dictionary::instance();
    const auto backend = dictionary ? dictionary->backend(kind) : nullptr;
    return backend ? m_corpusIds.value(backend->identity()) : 0;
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
    const Backends backends = Backends::current();
    const quint64 epoch = m_epoch;
    m_busy = true;
    Q_EMIT statusChanged();
    QPointer<PersonalLibrary> self(this);
    m_data.transact([preferred, backends](QSqlDatabase &db) {
        QVariantList lists;
        qint64 selected = -1;
        auto query = Store::execute(db, QStringLiteral("SELECT id, name FROM list ORDER BY name_key, id"));
        while (query.next()) {
            const qint64 id = query.value(0).toLongLong();
            lists.append(QVariantMap{{QStringLiteral("rowId"), id}, {QStringLiteral("name"), query.value(1)}});
            if (selected < 0 || id == preferred) {
                selected = id;
            }
        }
        // Notes of every dictionary, each with its dictionary's name.
        QVariantList notes;
        auto saved = Store::execute(db, QStringLiteral("SELECT n.corpus_id, c.identity, c.kind, c.label, n.entry_id, n.sense_id, n.title, n.body, n.modified "
                                                       "FROM note n JOIN corpus c ON c.id = n.corpus_id ORDER BY n.modified DESC, n.entry_id, n.sense_id"));
        while (saved.next()) {
            notes.append(QVariantMap{{QStringLiteral("corpusId"), saved.value(0)}, {QStringLiteral("identity"), saved.value(1)},
                                     {QStringLiteral("kind"), saved.value(2)}, {QStringLiteral("corpusLabel"), saved.value(3)},
                                     {QStringLiteral("entryId"), saved.value(4)}, {QStringLiteral("senseId"), QString()},
                                     {QStringLiteral("noteSense"), saved.value(5)}, {QStringLiteral("title"), saved.value(6)},
                                     {QStringLiteral("body"), saved.value(7)}, {QStringLiteral("modified"), saved.value(8)}});
        }
        labelItems(notes, backends); // by entry: a note's line names its headword
        for (QVariant &value : notes) {
            QVariantMap row = value.toMap();
            const QString title = row.value(QStringLiteral("title")).toString();
            const QString summary = (title.isEmpty() ? row.value(QStringLiteral("body")).toString() : title).section(u'\n', 0, 0).left(160);
            row.insert(QStringLiteral("headword"), row.value(QStringLiteral("label")));
            row.insert(QStringLiteral("label"), QString(row.value(QStringLiteral("label")).toString() + QStringLiteral(" — ") + summary));
            row.insert(QStringLiteral("senseId"), row.take(QStringLiteral("noteSense")));
            value = row;
        }
        return QVariantMap{{QStringLiteral("lists"), lists}, {QStringLiteral("selected"), selected},
                           {QStringLiteral("entries"), members(db, selected, backends)}, {QStringLiteral("notes"), notes}};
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
        self->updateNotedEntries();
        Q_EMIT self->selectionChanged();
        Q_EMIT self->statusChanged();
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
    write([name](QSqlDatabase &db) -> QVariant {
        return Store::execute(db, QStringLiteral("INSERT INTO list(name, name_key, created) VALUES(?, ?, ?)"),
                              {name, nameKey(name), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}).lastInsertId();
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
    write([selected, name](QSqlDatabase &db) -> QVariant {
        Store::execute(db, QStringLiteral("UPDATE list SET name = ?, name_key = ? WHERE id = ?"), {name, nameKey(name), selected});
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
    write([selected](QSqlDatabase &db) -> QVariant {
        Store::execute(db, QStringLiteral("DELETE FROM list WHERE id = ?"), {selected});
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
    const qint64 corpus = m_corpus;
    for (const QVariant &value : m_entries.rows()) {
        const auto row = value.toMap();
        if (row.value(QStringLiteral("corpusId")).toLongLong() == corpus && row.value(QStringLiteral("entryId")).toString() == entryId
            && row.value(QStringLiteral("senseId")).toString() == senseId) {
            return; // repeated additions do not duplicate a saved meaning
        }
    }
    const qint64 selected = m_selected;
    const auto backend = Dictionary::instance()->backend();
    const QString label = cald::plainText(backend->entryLabel(entryId, senseId)).simplified();
    const int kind = int(Dictionary::kindOf(backend->kind()));
    const QString dictionaryLabel = backend->name();
    write([selected, corpus, entryId, senseId](QSqlDatabase &db) -> QVariant {
        Store::execute(db, QStringLiteral("INSERT INTO list_item(list_id, corpus_id, entry_id, sense_id, position) "
                                         "VALUES(?, ?, ?, ?, (SELECT coalesce(max(position), -1) + 1 FROM list_item WHERE list_id = ?))"),
                       {selected, corpus, entryId, senseId.isNull() ? QStringLiteral("") : senseId, selected});
        return {};
    }, [this, corpus, entryId, senseId, label, kind, dictionaryLabel] {
        QVariantList rows = m_entries.rows();
        rows.append(QVariantMap{{QStringLiteral("corpusId"), corpus}, {QStringLiteral("entryId"), entryId}, {QStringLiteral("senseId"), senseId},
                                {QStringLiteral("label"), label}, {QStringLiteral("dictionary"), kind}, {QStringLiteral("dictionaryLabel"), dictionaryLabel}});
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
        Store::execute(db, QStringLiteral("DELETE FROM list_item WHERE list_id = ? AND corpus_id = ? AND entry_id = ? AND sense_id = ?"),
                       {selected, row.value(QStringLiteral("corpusId")), row.value(QStringLiteral("entryId")), row.value(QStringLiteral("senseId"))});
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
    requestEntry(row);
}

void PersonalLibrary::requestEntry(const QVariantMap &row)
{
    // An item of a dictionary that is not open stays in the list; the
    // message names its dictionary and where to set it up.
    const int kind = row.value(QStringLiteral("dictionary"), -1).toInt();
    Dictionary *dictionary = Dictionary::instance();
    const auto backend = kind >= 0 && dictionary ? dictionary->backend(Dictionary::Kind(kind)) : nullptr;
    const QString entryId = row.value(QStringLiteral("entryId")).toString();
    if (!backend) {
        // Its dictionary is not open: the entry page says so in place and
        // offers the dictionary settings; the item stays.
        const int saved = kind >= 0 ? kind : (row.value(QStringLiteral("kind")).toString() == u"oed2" ? 1 : 0);
        m_error.clear();
        Q_EMIT statusChanged();
        Q_EMIT entryRequested(entryId, row.value(QStringLiteral("senseId")).toString(), QString(), saved);
        return;
    }
    if (!backend->hasEntry(entryId)) {
        reportError(tr("That entry is unavailable in this dictionary."));
        return;
    }
    const QString query = backend->kind() == cald::DictionaryKind::Oed2
        ? backend->index()->string(backend->index()->oedEntries()[cald::oed2EntryOfId(entryId)].label)
        : cald::plainText(backend->entryLabel(entryId)).simplified();
    m_error.clear();
    Q_EMIT statusChanged();
    Q_EMIT entryRequested(entryId, row.value(QStringLiteral("senseId")).toString(), query, kind);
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
        if (row.value(QStringLiteral("corpusId")).toLongLong() == m_noteCorpus && row.value(QStringLiteral("entryId")).toString() == m_noteEntry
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
    startNote(m_corpus, entryId, senseId, cald::plainText(Dictionary::instance()->backend()->entryLabel(entryId)).simplified());
}

void PersonalLibrary::startNote(qint64 corpus, const QString &entryId, const QString &senseId, const QString &label)
{
    m_noteCorpus = corpus;
    m_noteEntry = entryId;
    m_noteSense = senseId == entryId || senseId.isNull() ? QStringLiteral("") : senseId;
    m_noteLabel = label;
    m_noteTitle.clear();
    m_noteBody.clear();
    for (const QVariant &value : m_notes.rows()) {
        const auto row = value.toMap();
        if (row.value(QStringLiteral("corpusId")).toLongLong() == m_noteCorpus && row.value(QStringLiteral("entryId")).toString() == m_noteEntry
            && row.value(QStringLiteral("senseId")).toString() == m_noteSense) {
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
    // A note of any dictionary, including one that is not open.
    const auto note = m_notes.row(row);
    if (!note.isEmpty() && available() && !m_busy) {
        startNote(note.value(QStringLiteral("corpusId")).toLongLong(), note.value(QStringLiteral("entryId")).toString(),
                  note.value(QStringLiteral("senseId")).toString(), note.value(QStringLiteral("headword")).toString());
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
    const qint64 corpus = m_noteCorpus;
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
    }, [this, corpus, entry, sense, title, body, modified] {
        QVariantList rows = m_notes.rows();
        rows.removeIf([corpus, entry, sense](const QVariant &value) {
            const auto row = value.toMap();
            return row.value(QStringLiteral("corpusId")).toLongLong() == corpus && row.value(QStringLiteral("entryId")).toString() == entry
                && row.value(QStringLiteral("senseId")).toString() == sense;
        });
        rows.append(QVariantMap{{QStringLiteral("corpusId"), corpus}, {QStringLiteral("entryId"), entry}, {QStringLiteral("senseId"), sense},
                                {QStringLiteral("title"), title}, {QStringLiteral("body"), body}, {QStringLiteral("modified"), modified},
                                {QStringLiteral("headword"), m_noteLabel}, {QStringLiteral("label"), QString(m_noteLabel + QStringLiteral(" — ") + title)}});
        m_notes.replace(rows);
    });
}

void PersonalLibrary::deleteNote()
{
    if (!noteExists()) {
        return;
    }
    const qint64 corpus = m_noteCorpus;
    const QString entry = m_noteEntry;
    const QString sense = m_noteSense;
    write([corpus, entry, sense](QSqlDatabase &db) -> QVariant {
        Store::execute(db, QStringLiteral("DELETE FROM note WHERE corpus_id = ? AND entry_id = ? AND sense_id = ?"), {corpus, entry, sense});
        return {};
    }, [this, corpus, entry, sense] {
        QVariantList rows = m_notes.rows();
        rows.removeIf([corpus, entry, sense](const QVariant &value) {
            const auto row = value.toMap();
            return row.value(QStringLiteral("corpusId")).toLongLong() == corpus && row.value(QStringLiteral("entryId")).toString() == entry
                && row.value(QStringLiteral("senseId")).toString() == sense;
        });
        m_notes.replace(rows);
        m_noteTitle.clear();
        m_noteBody.clear();
        Q_EMIT noteChanged();
    });
}

void PersonalLibrary::deleteAllNotes()
{
    // The notes view lists the notes of every dictionary; all of them go.
    write([](QSqlDatabase &db) -> QVariant {
        Store::execute(db, QStringLiteral("DELETE FROM note"));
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
    if (m_noteEntry.isEmpty() || m_busy) {
        return;
    }
    for (const QVariant &value : m_notes.rows()) {
        const auto row = value.toMap();
        if (row.value(QStringLiteral("corpusId")).toLongLong() == m_noteCorpus && row.value(QStringLiteral("entryId")).toString() == m_noteEntry) {
            QVariantMap request = row;
            request.insert(QStringLiteral("senseId"), m_noteSense);
            requestEntry(request);
            return;
        }
    }
    // A note not saved yet belongs to the active dictionary.
    Dictionary *dictionary = Dictionary::instance();
    requestEntry({{QStringLiteral("entryId"), m_noteEntry}, {QStringLiteral("senseId"), m_noteSense},
                  {QStringLiteral("dictionary"), dictionary ? int(dictionary->activeKind()) : -1}});
}
