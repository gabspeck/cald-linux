#pragma once

#include <QQuickAsyncImageProvider>

/*
 * image://corpus/<collection>/<path>: pictures and thumbnails read from the
 * open dictionary and decoded on the thread pool, scaled to the requested
 * size. Only the pict and thumb collections are served.
 */
class CorpusImageProvider : public QQuickAsyncImageProvider
{
public:
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;
    static QString url(const QString &collection, const QString &path);
};
