pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kirigamiaddons.formcard as FormCard
import io.gabriels.cald3.services

FormCard.FormCardPage {
    title: L10n.i18nc("@title", "Dictionary Folder")
    objectName: "dictionarySettings"

    DictionaryControl { id: dictionaryControl }
    Preferences { id: preferences }
    ShortcutControl { id: shortcutControl }

    FormCard.FormHeader { title: L10n.i18nc("@title:group", "Dictionary") }
    FormCard.FormCard {
        FormCard.FormTextDelegate {
            text: L10n.i18nc("@label", "Current folder")
            description: preferences.corpusFolder.length > 0 ? preferences.corpusFolder : L10n.i18nc("@info", "No dictionary folder selected")
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormButtonDelegate {
            objectName: "chooseDictionarySetting"
            text: L10n.i18nc("@action:button", "Choose Dictionary Folder…")
            icon.name: "document-open-folder"
            enabled: !Dictionary.rebuilding && Dictionary.state !== Dictionary.Preparing
            onClicked: folderDialog.open()
        }
    }
    Kirigami.InlineMessage {
        Layout.fillWidth: true
        type: Kirigami.MessageType.Error
        visible: Dictionary.errorMessage.length > 0
        text: Dictionary.errorMessage
    }
    FormCard.FormHeader { title: L10n.i18nc("@title:group", "Desktop Lookup") }
    FormCard.FormCard {
        FormCard.FormSwitchDelegate {
            objectName: "globalShortcutSetting"
            text: L10n.i18nc("@option:check", "Global shortcut for clipboard lookup")
            description: shortcutControl.description.length > 0 ? shortcutControl.description
                : L10n.i18nc("@info", "Bind ‘cald --clipboard --quickfind’ in your desktop’s keyboard settings, or enable portal registration here.")
            checked: shortcutControl.enabled
            onToggled: shortcutControl.enabled = checked
        }
        FormCard.FormButtonDelegate {
            text: L10n.i18nc("@action:button", "Retry Shortcut Registration")
            visible: shortcutControl.enabled && shortcutControl.state !== "registered" && shortcutControl.state !== "registering"
            onClicked: shortcutControl.retry()
        }
    }
    FolderDialog {
        id: folderDialog
        title: L10n.i18nc("@title:window", "Choose the CALD3 Folder")
        onAccepted: dictionaryControl.openCorpusUrl(selectedFolder)
    }
}
