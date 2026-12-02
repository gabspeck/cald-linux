#include "personaldata.h"

#include <QDir>
#include <QFileInfo>
#include <QPointer>
#include <QSqlError>
#include <QStandardPaths>
#include <QUuid>

namespace cald {

namespace {
int version(QSqlDatabase &db)
{
    auto query = PersonalData::execute(db, QStringLiteral("PRAGMA user_version"));
    if (!query.next()) {
        throw PersonalDataError(QStringLiteral("The database version could not be read."));
    }
    return query.value(0).toInt();
}

// Schema 2: lists, notes and history hold items of any dictionary; each
// item names its dictionary (corpus) row. See docs/personal-data.md.
const QStringList &schemaStatements()
{
    static const QStringList statements{
        QStringLiteral("CREATE TABLE corpus (id INTEGER PRIMARY KEY, identity TEXT NOT NULL UNIQUE, "
                       "kind TEXT NOT NULL DEFAULT 'cald3' CHECK(kind IN ('cald3', 'oed2')), label TEXT NOT NULL DEFAULT 'CALD3')"),
        QStringLiteral("CREATE TABLE list (id INTEGER PRIMARY KEY, "
                       "name TEXT NOT NULL CHECK(length(trim(name)) BETWEEN 1 AND 100), name_key TEXT NOT NULL UNIQUE, created TEXT NOT NULL)"),
        QStringLiteral("CREATE TABLE list_item (list_id INTEGER NOT NULL REFERENCES list(id) ON DELETE CASCADE, "
                       "corpus_id INTEGER NOT NULL REFERENCES corpus(id) ON DELETE CASCADE, "
                       "entry_id TEXT NOT NULL, sense_id TEXT NOT NULL DEFAULT '', position INTEGER NOT NULL CHECK(position >= 0), "
                       "PRIMARY KEY(list_id, corpus_id, entry_id, sense_id), UNIQUE(list_id, position))"),
        QStringLiteral("CREATE TABLE note (corpus_id INTEGER NOT NULL REFERENCES corpus(id) ON DELETE CASCADE, "
                       "entry_id TEXT NOT NULL, sense_id TEXT NOT NULL DEFAULT '', title TEXT NOT NULL DEFAULT '', "
                       "body TEXT NOT NULL, modified TEXT NOT NULL, PRIMARY KEY(corpus_id, entry_id, sense_id))"),
        QStringLiteral("CREATE TABLE history (position INTEGER PRIMARY KEY CHECK(position >= 0), "
                       "corpus_id INTEGER NOT NULL REFERENCES corpus(id) ON DELETE CASCADE, entry_id TEXT NOT NULL, "
                       "sense_id TEXT NOT NULL DEFAULT '', query TEXT NOT NULL, scroll REAL NOT NULL DEFAULT 0 CHECK(scroll >= 0))")};
    return statements;
}

void createSchema(QSqlDatabase &db)
{
    for (const QString &statement : schemaStatements()) {
        PersonalData::execute(db, statement);
    }
}

// Schema 2 is the only format. It is created in an empty database; a
// database of any other version, or an unversioned one with tables, is
// refused and left as it is. Nothing converts data written in another format.
void createInEmpty(QSqlDatabase &db, int previous)
{
    if (previous != 0 || !db.tables().isEmpty()) {
        throw PersonalDataError(PersonalData::tr("The personal database format is not recognized. Keep the file and open a compatible version of CALD3."));
    }
    if (!db.transaction()) {
        throw PersonalDataError(db.lastError().text());
    }
    try {
        createSchema(db);
        PersonalData::execute(db, QStringLiteral("PRAGMA user_version = %1").arg(PersonalData::SchemaVersion));
        if (!db.commit()) {
            throw PersonalDataError(db.lastError().text());
        }
    } catch (...) {
        db.rollback();
        throw;
    }
}
}

struct PersonalData::Worker : public QObject {
    QSqlDatabase database;
    QString connection = QUuid::createUuid().toString(QUuid::WithoutBraces);
    bool ready = false;
    QString error;

    void close()
    {
        database.close();
        database = QSqlDatabase();
        QSqlDatabase::removeDatabase(connection);
    }
};

QSqlQuery PersonalData::execute(QSqlDatabase &database, const QString &sql, const QVariantList &values)
{
    QSqlQuery query(database);
    if (!query.prepare(sql)) {
        throw PersonalDataError(query.lastError().text());
    }
    for (const QVariant &value : values) {
        query.addBindValue(value);
    }
    if (!query.exec()) {
        throw PersonalDataError(query.lastError().text());
    }
    return query;
}

QString PersonalData::defaultPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/personal.sqlite");
}

PersonalData::PersonalData(const QString &path, QObject *parent)
    : QObject(parent)
    , m_worker(new Worker)
    , m_path(path.isEmpty() ? defaultPath() : QFileInfo(path).absoluteFilePath())
{
    m_thread.setObjectName(QStringLiteral("cald-personal"));
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    m_thread.start();
    QPointer<PersonalData> self(this);
    QMetaObject::invokeMethod(m_worker, [worker = m_worker, path = m_path, self] {
        State state = State::Unavailable;
        try {
            if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
                throw PersonalDataError(tr("The personal-data folder could not be created. Check its permissions."));
            }
            worker->database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), worker->connection);
            worker->database.setDatabaseName(path);
            worker->database.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=5000"));
            if (!worker->database.open()) {
                throw PersonalDataError(worker->database.lastError().text());
            }
            const int previous = version(worker->database);
            if (previous > SchemaVersion) {
                state = State::NewerSchema;
                throw PersonalDataError(tr("This personal database needs a newer version of CALD3. Open it with that version; dictionary lookup is still available."));
            }
            if (previous != SchemaVersion) {
                createInEmpty(worker->database, previous);
            }
            // Only change journal settings after ruling out a newer format.
            auto journal = execute(worker->database, QStringLiteral("PRAGMA journal_mode = WAL"));
            if (!journal.next() || journal.value(0).toString() != u"wal") {
                throw PersonalDataError(tr("The personal database cannot use write-ahead logging. Choose a local writable data folder."));
            }
            journal.finish();
            execute(worker->database, QStringLiteral("PRAGMA foreign_keys = ON"));
            execute(worker->database, QStringLiteral("PRAGMA synchronous = NORMAL"));
            // Prepare against every table, detecting a damaged schema before
            // reporting it ready. Statements return no personal content.
            for (const QString &sql : {
                     QStringLiteral("SELECT id, identity, kind, label FROM corpus LIMIT 0"),
                     QStringLiteral("SELECT id, name, name_key, created FROM list LIMIT 0"),
                     QStringLiteral("SELECT list_id, corpus_id, entry_id, sense_id, position FROM list_item LIMIT 0"),
                     QStringLiteral("SELECT corpus_id, entry_id, sense_id, title, body, modified FROM note LIMIT 0"),
                     QStringLiteral("SELECT position, corpus_id, entry_id, sense_id, query, scroll FROM history LIMIT 0")}) {
                execute(worker->database, sql);
            }
            worker->ready = true;
            state = State::Ready;
        } catch (const std::exception &error) {
            worker->error = QString::fromUtf8(error.what());
            worker->close();
        }
        QMetaObject::invokeMethod(self, [self, state, error = worker->error] {
            if (self) {
                self->m_state = state;
                self->m_error = error;
                Q_EMIT self->stateChanged();
            }
        });
    });
}

PersonalData::~PersonalData()
{
    // All earlier queued work is processed before this call: committed edits
    // are not lost when the last window closes with a write still queued.
    QMetaObject::invokeMethod(m_worker, [worker = m_worker] { worker->close(); }, Qt::BlockingQueuedConnection);
    m_thread.quit();
    m_thread.wait();
}

void PersonalData::transact(Work work, Done done)
{
    Q_ASSERT(QThread::currentThread() == thread());
    QPointer<PersonalData> self(this);
    QMetaObject::invokeMethod(m_worker, [worker = m_worker, self, work = std::move(work), done = std::move(done)] {
        QVariant result;
        QString error;
        if (!worker->ready) {
            error = worker->error;
        } else {
            try {
                if (!worker->database.transaction()) {
                    throw PersonalDataError(worker->database.lastError().text());
                }
                result = work(worker->database);
                if (!worker->database.commit()) {
                    throw PersonalDataError(worker->database.lastError().text());
                }
            } catch (const std::exception &failure) {
                worker->database.rollback();
                result.clear();
                error = QString::fromUtf8(failure.what());
            } catch (...) {
                worker->database.rollback();
                result.clear();
                error = tr("The personal-data change could not be saved. Try again.");
            }
        }
        QMetaObject::invokeMethod(self, [self, done, result, error] {
            if (self && done) {
                done(result, error);
            }
        });
    });
}

}
