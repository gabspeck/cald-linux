#include <QCoreApplication>
#include <QCryptographicHash>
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

    void migrationCreatesARecoverableBackup()
    {
        QTemporaryDir folder;
        const QString path = folder.filePath(QStringLiteral("personal.sqlite"));
        {
            Connection original(path);
            PersonalData::execute(original.db, QStringLiteral("VACUUM"));
        }
        PersonalData store(path);
        QTRY_COMPARE(store.state(), PersonalData::State::Ready);
        QVERIFY(QFile::exists(store.backupPath()));
        Connection backup(store.backupPath());
        QCOMPARE(scalar(backup.db, QStringLiteral("PRAGMA user_version")).toInt(), 0);
        QVERIFY(backup.db.tables().isEmpty());
        QCOMPARE(scalar(backup.db, QStringLiteral("PRAGMA integrity_check")).toString(), QStringLiteral("ok"));
        // A current database is not migrated or backed up again.
        PersonalData reopened(path);
        QTRY_COMPARE(reopened.state(), PersonalData::State::Ready);
        QVERIFY(reopened.backupPath().isEmpty());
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
                PersonalData::execute(db, QStringLiteral("INSERT INTO list(id, corpus_id, name, name_key, created) VALUES(1, 1, 'Kept', 'kept', 'now')"));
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
                PersonalData::execute(db, QStringLiteral("INSERT INTO list_item(list_id, entry_id, position) VALUES(1, 'entry', 0)"));
                std::_Exit(73); // simulate process loss before COMMIT or cleanup
            }, [&app](QVariant, QString) { app.exit(75); });
        });
        return app.exec();
    }
    PersonalDataTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_personaldata.moc"
