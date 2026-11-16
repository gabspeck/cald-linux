#include "pagerouter.h"

namespace {

// The channel all routers share.
class Hub : public QObject
{
    Q_OBJECT
Q_SIGNALS:
    void entryRequested(const QString &entryId, const QString &focus, const QString &context, const QString &highlight);
    void lookupRequested(const QString &text);
    void categoryRequested(const QString &code, const QStringList &also);
    void categoryShown(const QString &code, const QStringList &also);
    void pictureShown(int tocRow, const QString &area);
    void practiceShown(const QString &word, const QString &ukPath, const QString &usPath);
    void studyShown(int group, int row);
    void helpShown(const QString &route);
};

Hub *hub()
{
    static Hub instance;
    return &instance;
}

}

PageRouter::PageRouter(QObject *parent)
    : QObject(parent)
{
    connect(hub(), &Hub::entryRequested, this, &PageRouter::entryRequested);
    connect(hub(), &Hub::lookupRequested, this, &PageRouter::lookupRequested);
    connect(hub(), &Hub::categoryRequested, this, &PageRouter::categoryRequested);
    connect(hub(), &Hub::categoryShown, this, &PageRouter::categoryShown);
    connect(hub(), &Hub::pictureShown, this, &PageRouter::pictureShown);
    connect(hub(), &Hub::practiceShown, this, &PageRouter::practiceShown);
    connect(hub(), &Hub::studyShown, this, &PageRouter::studyShown);
    connect(hub(), &Hub::helpShown, this, &PageRouter::helpShown);
}

void PageRouter::openEntry(const QString &entryId, const QString &focus, const QString &context, const QString &highlight)
{
    Q_EMIT hub()->entryRequested(entryId, focus, context, highlight);
}

void PageRouter::lookUp(const QString &text)
{
    Q_EMIT hub()->lookupRequested(text);
}

void PageRouter::openCategory(const QString &code, const QStringList &also)
{
    Q_EMIT hub()->categoryRequested(code, also);
}

void PageRouter::showCategory(const QString &code, const QStringList &also)
{
    Q_EMIT hub()->categoryShown(code, also);
}

void PageRouter::showPicture(int tocRow, const QString &area)
{
    Q_EMIT hub()->pictureShown(tocRow, area);
}

void PageRouter::showPractice(const QString &word, const QString &ukPath, const QString &usPath)
{
    Q_EMIT hub()->practiceShown(word, ukPath, usPath);
}

void PageRouter::showStudy(int group, int row)
{
    Q_EMIT hub()->studyShown(group, row);
}

void PageRouter::showHelp(const QString &route)
{
    Q_EMIT hub()->helpShown(route);
}

#include "pagerouter.moc"
