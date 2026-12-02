#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include <cstdlib>
#include <memory>

#include "personaldata.h"

using cald::PersonalData;

namespace {
struct Connection {
    QString name = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);

    explicit Connection(const QString &path)
    {
        db.setDatabaseName(path);
        if (!db.open()) {
            throw std::runtime_error("Could not open test database");
        }
    }
    ~Connection()
    {
        db.close();
        db = QSqlDatabase();
        QSqlDatabase::removeDatabase(name);
    }
};

struct Outcome {
    bool done = false;
    QVariant value;
    QString error;
};

std::shared_ptr<Outcome> run(PersonalData &store, PersonalData::Work work)
{
    auto outcome = std::make_shared<Outcome>();
    store.transact(std::move(work), [outcome](QVariant value, QString error) {
        outcome->value = std::move(value);
        outcome->error = std::move(error);
        outcome->done = true;
    });
    (void)QTest::qWaitFor([&] { return outcome->done; }, 10000);
    return outcome;
}

QByteArray hash(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256);
}

QVariant scalar(QSqlDatabase &db, const QString &sql)
{
    auto query = PersonalData::execute(db, sql);
    if (!query.next()) {
        throw std::runtime_error("Missing test query result");
    }
    return query.value(0);
}
}

class PersonalDataTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void schemaAndConnectionStayOnTheWorker()
    {
        QTemporaryDir folder;
        PersonalData store(folder.filePath(QStringLiteral("personal.sqlite")));
        QTRY_COMPARE(store.state(), PersonalData::State::Ready);
        QThread *caller = QThread::currentThread();
        auto outcome = run(store, [caller](QSqlDatabase &db) {
            QStringList tables = db.tables();
            tables.sort();
            return QVariantMap{{QStringLiteral("tables"), tables},
                               {QStringLiteral("worker"), QThread::currentThread() != caller},
                               {QStringLiteral("version"), scalar(db, QStringLiteral("PRAGMA user_version"))},
                               {QStringLiteral("journal"), scalar(db, QStringLiteral("PRAGMA journal_mode"))},
                               {QStringLiteral("foreignKeys"), scalar(db, QStringLiteral("PRAGMA foreign_keys"))},
                               {QStringLiteral("synchronous"), scalar(db, QStringLiteral("PRAGMA synchronous"))}};
        });
        QVERIFY(outcome->done);
        QVERIFY2(outcome->error.isEmpty(), qPrintable(outcome->error));
        const QVariantMap values = outcome->value.toMap();
        QCOMPARE(values.value(QStringLiteral("tables")).toStringList(),
                 (QStringList{QStringLiteral("corpus"), QStringLiteral("history"),
                              QStringLiteral("list"), QStringLiteral("list_item"), QStringLiteral("note")}));
        QVERIFY(values.value(QStringLiteral("worker")).toBool());
        QCOMPARE(values.value(QStringLiteral("version")).toInt(), PersonalData::SchemaVersion);
        QCOMPARE(values.value(QStringLiteral("journal")).toString(), QStringLiteral("wal"));
        QCOMPARE(values.value(QStringLiteral("foreignKeys")).toInt(), 1);
        QCOMPARE(values.value(QStringLiteral("synchronous")).toInt(), 1);
    }

    // An existing empty database gets schema 2, and nothing else is written
    // beside it.
    void anEmptyDatabaseGetsSchema2()
    {
        QTemporaryDir folder;
        const QString path = folder.filePath(QStringLiteral("personal.sqlite"));
        {
            Connection empty(path);
            PersonalData::execute(empty.db, QStringLiteral("VACUUM"));
        }
        PersonalData store(path);
        QTRY_COMPARE(store.state(), PersonalData::State::Ready);
        auto version = run(store, [](QSqlDatabase &db) { return scalar(db, QStringLiteral("PRAGMA user_version")); });
        QVERIFY(version->done && version->error.isEmpty());
        QCOMPARE(version->value.toInt(), PersonalData::SchemaVersion);
        QStringList files = QDir(folder.path()).entryList(QDir::Files);
        files.removeIf([](const QString &name) { return name.endsWith(u"-wal") || name.endsWith(u"-shm"); });
        QCOMPARE(files, QStringList{QStringLiteral("personal.sqlite")});
    }

    // Schema 1, as the previous release wrote it.
    static void writeVersion1(const QString &path)
    {
        Connection v1(path);
        for (const char *sql : {
                 "CREATE TABLE corpus (id INTEGER PRIMARY KEY, identity TEXT NOT NULL UNIQUE)",
                 "CREATE TABLE list (id INTEGER PRIMARY KEY, corpus_id INTEGER NOT NULL REFERENCES corpus(id) ON DELETE CASCADE, "
                 "name TEXT NOT NULL CHECK(length(trim(name)) BETWEEN 1 AND 100), name_key TEXT NOT NULL, created TEXT NOT NULL, "
                 "UNIQUE(corpus_id, name_key))",
                 "CREATE TABLE list_item (list_id INTEGER NOT NULL REFERENCES list(id) ON DELETE CASCADE, entry_id TEXT NOT NULL, "
                 "sense_id TEXT NOT NULL DEFAULT '', position INTEGER NOT NULL CHECK(position >= 0), PRIMARY KEY(list_id, entry_id, sense_id), "
                 "UNIQUE(list_id, position))",
                 "CREATE TABLE note (corpus_id INTEGER NOT NULL REFERENCES corpus(id) ON DELETE CASCADE, entry_id TEXT NOT NULL, "
                 "sense_id TEXT NOT NULL DEFAULT '', title TEXT NOT NULL DEFAULT '', body TEXT NOT NULL, modified TEXT NOT NULL, "
                 "PRIMARY KEY(corpus_id, entry_id, sense_id))",
                 "CREATE TABLE history (corpus_id INTEGER NOT NULL REFERENCES corpus(id) ON DELETE CASCADE, position INTEGER NOT NULL "
                 "CHECK(position >= 0), entry_id TEXT NOT NULL, sense_id TEXT NOT NULL DEFAULT '', query TEXT NOT NULL, scroll REAL NOT NULL "
                 "DEFAULT 0 CHECK(scroll >= 0), PRIMARY KEY(corpus_id, position))",
                 "INSERT INTO corpus VALUES(1, 'aaa'), (2, 'bbb')",
                 "INSERT INTO list VALUES(10, 1, 'Words', 'words', 'then'), (11, 2, 'Words', 'words', 'later'), (12, 2, 'Other', 'other', 'now')",
                 "INSERT INTO list_item VALUES(10, 'e1', '', 0), (10, 'e2', 's2', 1), (11, 'e1', '', 0), (12, 'e9', '', 0)",
                 "INSERT INTO note VALUES(1, 'e1', '', 't', 'note one', 'then'), (2, 'e1', '', '', 'note two', 'now')",
                 "INSERT INTO history VALUES(2, 0, 'h20', '', 'q', 0), (1, 1, 'h11', '', 'q', 3), (1, 0, 'h10', '', 'q', 0)",
                 "PRAGMA user_version = 1"}) {
            PersonalData::execute(v1.db, QString::fromLatin1(sql));
        }
    }

    // Schema 1 is not converted: the database is refused with the "not
    // recognized" message and stays byte for byte as it was.
    void version1IsRefusedAndLeftUnchanged()
    {
        QTemporaryDir folder;
        const QString path = folder.filePath(QStringLiteral("personal.sqlite"));
        writeVersion1(path);
        const QByteArray before = hash(path);
        QVERIFY(!before.isEmpty());
        {
            PersonalData store(path);
            QTRY_COMPARE(store.state(), PersonalData::State::Unavailable);
            QVERIFY(store.errorMessage().contains(u"not recognized"));
        }
        QCOMPARE(hash(path), before);
        QCOMPARE(QDir(folder.path()).entryList(QDir::Files), QStringList{QStringLiteral("personal.sqlite")});
    }

    // One list holds entries of both dictionaries; the same entry id has a
    // note in each, kept apart.
    void listsAndNotesHoldItemsOfBothDictionaries()
    {
        QTemporaryDir folder;
        const QString path = folder.filePath(QStringLiteral("personal.sqlite"));
        {
            PersonalData store(path);
            QTRY_COMPARE(store.state(), PersonalData::State::Ready);
            auto saved = run(store, [](QSqlDatabase &db) -> QVariant {
                PersonalData::execute(db, QStringLiteral("INSERT INTO corpus(id, identity, kind, label) VALUES(1, 'c', 'cald3', 'CALD3'), (2, 'o', 'oed2', 'OED2')"));
                PersonalData::execute(db, QStringLiteral("INSERT INTO list(id, name, name_key, created) VALUES(1, 'Mixed', 'mixed', 'now')"));
                PersonalData::execute(db, QStringLiteral("INSERT INTO list_item(list_id, corpus_id, entry_id, position) VALUES(1, 1, 'set', 0), (1, 2, 'set', 1)"));
                PersonalData::execute(db, QStringLiteral("INSERT INTO note(corpus_id, entry_id, body, modified) VALUES(1, 'set', 'cald', 'now'), (2, 'set', 'oed', 'now')"));
                return {};
            });
            QVERIFY2(saved->done && saved->error.isEmpty(), qPrintable(saved->error));
        }
        // Both remain after a restart, each with its dictionary.
        PersonalData reopened(path);
        QTRY_COMPARE(reopened.state(), PersonalData::State::Ready);
        auto rows = run(reopened, [](QSqlDatabase &db) {
            return QVariantList{scalar(db, QStringLiteral("SELECT group_concat(c.label, ',') FROM (SELECT * FROM list_item ORDER BY position) i "
                                                          "JOIN corpus c ON c.id = i.corpus_id")),
                                scalar(db, QStringLiteral("SELECT body FROM note n JOIN corpus c ON c.id = n.corpus_id WHERE c.kind = 'oed2' AND entry_id = 'set'")),
                                scalar(db, QStringLiteral("SELECT body FROM note n JOIN corpus c ON c.id = n.corpus_id WHERE c.kind = 'cald3' AND entry_id = 'set'"))};
        });
        QVERIFY(rows->done && rows->error.isEmpty());
        QCOMPARE(rows->value.toList(), (QVariantList{QStringLiteral("CALD3,OED2"), QStringLiteral("oed"), QStringLiteral("cald")}));
    }

    void aFailedWriteRollsBackTheWholeTransaction()
    {
        QTemporaryDir folder;
        PersonalData store(folder.filePath(QStringLiteral("personal.sqlite")));
        QTRY_COMPARE(store.state(), PersonalData::State::Ready);
        auto failed = run(store, [](QSqlDatabase &db) -> QVariant {
            PersonalData::execute(db, QStringLiteral("INSERT INTO corpus(id, identity) VALUES(1, 'test')"));
            PersonalData::execute(db, QStringLiteral("INSERT INTO note(corpus_id, entry_id, body, modified) VALUES(999, 'entry', 'note', 'now')"));
            return {};
        });
        QVERIFY(failed->done);
        QVERIFY(!failed->error.isEmpty());
        auto rows = run(store, [](QSqlDatabase &db) { return scalar(db, QStringLiteral("SELECT count(*) FROM corpus")); });
        QVERIFY(rows->done && rows->error.isEmpty());
        QCOMPARE(rows->value.toInt(), 0);
        QCOMPARE(store.state(), PersonalData::State::Ready);
    }

    void queuedWritesAreCommittedWhenClosing()
    {
        QTemporaryDir folder;
        const QString path = folder.filePath(QStringLiteral("personal.sqlite"));
        {
            PersonalData store(path);
            QTRY_COMPARE(store.state(), PersonalData::State::Ready);
            store.transact([](QSqlDatabase &db) -> QVariant {
                PersonalData::execute(db, QStringLiteral("INSERT INTO corpus(identity) VALUES('saved-on-close')"));
                return {};
            });
            // No event-loop turn between submission and destruction.
        }
        Connection read(path);
        QCOMPARE(scalar(read.db, QStringLiteral("SELECT identity FROM corpus")).toString(), QStringLiteral("saved-on-close"));
    }

    void interruptedWriteKeepsCommittedData()
    {
        QTemporaryDir folder;
        const QString path = folder.filePath(QStringLiteral("personal.sqlite"));
        {
            PersonalData store(path);
            QTRY_COMPARE(store.state(), PersonalData::State::Ready);
            auto saved = run(store, [](QSqlDatabase &db) -> QVariant {
                PersonalData::execute(db, QStringLiteral("INSERT INTO corpus(id, identity) VALUES(1, 'committed')"));
                PersonalData::execute(db, QStringLiteral("INSERT INTO list(id, name, name_key, created) VALUES(1, 'Kept', 'kept', 'now')"));
                return {};
            });
            QVERIFY(saved->done && saved->error.isEmpty());
        }
        QProcess writer;
        writer.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--crash-write"), path});
        QVERIFY(writer.waitForFinished(10000));
        QCOMPARE(writer.exitStatus(), QProcess::NormalExit);
        QCOMPARE(writer.exitCode(), 73);
        PersonalData recovered(path);
        QTRY_COMPARE(recovered.state(), PersonalData::State::Ready);
        auto rows = run(recovered, [](QSqlDatabase &db) {
            return QVariantList{scalar(db, QStringLiteral("SELECT name FROM list")),
                                scalar(db, QStringLiteral("SELECT count(*) FROM note")),
                                scalar(db, QStringLiteral("SELECT count(*) FROM list_item")),
                                scalar(db, QStringLiteral("PRAGMA integrity_check"))};
        });
        QVERIFY(rows->done && rows->error.isEmpty());
        QCOMPARE(rows->value.toList(), (QVariantList{QStringLiteral("Kept"), 0, 0, QStringLiteral("ok")}));
    }

    void newerFormatsAreRefusedWithoutModification()
    {
        QTemporaryDir folder;
        const QString path = folder.filePath(QStringLiteral("personal.sqlite"));
        {
            Connection future(path);
            PersonalData::execute(future.db, QStringLiteral("CREATE TABLE future_data(value TEXT)"));
            PersonalData::execute(future.db, QStringLiteral("INSERT INTO future_data VALUES('keep this')"));
            PersonalData::execute(future.db, QStringLiteral("PRAGMA user_version = %1").arg(PersonalData::SchemaVersion + 1));
        }
        const QByteArray before = hash(path);
        QVERIFY(!before.isEmpty());
        {
            PersonalData refused(path);
            QTRY_COMPARE(refused.state(), PersonalData::State::NewerSchema);
            QVERIFY(!refused.errorMessage().isEmpty());
            auto outcome = run(refused, [](QSqlDatabase &) { return QVariant(true); });
            QVERIFY(outcome->done);
            QVERIFY(!outcome->error.isEmpty());
            QVERIFY(!outcome->value.isValid());
        }
        QCOMPARE(hash(path), before);
        QCOMPARE(QDir(folder.path()).entryList(QDir::Files).size(), 1);
    }

    void unversionedUnknownSchemasAreNotConverted()
    {
        QTemporaryDir folder;
        const QString path = folder.filePath(QStringLiteral("personal.sqlite"));
        {
            Connection unknown(path);
            PersonalData::execute(unknown.db, QStringLiteral("CREATE TABLE unknown(value TEXT)"));
        }
        const QByteArray before = hash(path);
        PersonalData store(path);
        QTRY_COMPARE(store.state(), PersonalData::State::Unavailable);
        QCOMPARE(hash(path), before);
    }
};

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    if (argc == 3 && qstrcmp(argv[1], "--crash-write") == 0) {
        PersonalData store(QString::fromLocal8Bit(argv[2]));
        QObject::connect(&store, &PersonalData::stateChanged, &app, [&] {
            if (store.state() != PersonalData::State::Ready) {
                app.exit(74);
                return;
            }
            store.transact([](QSqlDatabase &db) -> QVariant {
                PersonalData::execute(db, QStringLiteral("INSERT INTO note(corpus_id, entry_id, body, modified) VALUES(1, 'entry', 'uncommitted', 'now')"));
                PersonalData::execute(db, QStringLiteral("INSERT INTO list_item(list_id, corpus_id, entry_id, position) VALUES(1, 1, 'entry', 0)"));
                std::_Exit(73); // simulate process loss before COMMIT or cleanup
            }, [&app](QVariant, QString) { app.exit(75); });
        });
        return app.exec();
    }
    PersonalDataTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_personaldata.moc"
