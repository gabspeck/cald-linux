#pragma once

#include <QString>
#include <QTemporaryDir>

#include <memory>

#include "searchindex.h"

// The full-corpus index for query tests: CALD_TEST_INDEX (built once by the
// ctest fixture) or, when unset but CALD_TEST_CORPUS is, a fresh build.
// Returns nullptr when no corpus is configured.
inline std::shared_ptr<const cald::SearchIndex> openTestIndex()
{
    QString path = qEnvironmentVariable("CALD_TEST_INDEX");
    if (path.isEmpty()) {
        const QString corpus = qEnvironmentVariable("CALD_TEST_CORPUS");
        if (corpus.isEmpty()) {
            return nullptr;
        }
        static QTemporaryDir dir;
        path = dir.filePath(QStringLiteral("index.cidx"));
        if (!QFile::exists(path)) {
            cald::buildIndex(corpus, path);
        }
    }
    return cald::SearchIndex::open(path);
}
