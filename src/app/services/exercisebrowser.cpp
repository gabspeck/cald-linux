#include "exercisebrowser.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QRandomGenerator>
#include <QThreadPool>

#include "audioplayer.h"
#include "corpus.h"
#include "corpuserror.h"
#include "dictionary.h"

ExerciseBrowser::ExerciseBrowser(QObject *parent)
    : QAbstractListModel(parent)
{
    if (auto *dictionary = Dictionary::instance()) {
        connect(dictionary, &Dictionary::corpusChanged, this, [this] {
            ++m_generation;
            close();
            beginResetModel();
            m_catalog.clear();
            m_counts.clear();
            m_pages.clear();
            m_current = -1;
            m_loaded = m_loading = false;
            endResetModel();
            Q_EMIT readyChanged();
        });
    }
}

int ExerciseBrowser::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_catalog.size());
}

QVariant ExerciseBrowser::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= rowCount()) return {};
    const auto &item = m_catalog[size_t(index.row())];
    if (role == TitleRole || role == Qt::DisplayRole) return item.label;
    if (role == SectionRole) {
        const QString section = cald::exerciseSections().at(item.section);
        return item.group.isEmpty() ? section : QString(section + QStringLiteral(" / ") + item.group);
    }
    return {};
}

QHash<int, QByteArray> ExerciseBrowser::roleNames() const
{
    return {{TitleRole, "title"}, {SectionRole, "section"}};
}

QString ExerciseBrowser::title() const
{
    return m_current >= 0 ? m_catalog[size_t(m_current)].label : QString();
}

bool ExerciseBrowser::isPicture() const
{
    return m_current >= 0 && m_catalog[size_t(m_current)].kind == cald::Exercise::Picture;
}

QStringList ExerciseBrowser::pages(int row) const
{
    return row >= 0 && row < rowCount() ? cald::exercisePages(m_catalog[size_t(row)], m_counts) : QStringList();
}

QString ExerciseBrowser::answers() const
{
    return m_correct + m_wrong > 0
        ? tr("%1 answered, %2 correct, %3 wrong.").arg(m_correct + m_wrong).arg(m_correct).arg(m_wrong)
        : tr("[0 answered]");
}

void ExerciseBrowser::load()
{
    if (m_loaded || m_loading) return;
    const auto *dictionary = Dictionary::instance();
    const auto corpus = dictionary ? dictionary->sharedCorpus() : nullptr;
    if (!corpus) {
        reportMessage(tr("No dictionary is open."));
        return;
    }
    m_loading = true;
    const quint64 generation = ++m_generation;
    QPointer<ExerciseBrowser> self(this);
    QThreadPool::globalInstance()->start([self, corpus, generation] {
        std::vector<cald::Exercise> catalog;
        QHash<QString, int> counts;
        QString error;
        try {
            catalog = cald::exerciseMenu(*corpus);
            counts = cald::exercisePageCounts(*corpus);
        } catch (const cald::CorpusError &failure) {
            error = failure.message();
        }
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, generation, catalog = std::move(catalog), counts, error] {
            if (!self || self->m_generation != generation) return;
            self->m_loading = false;
            self->beginResetModel();
            self->m_catalog = catalog;
            self->m_counts = counts;
            self->endResetModel();
            self->m_loaded = error.isEmpty();
            self->m_error = error;
            Q_EMIT self->readyChanged();
            Q_EMIT self->stateChanged();
            if (self->m_loaded && self->rowCount() > 0) self->open(0);
        }, Qt::QueuedConnection);
    });
}

void ExerciseBrowser::open(int row, int page)
{
    if (row < 0 || row >= rowCount()) return;
    m_current = row;
    m_pages = pages(row);
    m_position = page >= 0 && page < m_pages.size() ? page : QRandomGenerator::global()->bounded(int(m_pages.size()));
    show();
}

void ExerciseBrowser::show()
{
    m_correct = m_wrong = 0;
    m_unanswered = 1;
    m_selected = false;
    m_error.clear();
    QUrl url;
    url.setScheme(QStringLiteral("cald"));
    url.setHost(QStringLiteral("exercise"));
    url.setPath(u'/' + m_pages.at(m_position));
    const bool reload = m_url == url;
    m_url = url;
    Q_EMIT stateChanged();
    Q_EMIT documentChanged();
    if (reload) Q_EMIT reloadRequested();
}

void ExerciseBrowser::more()
{
    if (m_pages.size() > 1) {
        m_position = (m_position + 1) % int(m_pages.size());
        show();
    }
}

void ExerciseBrowser::close()
{
    m_url.clear();
    Q_EMIT documentChanged();
}

void ExerciseBrowser::resume()
{
    if (m_current >= 0 && m_url.isEmpty()) show();
    else if (!m_loaded) load();
}

void ExerciseBrowser::acceptState(const QString &json)
{
    const auto state = QJsonDocument::fromJson(json.toUtf8());
    if (!state.isObject()) return;
    const auto object = state.object();
    m_correct = object.value(QStringLiteral("correct")).toInt();
    m_wrong = object.value(QStringLiteral("wrong")).toInt();
    m_unanswered = object.value(QStringLiteral("unanswered")).toInt(1);
    m_selected = object.value(QStringLiteral("selected")).toInt() != 0;
    Q_EMIT stateChanged();
    if (auto *audio = AudioPlayer::instance()) {
        for (const auto &sound : object.value(QStringLiteral("sounds")).toArray()) {
            if (sound.toString() == u"correct") audio->play(QStringLiteral("uk/ukco/ukcor/ukcorps008.mp3"));
            else if (sound.toString() == u"wrong") audio->play(QStringLiteral("uk/ukwr/ukwri/ukwriti004.mp3"));
        }
    }
}

void ExerciseBrowser::reportMessage(const QString &message)
{
    m_error = message;
    Q_EMIT stateChanged();
}

void ExerciseBrowser::reportConsole(int level, const QString &message)
{
    if (level >= 1 && !message.startsWith(QStringLiteral("Refused to execute inline event handler"))) {
        reportMessage(message);
    }
}

QString ExerciseBrowser::readinessScript() const
{
    const QByteArray encoded = QJsonDocument(QJsonArray{m_url.toString(QUrl::FullyEncoded)}).toJson(QJsonDocument::Compact);
    const QString expected = QString::fromUtf8(encoded.mid(1, encoded.size() - 2));
    return QStringLiteral("(()=>{if(location.href!==%1 || !document.documentElement || document.documentElement.dataset.caldExercise!=='ready')return '';"
                          "const ids=['pehead','pelist','htmlmap'];return ids.every(id=>{const f=document.getElementById(id);"
                          "return !f || (f.contentDocument && f.contentDocument.readyState==='complete');})?'yes':'';})()")
        .arg(expected);
}
