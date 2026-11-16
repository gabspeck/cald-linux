#include "desktopcontrol.h"

#include <KConfigGroup>
#include <KSharedConfig>
#include <KWindowSystem>
#include <QClipboard>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QScreen>
#include <QTimer>

#include "dictionary.h"
#include "entrycontroller.h"

namespace {
EntryController *controller(QQuickWindow *window)
{
    return window ? window->findChild<EntryController *>(QStringLiteral("entryController")) : nullptr;
}
void present(QQuickWindow *window)
{
    if (!window) return;
    if (window->windowState() == Qt::WindowMinimized) window->setWindowState(Qt::WindowNoState);
    window->show();
    KWindowSystem::updateStartupId(window);
    window->raise();
    KWindowSystem::activateWindow(window);
}
}

DesktopControl::~DesktopControl()
{
    if (m_quick) saveGeometry(m_quick, 1);
    if (m_super) saveGeometry(m_super, 2);
    delete m_quick;
    delete m_super;
}

QQuickWindow *DesktopControl::compactWindow(int mode) const
{
    return mode == 1 ? m_quick.data() : mode == 2 ? m_super.data() : nullptr;
}

QQuickWindow *DesktopControl::activeWindow() const
{
    return m_mode == 0 ? m_main : compactWindow(m_mode);
}

void DesktopControl::transfer(QQuickWindow *from, QQuickWindow *to)
{
    auto *source = controller(from);
    auto *target = controller(to);
    if (!source || !target) return;
    target->restoreHistoryState(source->historyState());
    auto *lookup = from->findChild<QObject *>(QStringLiteral("lookupPage"));
    if (lookup) QMetaObject::invokeMethod(to, "restoreLookup", Q_ARG(QString, lookup->property("searchText").toString()),
                                        Q_ARG(QString, source->entryId()));
}

void DesktopControl::saveGeometry(QQuickWindow *window, int mode)
{
    const auto config = KSharedConfig::openStateConfig(QStringLiteral("cald3staterc"));
    KConfigGroup group(config, mode == 1 ? QStringLiteral("QUICKfind") : QStringLiteral("SUPERwrite"));
    group.writeEntry("Size", window->size());
    group.writeEntry("Position", window->position());
    config->sync();
}

void DesktopControl::restoreGeometry(QQuickWindow *window, int mode)
{
    const KConfigGroup group(KSharedConfig::openStateConfig(QStringLiteral("cald3staterc")),
                             mode == 1 ? QStringLiteral("QUICKfind") : QStringLiteral("SUPERwrite"));
    const QRect available = window->screen()->availableGeometry();
    const QSize size = group.readEntry("Size", mode == 1 ? QSize(328, 520) : QSize(488, 520));
    window->resize(size.expandedTo(window->minimumSize()).boundedTo(available.size()));
    const QPoint point = group.readEntry("Position", available.center() - QPoint(window->width() / 2, window->height() / 2));
    window->setPosition(QPoint(qBound(available.left(), point.x(), available.right() - window->width() + 1),
                               qBound(available.top(), point.y(), available.bottom() - window->height() + 1)));
}

void DesktopControl::showMode(int mode)
{
    if (!m_main || mode < 0 || mode > 2) return;
    if (mode == 0) { returnToMain(); return; }
    auto *previous = activeWindow();
    auto *window = compactWindow(mode);
    if (!window) {
        QQmlComponent component(qmlEngine(m_main), QStringLiteral("io.gabriels.cald3"), QStringLiteral("CompactWindow"));
        window = qobject_cast<QQuickWindow *>(component.createWithInitialProperties({
            {QStringLiteral("desktop"), QVariant::fromValue(this)}, {QStringLiteral("mode"), mode}}));
        if (!window) {
            m_error = component.errorString();
            Q_EMIT errorChanged();
            return;
        }
        QQmlEngine::setObjectOwnership(window, QQmlEngine::CppOwnership);
        if (mode == 1) m_quick = window; else m_super = window;
        auto options = controller(window)->options();
        options.mode = mode == 1 ? cald::EntryOptions::Mode::QuickFind : cald::EntryOptions::Mode::SuperWrite;
        controller(window)->setOptions(options);
        restoreGeometry(window, mode);
    }
    if (previous != window) {
        transfer(previous, window);
        if (m_mode > 0) saveGeometry(previous, m_mode);
        m_mode = mode;
        present(window); // keep a visible top-level window throughout the switch
        previous->hide();
    } else present(window);
}

void DesktopControl::returnToMain()
{
    if (!m_main) return;
    if (m_mode > 0) {
        auto *previous = activeWindow();
        transfer(previous, m_main);
        saveGeometry(previous, m_mode);
        m_mode = 0;
        QMetaObject::invokeMethod(m_main, "closePages");
        present(m_main);
        previous->hide();
    } else present(m_main);
}

void DesktopControl::showReference(const QString &reference)
{
    returnToMain();
    if (reference == u"study") QMetaObject::invokeMethod(m_main, "showStudy", Q_ARG(int, -1), Q_ARG(int, -1));
    else if (reference == u"smart") QMetaObject::invokeMethod(m_main, "showThesaurus", Q_ARG(QString, QString()), Q_ARG(QStringList, QStringList()));
    else QMetaObject::invokeMethod(m_main, "showHelp", Q_ARG(QString, reference));
}

void DesktopControl::lookupWhenReady(QQuickWindow *window, const QString &text)
{
    const quint64 request = ++m_request;
    QPointer<QQuickWindow> target(window);
    auto *dictionary = Dictionary::instance();
    const auto run = [this, target, text, request] {
        if (target && request == m_request) QMetaObject::invokeMethod(target, "lookUp", Q_ARG(QString, text));
    };
    if (dictionary && dictionary->isReady()) run();
    else if (dictionary) {
        auto connection = std::make_shared<QMetaObject::Connection>();
        *connection = connect(dictionary, &Dictionary::readyChanged, this, [dictionary, run, connection] {
            if (dictionary->isReady()) { QObject::disconnect(*connection); run(); }
        });
    }
}

void DesktopControl::activate(const QString &text, bool clipboard, bool quickfind)
{
    if (quickfind) showMode(1); else present(activeWindow());
    // Reading is deliberately deferred until after activation, which also lets
    // Wayland compositors grant clipboard access to the focused application.
    const auto lookup = [this, text, clipboard] {
        if (!clipboard && text.isNull()) return;
        const QString query = (clipboard ? QGuiApplication::clipboard()->text() : text).simplified();
        if (query.isEmpty() || query.size() > 256) {
            ++m_request;
            m_error = tr("Enter or copy a word or phrase of at most 256 characters.");
            Q_EMIT errorChanged();
            return;
        }
        m_error.clear();
        Q_EMIT errorChanged();
        QMetaObject::invokeMethod(m_main, "closePages");
        lookupWhenReady(activeWindow(), query);
    };
    if (clipboard) QTimer::singleShot(0, this, lookup);
    else lookup();
}

void DesktopControl::shortcutActivated(const QString &activationToken)
{
    if (!activationToken.isEmpty()) KWindowSystem::setCurrentXdgActivationToken(activationToken);
    activate({}, true, true);
}
