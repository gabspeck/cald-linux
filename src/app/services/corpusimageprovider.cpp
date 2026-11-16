#include "corpusimageprovider.h"

#include <QBuffer>
#include <QImageReader>
#include <QRunnable>
#include <QThreadPool>
#include <QUrl>

#include "corpus.h"
#include "corpuserror.h"
#include "dictionary.h"
#include "virtualfiles.h"

namespace {

// Reads and decodes on the thread pool; the result reaches the response on
// the interface thread through a queued connection, which is dropped if
// the response is gone.
class Decoder : public QObject, public QRunnable
{
    Q_OBJECT
public:
    Decoder(std::shared_ptr<const cald::Corpus> corpus, QString collection, QString path, QSize requested)
        : m_corpus(std::move(corpus))
        , m_collection(std::move(collection))
        , m_path(std::move(path))
        , m_requested(requested)
    {
    }

    void run() override
    {
        QImage image;
        QString error;
        try {
            if (!m_corpus) {
                throw cald::CorpusError(QStringLiteral("No picture %1 in %2").arg(m_path, m_collection));
            }
            QByteArray data = m_corpus->read(m_collection, m_path);
            QBuffer buffer(&data);
            QImageReader reader(&buffer);
            if (m_requested.isValid() && !m_requested.isEmpty() && reader.size().isValid()) {
                reader.setScaledSize(reader.size().scaled(m_requested, Qt::KeepAspectRatio));
            }
            image = reader.read();
            if (image.isNull()) {
                error = QStringLiteral("Cannot decode %1: %2").arg(m_path, reader.errorString());
            }
        } catch (const cald::CorpusError &failure) {
            error = failure.message();
        }
        Q_EMIT done(image, error);
    }

Q_SIGNALS:
    void done(const QImage &image, const QString &error);

private:
    std::shared_ptr<const cald::Corpus> m_corpus;
    QString m_collection;
    QString m_path;
    QSize m_requested;
};

class Response final : public QQuickImageResponse
{
public:
    explicit Response(Decoder *decoder)
    {
        connect(decoder, &Decoder::done, this, [this](const QImage &image, const QString &error) {
            m_image = image;
            m_error = error;
            Q_EMIT finished();
        }, Qt::QueuedConnection);
    }

    QQuickTextureFactory *textureFactory() const override
    {
        return QQuickTextureFactory::textureFactoryForImage(m_image);
    }
    QString errorString() const override
    {
        return m_error;
    }

private:
    QImage m_image;
    QString m_error;
};

}

QQuickImageResponse *CorpusImageProvider::requestImageResponse(const QString &id, const QSize &requestedSize)
{
    const QString decoded = QUrl::fromPercentEncoding(id.toUtf8());
    const QString collection = decoded.section(u'/', 0, 0);
    QString path = decoded.section(u'/', 1);
    Dictionary *dictionary = Dictionary::instance();
    std::shared_ptr<const cald::Corpus> corpus = dictionary ? dictionary->sharedCorpus() : nullptr;
    if (collection != u"pict" && collection != u"thumb") {
        corpus.reset(); // only pictures are served
    }
    try {
        path = cald::cleanPath(path);
    } catch (const cald::CorpusError &) {
        corpus.reset();
    }
    auto *decoder = new Decoder(corpus, collection, path, requestedSize);
    auto *response = new Response(decoder);
    QThreadPool::globalInstance()->start(decoder);
    return response;
}

QString CorpusImageProvider::url(const QString &collection, const QString &path)
{
    return QStringLiteral("image://corpus/") + collection + u'/' + QString::fromUtf8(QUrl::toPercentEncoding(path, "/"));
}

#include "corpusimageprovider.moc"
