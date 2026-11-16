pragma ComponentBehavior: Bound

import QtQuick
import org.kde.kirigamiaddons.formcard as FormCard
import io.gabriels.cald3.services

FormCard.FormCardPage {
    title: L10n.i18nc("@title", "Appearance and Text")
    objectName: "appearanceSettings"

    Preferences { id: preferences }

    FormCard.FormHeader { title: L10n.i18nc("@title:group", "Appearance") }
    FormCard.FormCard {
        FormCard.FormComboBoxDelegate {
            objectName: "colorSchemeSetting"
            text: L10n.i18nc("@label", "Color scheme")
            model: [L10n.i18nc("@item:inlistbox", "Follow System"), L10n.i18nc("@item:inlistbox", "Light"), L10n.i18nc("@item:inlistbox", "Dark")]
            currentIndex: preferences.colorScheme
            onActivated: (index) => preferences.colorScheme = index
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormComboBoxDelegate {
            objectName: "textSizeSetting"
            text: L10n.i18nc("@label", "Text size")
            description: L10n.i18nc("@info", "Applies to entries, words and search results.")
            model: [L10n.i18nc("@item:inlistbox", "Small"), L10n.i18nc("@item:inlistbox", "Medium"), L10n.i18nc("@item:inlistbox", "Large")]
            currentIndex: preferences.textSize
            onActivated: (index) => preferences.textSize = index
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormSwitchDelegate {
            objectName: "menuBarSetting"
            text: L10n.i18nc("@option:check", "Show menu bar")
            checked: preferences.showMenuBar
            onToggled: preferences.showMenuBar = checked
        }
    }
}
