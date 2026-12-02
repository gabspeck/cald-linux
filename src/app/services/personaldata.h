#pragma once

#include <QObject>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QThread>
#include <QVariant>

#include <functional>
#include <stdexcept>

namespace cald {

class PersonalDataError : public std::runtime_error
{
public:
    explicit PersonalDataError(const QString &message)
        : std::runtime_error(message.toStdString())
    {
    }
};

// Owns one SQLite connection on a dedicated thread. Work runs in submission
// order and in transactions; results return on this object's thread. It is
// independent of the corpus and index, so a storage failure cannot disable lookup.
class PersonalData : public QObject
{
    Q_OBJECT
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY stateChanged)

public:
    enum class State { Opening, Ready, Unavailable, NewerSchema };
    Q_ENUM(State)
    // 2: lists and history shared by the dictionaries (docs/personal-data.md).
    static constexpr int SchemaVersion = 2;

    using Work = std::function<QVariant(QSqlDatabase &)>;
    using Done = std::function<void(QVariant result, QString error)>;

    explicit PersonalData(const QString &path = {}, QObject *parent = nullptr);
    ~PersonalData() override;

    static QString defaultPath();
    State state() const { return m_state; }
    QString errorMessage() const { return m_error; }
    QString path() const { return m_path; }

    // May be queued during Opening. A failed operation rolls back its whole
    // transaction. Work must not retain the connection or return SQL objects.
    // Destruction drains queued writes and closes the connection on its thread.
    void transact(Work work, Done done = {});

    // Prepared SQL, including bound values. Throws PersonalDataError on failure.
    // Call only inside a Work function (or on another connection owned by the caller).
    static QSqlQuery execute(QSqlDatabase &database, const QString &sql, const QVariantList &values = {});

Q_SIGNALS:
    void stateChanged();

private:
    struct Worker;
    QThread m_thread;
    Worker *m_worker;
    State m_state = State::Opening;
    QString m_path;
    QString m_error;
};

}
