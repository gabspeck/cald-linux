#pragma once

#include <QJsonObject>
#include <QString>

#include <functional>

class QIODevice;

namespace cald {

class Corpus;

// "000123456" → "00000/0000123/000123456.xml"; throws CorpusError otherwise.
QString idPath(const QString &identifier);
// SMART category code → its st collection path ("IID" → "IID_/IID.xml").
QString categoryPath(const QString &code);

/*
 * Reads every resource of every collection, inflates every block, and checks
 * the cross-references in entry, popup, include, advanced-search and SMART
 * XML: includes, entry references, pronunciations, SMART categories, word
 * building and verb endings. Collection failures do not hide other
 * collections. The report lists counts per collection, each failing resource
 * with a recovery action, and reference counts; "ok" is false on any error.
 * When `resourceManifest` is given, one JSON line per readable resource
 * (collection, path, size, sha256) is written to it.
 */
using ValidationProgress = std::function<void(const QString &collection, qint64 done, qint64 total)>;
QJsonObject validateCorpus(const Corpus &corpus, QIODevice *resourceManifest = nullptr, const ValidationProgress &progress = {});

// {"format": 1, "files": {relative path: {"size", "sha256"}}} for every original file.
QJsonObject originalManifest(const QString &root);
// {"added", "missing", "changed"}: sorted relative paths that differ from `expected`.
QJsonObject compareManifest(const QString &root, const QJsonObject &expected);

}
