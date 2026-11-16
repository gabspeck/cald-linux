#pragma once

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QString>

// tests/data/search-golden.json: the prototype's results for a fixed query
// set over the supplied corpus, the oracle for the query engine.
namespace golden {

struct Query {
    QString queryClass;
    QString collection;
    QString query;
    bool malformed = false;     // the prototype reported a query error
    QString error;
    QList<qint64> rows;         // ARL record rows, in result order
};

inline QList<Query> load()
{
    QFile file(QStringLiteral(CALD_TEST_DATA_DIR "/search-golden.json"));
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    QList<Query> queries;
    const QJsonArray array = QJsonDocument::fromJson(file.readAll()).object().value(u"queries").toArray();
    for (const QJsonValue &value : array) {
        const QJsonObject object = value.toObject();
        Query query{object.value(u"class").toString(), object.value(u"collection").toString(), object.value(u"query").toString()};
        if (object.contains(u"error")) {
            query.malformed = true;
            query.error = object.value(u"error").toString();
        } else {
            qint64 row = 0;
            for (const QJsonValue &delta : object.value(u"row_deltas").toArray()) {
                row += delta.toInteger();
                query.rows.append(row);
            }
        }
        queries.append(query);
    }
    return queries;
}

}
