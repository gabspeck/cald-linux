#pragma once

#include <QJsonObject>
#include <QJsonArray>
#include <QList>
#include <QString>
#include <QStringList>

namespace bench {

struct Budget {
    QString name;
    QString description;
    double referenceMs; // the responsiveness spec's reference-tier value
    // The minimum-tier value when the spec records one; otherwise twice the
    // reference value.
    double minimumMs = 0;
};

// Frame pacing is judged against 60 Hz on every machine, whatever the
// development display runs at.
inline constexpr double FrameIntervalTargetMs = 1000.0 / 60.0;

// Reference-tier budgets; the minimum tier allows twice each value.
const QList<Budget> &budgets();

struct Result {
    QString name;
    double budgetMs = 0;
    QList<double> samplesMs;
    QStringList failures;
    double requiredPercentile = 0.95;
    double maximumMs = 0; // zero means no additional absolute ceiling
    // Why this budget was not measured (an OED2 budget without the disc or
    // its current index). Such a result is reported as not comparable and
    // does not fail the run; the report's notComparable says why.
    QString notMeasured;

    double median() const;
    double p95() const;
    bool passed() const;
};

struct Report {
    QString tier = QStringLiteral("unconstrained");
    QString cache = QStringLiteral("warm"); // warm or cold page cache for the corpus
    QJsonObject calibration;
    QJsonArray launches;
    QJsonArray oedLaunches; // one line per OED2 launch: times, query and lookup phases
    QJsonObject memory;
    QJsonObject oedMemory; // the OED2 memory gate; empty when OED2 was not measured
    QJsonObject interactionContext;
    QStringList notComparable; // reasons; empty when results count against the budgets
    QList<Result> results;
    qint64 privateMemoryKiB = -1;
    bool completeSuite = true;

    bool budgetsMet() const;
    QJsonObject toJson() const;
};

// Exit status: 0 all budgets met on a comparable run, 1 a budget failed,
// 2 budgets met but the run is not comparable (see notComparable).
int exitCode(const Report &report);

double percentile(QList<double> values, double fraction);

}
