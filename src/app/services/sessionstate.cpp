#include "sessionstate.h"
#include <atomic>

#include <KConfigGroup>
#include <QGuiApplication>
#include <QScreen>

#include "dictionary.h"
#include "normalize.h"
#include "searchindex.h"

namespace {
QString text(const QVariant &value)
{
    const QString result = value.toString();
    return result.isNull() ? QStringLiteral("") : result;
}
}

SessionState::SessionState(QObject *parent)
    : QObject(parent)
    , m_config(KSharedConfig::openStateConfig(QStringLiteral("cald3staterc")))
{
    m_save.setSingleShot(true);
    m_save.setInterval(400);
    connect(&m_save, &QTimer::timeout, this, &SessionState::flush);
}

SessionState::~SessionState()
{
    flush();
}

void SessionState::setController(EntryController *controller)
{
    if (m_controller == controller) {
        return;
    }
    if (m_controller) {
        disconnect(m_controller, nullptr, this, nullptr);
    }
    m_controller = controller;
    if (controller) {
        connect(controller, &EntryController::opened, this, &SessionState::scheduleSave);
        connect(controller, &EntryController::historyChanged, this, [this] {
            if (!m_applying) ++m_activity;
            scheduleSave();
        });
        connect(controller, &EntryController::flickableChanged, this, &SessionState::observeScroll);
    }
    observeScroll();
    Q_EMIT controllerChanged();
}

void SessionState::observeScroll()
{
    if (m_flickable) {
        disconnect(m_flickable, nullptr, this, nullptr);
    }
    m_flickable = m_controller ? m_controller->flickable() : nullptr;
    if (m_flickable) {
        connect(m_flickable, SIGNAL(contentYChanged()), this, SLOT(scheduleSave()));
    }
}

void SessionState::setWindow(QQuickWindow *window)
{
    if (m_window == window) {
        return;
    }
    if (m_window) {
        disconnect(m_window, nullptr, this, nullptr);
    }
    m_window = window;
    if (window) {
        for (auto signal : {&QWindow::widthChanged, &QWindow::heightChanged, &QWindow::xChanged, &QWindow::yChanged}) {
            connect(window, signal, this, [this] { captureGeometry(); });
        }
        connect(window, &QWindow::windowStateChanged, this, [this] { captureGeometry(); });
        connect(window, &QQuickWindow::closing, this, [this] { scheduleSave(); captureGeometry(); flush(); });
    }
    Q_EMIT windowChanged();
}

void SessionState::setQuery(const QString &query)
{
    if (m_query == query) {
        return;
    }
    m_query = query;
    if (!m_applying) {
        ++m_activity;
    }
    Q_EMIT queryChanged();
    scheduleSave();
}

void SessionState::initialize()
{
    if (m_initialized) {
        return;
    }
    if (m_window) {
        const KConfigGroup geometry(m_config, QStringLiteral("MainWindow"));
        if (geometry.hasKey("Width") && geometry.hasKey("Height")) {
            const QRect area = m_window->screen()->availableGeometry();
            m_window->resize(qBound(m_window->minimumWidth(), geometry.readEntry("Width", m_window->width()), qMax(area.width(), m_window->minimumWidth())),
                             qBound(m_window->minimumHeight(), geometry.readEntry("Height", m_window->height()), qMax(area.height(), m_window->minimumHeight())));
            if (!QGuiApplication::platformName().startsWith(u"wayland")) {
                const int x = qBound(area.left(), geometry.readEntry("X", m_window->x()), qMax(area.left(), area.right() - m_window->width() + 1));
                const int y = qBound(area.top(), geometry.readEntry("Y", m_window->y()), qMax(area.top(), area.bottom() - m_window->height() + 1));
                m_window->setPosition(x, y);
            }
            if (geometry.readEntry("Maximized", false)) {
                m_window->showMaximized();
            }
        }
    }
    m_initialized = true;
    // Restoring an entry reads source XML. Present usable search first; input
    // arriving before the saved history still wins through m_activity.
    if (m_window) {
        const auto readyFrame = std::make_shared<std::atomic<bool>>(false);
        auto *dictionary = Dictionary::instance();
        const auto synchronized = connect(m_window, &QQuickWindow::beforeSynchronizing, this, [readyFrame, dictionary] {
            readyFrame->store(dictionary && dictionary->isReady());
        }, Qt::DirectConnection); // GUI state is frozen during synchronization
        connect(m_window, &QQuickWindow::frameSwapped, this, [this, readyFrame, synchronized] {
            if (!m_presented && readyFrame->load()) {
                m_presented = true;
                disconnect(synchronized);
                tryRestore();
            }
        }, Qt::QueuedConnection);
    } else {
        m_presented = true;
    }
    captureGeometry();
    m_library = PersonalLibrary::instance();
    if (m_library) {
        connect(m_library, &PersonalLibrary::statusChanged, this, &SessionState::tryRestore);
        connect(m_library, &PersonalLibrary::selectionChanged, this, &SessionState::scheduleSave);
    }
    if (Dictionary *dictionary = Dictionary::instance()) {
        connect(dictionary, &Dictionary::corpusChanged, this, [this] {
            ++m_epoch;
            m_activity = 0;
            m_bound = false;
            m_restoring = false;
        });
    }
    tryRestore();
}

void SessionState::captureGeometry()
{
    if (!m_initialized || !m_window) {
        return;
    }
    const bool maximized = m_window->windowState() == Qt::WindowMaximized;
    if (!maximized && m_window->windowState() != Qt::WindowFullScreen) {
        m_geometry.insert(QStringLiteral("Width"), m_window->width());
        m_geometry.insert(QStringLiteral("Height"), m_window->height());
        m_geometry.insert(QStringLiteral("X"), m_window->x());
        m_geometry.insert(QStringLiteral("Y"), m_window->y());
    }
    m_geometry.insert(QStringLiteral("Maximized"), maximized);
    m_geometryDirty = true;
    m_save.start();
}

void SessionState::tryRestore()
{
    if (!m_initialized || !m_presented || !m_controller || !m_library || !m_library->available() || m_library->busy() || m_restoring) {
        return;
    }
    if (m_bound && m_identity == m_library->identity()) {
        return;
    }
    flush(); // preserve the previous corpus's last captured reading state
    m_identity = m_library->identity();
    m_corpus = m_library->corpusId();
    m_bound = true;
    m_restoring = true;
    const quint64 epoch = m_epoch;
    const quint64 activity = m_activity;
    const bool alreadyUsed = m_activity > 0;
    const qint64 corpus = m_corpus;
    const auto index = Dictionary::instance()->index();
    const KConfigGroup group(m_config, QStringLiteral("Corpus-") + QString::fromLatin1(m_identity.toHex()));
    const int position = group.readEntry("HistoryPosition", -1);
    const QString query = group.readEntry("LastQuery", QString());
    const qint64 selectedList = group.readEntry("SelectedList", qint64(-1));
    QPointer<SessionState> self(this);
    m_library->storage().transact([corpus, index](QSqlDatabase &db) -> QVariant {
        QVariantList entries;
        auto saved = cald::PersonalData::execute(db, QStringLiteral("SELECT entry_id, sense_id, query, scroll FROM history "
                                                                  "WHERE corpus_id = ? ORDER BY position LIMIT 20"), {corpus});
        while (saved.next()) {
            const QString id = saved.value(0).toString();
            QString title;
            const quint32 anchor = index->findAnchor(id.toUtf8());
            if (anchor != cald::index::NoEntry) {
                title = cald::plainText(index->string(index->entries()[index->anchors()[anchor].entry].title)).simplified();
            }
            if (id.startsWith(u"extra/wordbuild/")) title = tr("Word building");
            if (id.startsWith(u"extra/vending/")) title = tr("Verb endings");
            entries.append(QVariantMap{{QStringLiteral("entryId"), id}, {QStringLiteral("senseId"), saved.value(1)},
                                       {QStringLiteral("query"), saved.value(2)}, {QStringLiteral("scroll"), saved.value(3)},
                                       {QStringLiteral("title"), title}});
        }
        return entries;
    }, [self, epoch, activity, alreadyUsed, position, query, selectedList](QVariant value, QString error) {
        if (!self || self->m_epoch != epoch) {
            return;
        }
        if (error.isEmpty() && !alreadyUsed && self->m_activity == activity) {
            self->m_applying = true;
            const QVariantList entries = value.toList();
            if (!entries.isEmpty()) {
                const int restoredPosition = position >= 0 && position < entries.size() ? position : int(entries.size()) - 1;
                self->m_controller->restoreHistoryState({{QStringLiteral("entries"), entries},
                                                        {QStringLiteral("position"), restoredPosition}});
            }
            Q_EMIT self->restoreQuery(query);
            if (selectedList > 0) {
                self->m_library->selectList(selectedList);
            }
            self->m_applying = false;
        }
        self->m_restoring = false;
        self->m_error = error;
        Q_EMIT self->stateChanged();
        self->scheduleSave();
    });
}

void SessionState::scheduleSave()
{
    Dictionary *dictionary = Dictionary::instance();
    if (!m_initialized || !m_bound || m_restoring || !m_controller || !dictionary || !dictionary->isReady()
        || dictionary->index()->contentHash() != m_identity) {
        return;
    }
    m_history = m_controller->historyState();
    m_historyDirty = true;
    m_save.start();
}

void SessionState::flush()
{
    m_save.stop();
    if (!m_initialized) {
        return;
    }
    if (m_geometryDirty) {
        KConfigGroup geometry(m_config, QStringLiteral("MainWindow"));
        for (auto it = m_geometry.cbegin(); it != m_geometry.cend(); ++it) {
            geometry.writeEntry(it.key(), it.value());
        }
        m_geometryDirty = false;
    }
    if (m_historyDirty && m_library && m_corpus > 0) {
        const QVariantMap history = m_history;
        const qint64 corpus = m_corpus;
        KConfigGroup state(m_config, QStringLiteral("Corpus-") + QString::fromLatin1(m_identity.toHex()));
        state.writeEntry("LastQuery", m_query);
        state.writeEntry("HistoryPosition", history.value(QStringLiteral("position"), -1).toInt());
        state.writeEntry("SelectedList", m_library->selectedList());
        m_historyDirty = false;
        QPointer<SessionState> self(this);
        m_library->storage().transact([corpus, history](QSqlDatabase &db) -> QVariant {
            cald::PersonalData::execute(db, QStringLiteral("DELETE FROM history WHERE corpus_id = ?"), {corpus});
            const QVariantList entries = history.value(QStringLiteral("entries")).toList();
            for (int i = 0; i < entries.size(); ++i) {
                const QVariantMap row = entries.at(i).toMap();
                cald::PersonalData::execute(db, QStringLiteral("INSERT INTO history(corpus_id, position, entry_id, sense_id, query, scroll) VALUES(?, ?, ?, ?, ?, ?)"),
                                           {corpus, i, text(row.value(QStringLiteral("entryId"))), text(row.value(QStringLiteral("senseId"))),
                                            text(row.value(QStringLiteral("query"))), row.value(QStringLiteral("scroll"))});
            }
            return {};
        }, [self](QVariant, QString error) {
            if (self) {
                self->m_error = error;
                if (!error.isEmpty()) self->m_historyDirty = true;
                Q_EMIT self->stateChanged();
            }
        });
    }
    if (!m_config->sync()) {
        m_error = tr("Window state could not be saved. Check the state folder's permissions.");
        Q_EMIT stateChanged();
    }
}
