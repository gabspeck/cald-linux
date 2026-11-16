pragma ComponentBehavior: Bound

import QtQuick
import org.kde.kirigamiaddons.formcard as FormCard
import io.gabriels.cald3.services

FormCard.FormCardPage {
    title: L10n.i18nc("@title", "Audio")
    objectName: "audioSettings"

    Preferences { id: preferences }

    FormCard.FormHeader { title: L10n.i18nc("@title:group", "Pronunciation") }
    FormCard.FormCard {
        FormCard.FormComboBoxDelegate {
            objectName: "autoplaySetting"
            text: L10n.i18nc("@label", "Autoplay pronunciation")
            description: L10n.i18nc("@info", "Play when an entry opens.")
            model: [L10n.i18nc("@item:inlistbox", "Off"), L10n.i18nc("@item:inlistbox", "UK"), L10n.i18nc("@item:inlistbox", "US")]
            currentIndex: preferences.autoplay
            onActivated: (index) => preferences.autoplay = index
        }
    }
}
