#include "sessionstate.h"
#include <atomic>

#include <KConfigGroup>
#include <QGuiApplication>
#include <QScreen>

#include "dictionary.h"
#include "dictionarybackend.h"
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

void SessionState::setFullText(bool fullText)
{
    if (m_fullText == fullText) {
        return;
    }
    m_fullText = fullText;
    Q_EMIT fullTextChanged();
    if (m_initialized) {
        KConfigGroup session(m_config, QStringLiteral("Session"));
        session.writeEntry("FullText", fullText);
        m_save.start();
    }
}

void SessionState::initialize()
{
    if (m_initialized) {
        return;
    }
    {
        const KConfigGroup session(m_config, QStringLiteral("Session"));
        if (session.readEntry("FullText", false)) {
            Q_EMIT restoreFullText(true);
        }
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
        auto rebind = [this] {
            ++m_epoch;
            m_activity = 0;
            m_bound = false;
            m_restoring = false;
        };
        // A switch, or another folder or disc, keeps the history: one
        // sequence for both dictionaries, each page with its own source. It
        // is not loaded again, which would show its current page anew.
        connect(dictionary, &Dictionary::sourceReopened, this, [rebind] { rebind(); });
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
    if (m_historyLoaded) {
        // Switched dictionaries: the history continues; only the search
        // saved per dictionary follows the active one.
        flush();
        m_identity = m_library->identity();
        m_corpus = m_library->corpusId();
        m_bound = true;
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
    Dictionary *dictionary = Dictionary::instance();
    const std::shared_ptr<const cald::DictionaryBackend> backends[2] = {dictionary->backend(Dictionary::Kind::Cald3),
                                                                        dictionary->backend(Dictionary::Kind::Oed2)};
    const KConfigGroup group(m_config, QStringLiteral("Corpus-") + QString::fromLatin1(m_identity.toHex()));
    const KConfigGroup session(m_config, QStringLiteral("Session"));
    const int position = session.readEntry("HistoryPosition", -1);
    const QString query = group.readEntry("LastQuery", QString());
    const qint64 selectedList = session.readEntry("SelectedList", qint64(-1));
    QPointer<SessionState> self(this);
    m_library->storage().transact([backends](QSqlDatabase &db) -> QVariant {
        // One history for both dictionaries, each page with its own.
        QVariantList entries;
        auto saved = cald::PersonalData::execute(db, QStringLiteral("SELECT h.entry_id, h.sense_id, h.query, h.scroll, h.corpus_id, c.kind, c.identity "
                                                                  "FROM history h JOIN corpus c ON c.id = h.corpus_id ORDER BY h.position LIMIT 20"));
        while (saved.next()) {
            const QString id = saved.value(0).toString();
            const int kind = saved.value(5).toString() == u"oed2" ? int(Dictionary::Kind::Oed2) : int(Dictionary::Kind::Cald3);
            const auto &backend = backends[kind];
            QString title;
            if (backend && QString::fromLatin1(backend->identity()) == saved.value(6).toString() && backend->hasEntry(id)) {
                title = cald::plainText(backend->entryLabel(id)).simplified();
            }
            if (id.startsWith(u"extra/wordbuild/")) title = tr("Word building");
            if (id.startsWith(u"extra/vending/")) title = tr("Verb endings");
            entries.append(QVariantMap{{QStringLiteral("entryId"), id}, {QStringLiteral("senseId"), saved.value(1)},
                                       {QStringLiteral("query"), saved.value(2)}, {QStringLiteral("scroll"), saved.value(3)},
                                       {QStringLiteral("title"), title}, {QStringLiteral("dictionary"), kind},
                                       {QStringLiteral("corpusId"), saved.value(4)}, {QStringLiteral("identity"), saved.value(6).toString().toLatin1()}});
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
            self->restoreOtherReading();
            if (selectedList > 0) {
                self->m_library->selectList(selectedList);
            }
            self->m_applying = false;
        }
        self->m_restoring = false;
        self->m_historyLoaded = error.isEmpty();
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
        KConfigGroup state(m_config, QStringLiteral("Corpus-") + QString::fromLatin1(m_identity.toHex()));
        state.writeEntry("LastQuery", m_query);
        // What each dictionary shows, so a switch after a restart returns to it.
        if (Dictionary *dictionary = Dictionary::instance()) {
            for (const Dictionary::Kind kind : {Dictionary::Kind::Cald3, Dictionary::Kind::Oed2}) {
                const auto backend = dictionary->backend(kind);
                const QVariantMap reading = m_controller->reading(int(kind));
                if (!backend || reading.isEmpty()) {
                    continue;
                }
                KConfigGroup group(m_config, QStringLiteral("Corpus-") + QString::fromLatin1(backend->identity().toHex()));
                group.writeEntry("LastEntry", reading.value(QStringLiteral("entryId")).toString());
                group.writeEntry("LastFocus", reading.value(QStringLiteral("focus")).toString());
                group.writeEntry("LastScroll", reading.value(QStringLiteral("scroll")).toDouble());
                if (kind != dictionary->activeKind()) {
                    group.writeEntry("LastQuery", reading.value(QStringLiteral("query")).toString());
                }
            }
        }
        KConfigGroup session(m_config, QStringLiteral("Session"));
        session.writeEntry("HistoryPosition", history.value(QStringLiteral("position"), -1).toInt());
        session.writeEntry("SelectedList", m_library->selectedList());
        // Each page's corpus row: kept from the saved history, else that of
        // the source it was opened from, else that of its open dictionary
        // when it was opened from that one.
        QVariantList entries;
        Dictionary *dictionary = Dictionary::instance();
        for (const QVariant &value : history.value(QStringLiteral("entries")).toList()) {
            QVariantMap row = value.toMap();
            if (row.value(QStringLiteral("corpusId")).toLongLong() <= 0) {
                const auto kind = Dictionary::Kind(row.value(QStringLiteral("dictionary")).toInt());
                const QByteArray identity = row.value(QStringLiteral("identity")).toByteArray();
                const auto backend = dictionary ? dictionary->backend(kind) : nullptr;
                qint64 corpus = identity.isEmpty() ? 0 : m_library->corpusIdOf(identity);
                if (corpus <= 0 && (identity.isEmpty() || (backend && backend->identity() == identity))) {
                    corpus = m_library->corpusId(kind);
                }
                row.insert(QStringLiteral("corpusId"), corpus);
            }
            if (row.value(QStringLiteral("corpusId")).toLongLong() > 0) {
                entries.append(row);
            }
        }
        m_historyDirty = false;
        QPointer<SessionState> self(this);
        m_library->storage().transact([entries](QSqlDatabase &db) -> QVariant {
            cald::PersonalData::execute(db, QStringLiteral("DELETE FROM history"));
            for (int i = 0; i < entries.size(); ++i) {
                const QVariantMap row = entries.at(i).toMap();
                cald::PersonalData::execute(db, QStringLiteral("INSERT INTO history(position, corpus_id, entry_id, sense_id, query, scroll) VALUES(?, ?, ?, ?, ?, ?)"),
                                           {i, row.value(QStringLiteral("corpusId")), text(row.value(QStringLiteral("entryId"))),
                                            text(row.value(QStringLiteral("senseId"))), text(row.value(QStringLiteral("query"))), row.value(QStringLiteral("scroll"))});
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

void SessionState::restoreOtherReading()
{
    // The inactive dictionary's last page, shown when the user switches to it.
    Dictionary *dictionary = Dictionary::instance();
    if (!dictionary || !m_controller) {
        return;
    }
    const auto other = dictionary->activeKind() == Dictionary::Kind::Oed2 ? Dictionary::Kind::Cald3 : Dictionary::Kind::Oed2;
    const auto backend = dictionary->backend(other);
    if (!backend) {
        return;
    }
    const KConfigGroup group(m_config, QStringLiteral("Corpus-") + QString::fromLatin1(backend->identity().toHex()));
    m_controller->setReading(int(other), {{QStringLiteral("entryId"), group.readEntry("LastEntry", QString())},
                                          {QStringLiteral("focus"), group.readEntry("LastFocus", QString())},
                                          {QStringLiteral("scroll"), group.readEntry("LastScroll", 0.0)},
                                          {QStringLiteral("query"), group.readEntry("LastQuery", QString())}});
}
