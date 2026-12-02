#include "application.h"

#include <QFileInfo>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QtQml/QQmlExtensionPlugin>
#include <QtWebEngineQuick/qtwebenginequickglobal.h>

#include <KAboutData>
#include <KLocalizedString>

#include "audioplayer.h"
#include "cald3settings.h"
#include "corpuslocation.h"
#include "corpusimageprovider.h"
#include "dictionary.h"
#include "oed2source.h"
#include "webcontent.h"
#include "entryview.h"
#include "preferences.h"
#include "cald3config.h"
#include "cald3settings.h"

#include <KColorSchemeManager>
#include <KColorSchemeModel>
#include <kcolorscheme_version.h>
#include <QStyleHints>
#include <QTimer>

Q_IMPORT_QML_PLUGIN(io_gabriels_cald3Plugin)
Q_IMPORT_QML_PLUGIN(io_gabriels_cald3_servicesPlugin)

namespace cald::app {

namespace {

// Kirigami's menu button (its HandleButton) only has a tooltip, so screen
// readers announced an unnamed button. It gets the tooltip text as its name.
// The button's Accessible attached object is a child of the button; setting
// its property directly needs no QML context, which an item being destroyed
// with its page no longer has.
void nameMenuButtons(QQuickWindow *window)
{
    for (QQuickItem *item : window->findChildren<QQuickItem *>()) {
        if (!QByteArrayView(item->metaObject()->className()).startsWith("HandleButton")) continue;
        for (QObject *child : item->children()) {
            if (qstrcmp(child->metaObject()->className(), "QQuickAccessibleAttached") != 0
                || !child->property("name").toString().isEmpty()) continue;
            const QObject *action = item->property("action").value<QObject *>();
            const QString tip = action ? action->property("tooltip").toString() : QString();
            child->setProperty("name", tip.isEmpty() ? i18nc("@action:button", "Open menu") : tip);
        }
    }
}

bool hasQmlModule(const QQmlEngine &engine, const QString &relativePath)
{
    const auto paths = engine.importPathList();
    return std::any_of(paths.begin(), paths.end(), [&](const QString &path) {
        return QFileInfo::exists(path + u'/' + relativePath + u"/qmldir");
    });
}

}

void initializeBeforeApplication()
{
    // Sets up context sharing only; no web engine process starts here.
    WebContent::registerScheme();
    QtWebEngineQuick::initialize();
    // Pronunciations are small MP3 clips and recordings are WAV: hardware
    // video decoders are never used, and probing them (VA-API, Vulkan) when
    // the FFmpeg media backend starts costs about 100 ms on the interface
    // thread. A list with no device names disables the probing.
    for (const char *variable : {"QT_FFMPEG_DECODING_HW_DEVICE_TYPES", "QT_FFMPEG_ENCODING_HW_DEVICE_TYPES"}) {
        if (!qEnvironmentVariableIsSet(variable)) {
            qputenv(variable, ",");
        }
    }
}

namespace {

// Light, dark or the desktop's choice, from the Appearance setting. Kirigami's
// desktop style takes its colors from the KDE color scheme, so the Breeze
// scheme is activated; the style hint covers other platform themes.
void activateScheme(KColorSchemeManager *manager, const QString &id)
{
#if KCOLORSCHEME_VERSION >= QT_VERSION_CHECK(6, 19, 0)
    manager->activateSchemeId(id);
#else
    // Older Frameworks select schemes by model index. Match the file name
    // so that translated scheme names work too.
    auto *model = manager->model();
    for (int row = 0; !id.isEmpty() && row < model->rowCount(); ++row) {
        const QModelIndex index = model->index(row, 0);
        if (QFileInfo(index.data(KColorSchemeModel::PathRole).toString()).completeBaseName() == id) {
            manager->activateScheme(index);
            return;
        }
    }
    manager->activateScheme(QModelIndex());
#endif
}

void applyColorScheme()
{
    static int appliedScheme = -1;
    if (appliedScheme == Settings::colorScheme()) {
        return;
    }
    appliedScheme = Settings::colorScheme();
    KColorSchemeManager *manager = KColorSchemeManager::instance();
    manager->setAutosaveChanges(false); // the setting is in cald3rc already
    switch (Settings::colorScheme()) {
    case Settings::EnumColorScheme::Light:
        activateScheme(manager, QStringLiteral("BreezeLight"));
        QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Light);
        break;
    case Settings::EnumColorScheme::Dark:
        activateScheme(manager, QStringLiteral("BreezeDark"));
        QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Dark);
        break;
    default:
        activateScheme(manager, QString());
        QGuiApplication::styleHints()->unsetColorScheme();
    }
}

}

void applyIconTheme()
{
    QIcon::setFallbackThemeName(QStringLiteral("breeze"));
    const QString theme = QIcon::themeName();
    if (theme.isEmpty() || theme == u"hicolor") {
        QIcon::setThemeName(QStringLiteral("breeze"));
    }
}

void setupIdentity(Application &app)
{
    app.setApplicationName(QStringLiteral("cald3"));
    app.setApplicationVersion(QStringLiteral(CALD3_VERSION_STRING));
    app.setDesktopFileName(QStringLiteral(CALD3_APP_ID));
    QStringList id = QStringLiteral(CALD3_APP_ID).split(u'.');
    id.removeLast();
    std::reverse(id.begin(), id.end());
    app.setOrganizationDomain(id.join(u'.'));
}

void setupApplication(Application &app)
{
#ifdef NDEBUG
    app.setWatchdogEnabled(false);
#else
    Q_UNUSED(app)
#endif
    KLocalizedString::setApplicationDomain("cald3");
    KAboutData about(QStringLiteral("cald3"),
                     i18nc("@title", "Cambridge Advanced Learner’s Dictionary"),
                     QStringLiteral(CALD3_VERSION_STRING),
                     i18nc("@info", "Offline Cambridge Advanced Learner’s Dictionary, third edition"),
                     KAboutLicense::Unknown,
                     i18nc("@info", "Dictionary content © Cambridge University Press 2008"));
    about.setDesktopFileName(QStringLiteral(CALD3_APP_ID));
    about.setOtherText(i18nc("@info", "The Cambridge Advanced Learner’s Dictionary, third edition, and its learning materials are © Cambridge "
                                      "University Press 2008 and are read from your own copy of the original distribution. This application "
                                      "contains none of that content. See Help for the editorial and software acknowledgements of the original."));
    KAboutData::setApplicationData(about);
    // KDBusService derives its unique name from this domain and cald3. Keep
    // organizationName empty so the established config/data paths stay flat.
    setupIdentity(app);
    applyIconTheme();
    applyColorScheme();
    QObject::connect(Settings::self(), &KCoreConfigSkeleton::configChanged, &app, applyColorScheme);
    QApplication::setWindowIcon(QIcon::fromTheme(QStringLiteral(CALD3_APP_ID), QIcon::fromTheme(QStringLiteral("accessories-dictionary"))));
}

QQuickWindow *loadMainWindow(QQmlApplicationEngine &engine)
{
    // The desktop style follows the Plasma theme; without it Qt's default
    // style is used, so other desktops still work.
    static bool styleChosen = false;
    if (!styleChosen && qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE") && hasQmlModule(engine, QStringLiteral("org/kde/desktop"))) {
        QQuickStyle::setStyle(QStringLiteral("org.kde.desktop"));
    }
    styleChosen = true;
    // Pictures and thumbnails, decoded off the interface thread.
    engine.addImageProvider(QStringLiteral("corpus"), new CorpusImageProvider);
    engine.loadFromModule("io.gabriels.cald3", "Main");
    const auto roots = engine.rootObjects();
    auto *window = roots.isEmpty() ? nullptr : qobject_cast<QQuickWindow *>(roots.constFirst());
    if (window) {
        // The audio backend and the entry icons are prepared after the first
        // frame, so they add nothing to launch and are ready before the
        // first entry or pronunciation.
        auto *player = AudioPlayer::create(nullptr, nullptr);
        auto connection = std::make_shared<QMetaObject::Connection>();
        *connection = QObject::connect(window, &QQuickWindow::frameSwapped, player, [player, window, connection] {
            QObject::disconnect(*connection);
            QFont font = QGuiApplication::font();
            const qreal scale = Preferences::scaleFor(Settings::textSize());
            if (scale != 1.0) {
                font.setPointSizeF((font.pointSizeF() > 0 ? font.pointSizeF() : 10) * scale); // as EntryController::style()
            }
            const qreal ratio = window->effectiveDevicePixelRatio();
            QMetaObject::invokeMethod(player, [font, ratio] { EntryView::preloadIcons(font, ratio); }, Qt::QueuedConnection);
            // Later, so a word typed right after launch does not wait for
            // it; a pronunciation played before then starts the player.
            QTimer::singleShot(1000, player, &AudioPlayer::warmUp);
        });
        // Kirigami's page row binds Back and Forward to moving between its
        // columns; here those keys go through the reading history instead
        // (the entry page's actions). Two shortcuts on one key would cancel
        // each other out. The toolbar's back arrow still returns to the list
        // in one-column mode.
        if (QObject *pageStack = window->property("pageStack").value<QObject *>()) {
            for (QObject *shortcut : pageStack->findChildren<QObject *>()) {
                if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") != 0) {
                    continue;
                }
                const QVariantList sequences = shortcut->property("sequences").toList();
                for (const QVariant &sequence : sequences) {
                    const int key = sequence.toInt();
                    if (key == QKeySequence::Back || key == QKeySequence::Forward) {
                        shortcut->setProperty("enabled", false);
                    }
                }
            }
        }
        // Page headers, and with them menu buttons, appear as pages are
        // shown, so the buttons are checked a moment after frames change.
        auto *naming = new QTimer(window);
        naming->setSingleShot(true);
        naming->setInterval(250);
        QObject::connect(naming, &QTimer::timeout, window, [window] { nameMenuButtons(window); });
        QObject::connect(window, &QQuickWindow::afterAnimating, naming, [naming] {
            if (!naming->isActive()) naming->start();
        });
    }
    return window;
}

void openDictionaries(Dictionary &dictionary, const QString &corpusOption, const QString &oedOption)
{
    using Kind = Dictionary::Kind;
    const CorpusDiscovery cald = discoverCorpus(corpusOption, Settings::corpusFolder());
    const Oed2Discovery oed = discoverOed2(oedOption, Settings::oedSource());
    const bool haveCald = !cald.root.isEmpty();
    const bool haveOed = oed.source != Oed2Discovery::Source::None && oed.problem.isEmpty();
    const bool oedAsked = oed.source == Oed2Discovery::Source::Explicit || oed.source == Oed2Discovery::Source::Environment;
    const bool caldAsked = cald.source == CorpusDiscovery::Source::Explicit || cald.source == CorpusDiscovery::Source::Environment;
    Kind wanted = oedAsked ? Kind::Oed2 : caldAsked ? Kind::Cald3 : Settings::activeDictionary() == Settings::EnumActiveDictionary::Oed2 ? Kind::Oed2 : Kind::Cald3;
    QString notice;
    if (!oed.problem.isEmpty() && (oedAsked || !Settings::oedSource().isEmpty())) {
        notice = oed.problem;
    }
    // The dictionary that was active cannot be reached (an unmounted disc, a
    // moved folder): the other opens, and a passive message says so.
    if (wanted == Kind::Oed2 && !haveOed && haveCald) {
        wanted = Kind::Cald3;
        if (notice.isEmpty() && !Settings::oedSource().isEmpty()) {
            notice = QStringLiteral("The OED2 source %1 could not be reached, so CALD3 is open.").arg(Settings::oedSource());
        }
    } else if (wanted == Kind::Cald3 && !haveCald && haveOed) {
        wanted = Kind::Oed2;
        if (!Settings::corpusFolder().isEmpty()) {
            notice = QStringLiteral("The CALD3 folder %1 could not be reached, so OED2 is open.").arg(Settings::corpusFolder());
        }
    }
    if (haveCald) {
        dictionary.openCorpus(cald.root, wanted == Kind::Cald3);
    }
    if (haveOed) {
        dictionary.openOed(oed.location.path, wanted == Kind::Oed2);
    }
    dictionary.setNotice(notice);
}

}
