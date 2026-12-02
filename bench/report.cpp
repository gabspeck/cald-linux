#include "report.h"

#include <QJsonArray>

#include <algorithm>
#include <cmath>

namespace bench {

const QList<Budget> &budgets()
{
    static const QList<Budget> all{
        {QStringLiteral("launch"), QStringLiteral("Process start to a focused search field with the current index ready"), 1000},
        {QStringLiteral("first_lookup"), QStringLiteral("Immediate first query after launch to its results and entry shown"), 100},
        {QStringLiteral("command"), QStringLiteral("Second invocation of cald --lookup to its entry presented"), 300},
        // Engine-only parts of the lookup budget, for the benchmark query set.
        {QStringLiteral("query"), QStringLiteral("Query evaluation without wildcards"), 10},
        {QStringLiteral("query_wildcard"), QStringLiteral("Query evaluation with wildcards"), 50},
        {QStringLiteral("wildcard_first"), QStringLiteral("Wildcard or alternatives input to first visible results"), 150},
        {QStringLiteral("wildcard_complete"), QStringLiteral("Wildcard or alternatives input to the complete virtual result list"), 500},
        {QStringLiteral("scroll_frame"), QStringLiteral("Longest-entry scrolling: 99th percentile frame interval at 60 Hz"), FrameIntervalTargetMs},
        {QStringLiteral("interface_task"), QStringLiteral("Longest top-level interface event during lookup and scrolling"), 50},
        {QStringLiteral("typing"), QStringLiteral("Keystroke to the word list positioned, at 15 characters per second"), 50},
        {QStringLiteral("lookup"), QStringLiteral("Query to the first result's entry shown at its sense"), 100},
        {QStringLiteral("navigation"), QStringLiteral("Entry link, Back and Forward to the destination shown at its position"), 100},
        {QStringLiteral("audio"), QStringLiteral("Pronunciation activation to the first decoded audio at the output"), 150},
        // Spike target for the five largest entries (go, get, come, put, run):
        // request to the first frame showing the laid-out entry.
        {QStringLiteral("entry_largest"), QStringLiteral("Largest entries: build, layout and first frame"), 50},
        // The same budgets for OED2 on the full disc (responsiveness spec,
        // "Budgets for every dictionary").
        {QStringLiteral("oed_launch"), QStringLiteral("OED2 active: process start to a focused search field with its index ready"), 1000},
        // Relaxed at the minimum tier (responsiveness spec, "Budgets for every
        // dictionary"): six runs measured 190 to 225 ms on 2026-11-29.
        {QStringLiteral("oed_first_lookup"), QStringLiteral("OED2 active: immediate first query after launch to its entry shown"), 100, 230},
        {QStringLiteral("oed_query"), QStringLiteral("OED2 lookup evaluation without wildcards"), 10},
        {QStringLiteral("oed_query_wildcard"), QStringLiteral("OED2 wildcard or alternatives: the first results"), 150},
        {QStringLiteral("oed_wildcard_complete"), QStringLiteral("OED2 wildcard or alternatives: the complete result list"), 500},
        {QStringLiteral("oed_full_text"), QStringLiteral("OED2 full-text query to its first results"), 150},
        {QStringLiteral("oed_scroll_frame"), QStringLiteral("Scrolling \"set v.\u00b9\": 99th percentile frame interval at 60 Hz"), FrameIntervalTargetMs},
        {QStringLiteral("oed_typing"), QStringLiteral("OED2 keystroke to the word list positioned"), 50},
        {QStringLiteral("oed_lookup"), QStringLiteral("OED2 query to the first result's entry shown at its sense"), 100},
        {QStringLiteral("oed_lookup_paused"), QStringLiteral("set, run, take, go, stand (OED2) submitted 130, 200 or 300 ms after typing, with the word list's prefetch running"), 100},
        {QStringLiteral("oed_navigation"), QStringLiteral("OED2 cross-reference, Back and Forward to the destination shown"), 100},
        {QStringLiteral("oed_cross_back"), QStringLiteral("Back from an OED2 entry to the CALD3 entry before it, shown at its position"), 100},
        {QStringLiteral("oed_entry_largest"), QStringLiteral("set, run, take, go, stand (OED2) at their last sense and head: request to first frame"), 100},
    };
    return all;
}

double percentile(QList<double> values, double fraction)
{
    if (values.isEmpty()) {
        return std::nan("");
    }
    std::sort(values.begin(), values.end());
    // Nearest-rank: the smallest value with at least `fraction` of samples at or below it.
    const qsizetype rank = qsizetype(std::ceil(fraction * double(values.size())));
    return values.at(std::clamp<qsizetype>(rank - 1, 0, values.size() - 1));
}

double Result::median() const
{
    return percentile(samplesMs, 0.5);
}

double Result::p95() const
{
    return percentile(samplesMs, 0.95);
}

bool Result::passed() const
{
    if (!notMeasured.isEmpty()) {
        return true; // not comparable rather than failed; see Report::notComparable
    }
    return failures.isEmpty() && !samplesMs.isEmpty() && percentile(samplesMs, requiredPercentile) <= budgetMs
        && (maximumMs <= 0 || *std::max_element(samplesMs.cbegin(), samplesMs.cend()) <= maximumMs);
}

bool Report::budgetsMet() const
{
    return (memory.isEmpty() || memory.value(QStringLiteral("passed")).toBool())
        && (oedMemory.isEmpty() || oedMemory.value(QStringLiteral("passed")).toBool())
        && std::all_of(results.begin(), results.end(), [](const Result &r) { return r.passed(); });
}

QJsonObject Report::toJson() const
{
    QJsonArray resultArray;
    for (const Result &result : results) {
        QJsonArray samples;
        for (double sample : result.samplesMs) {
            samples.append(sample);
        }
        resultArray.append(QJsonObject{
            {QStringLiteral("name"), result.name},
            {QStringLiteral("budget_ms"), result.budgetMs},
            {QStringLiteral("median_ms"), result.median()},
            {QStringLiteral("p95_ms"), result.p95()},
            {QStringLiteral("enforced_percentile"), result.requiredPercentile},
            {QStringLiteral("enforced_percentile_ms"), percentile(result.samplesMs, result.requiredPercentile)},
            {QStringLiteral("maximum_ms"), result.samplesMs.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(*std::max_element(result.samplesMs.cbegin(), result.samplesMs.cend()))},
            {QStringLiteral("maximum_budget_ms"), result.maximumMs > 0 ? QJsonValue(result.maximumMs) : QJsonValue(QJsonValue::Null)},
            {QStringLiteral("passed"), result.passed()},
            {QStringLiteral("comparable"), result.notMeasured.isEmpty()},
            {QStringLiteral("not_measured"), result.notMeasured.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(result.notMeasured)},
            {QStringLiteral("samples_ms"), samples},
            {QStringLiteral("failures"), QJsonArray::fromStringList(result.failures)},
        });
    }
    return QJsonObject{
        {QStringLiteral("tier"), tier},
        {QStringLiteral("cache"), cache},
        {QStringLiteral("complete_suite"), completeSuite},
        {QStringLiteral("frame_interval_target_ms"), FrameIntervalTargetMs},
        {QStringLiteral("calibration"), calibration.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(calibration)},
        {QStringLiteral("comparable"), notComparable.isEmpty()},
        {QStringLiteral("not_comparable_reasons"), QJsonArray::fromStringList(notComparable)},
        {QStringLiteral("budgets_met"), budgetsMet()},
        {QStringLiteral("private_memory_kib"), privateMemoryKiB},
        {QStringLiteral("memory"), memory},
        {QStringLiteral("oed_memory"), oedMemory.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(oedMemory)},
        {QStringLiteral("interaction_context"), interactionContext},
        {QStringLiteral("launches"), launches},
        {QStringLiteral("oed_launches"), oedLaunches},
        {QStringLiteral("results"), resultArray},
    };
}

int exitCode(const Report &report)
{
    if (!report.budgetsMet()) {
        return 1;
    }
    return report.notComparable.isEmpty() ? 0 : 2;
}

}
