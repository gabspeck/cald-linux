pragma Singleton

import org.kde.ki18n

// A typed translation context: QML calls L10n.i18nc(...) instead of the
// unqualified context-object i18nc(), which the QML compiler cannot compile.
KI18nContext {
    translationDomain: "cald3"
}
