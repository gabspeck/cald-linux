pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kirigamiaddons.formcard as FormCard
import io.gabriels.cald3.services

// The dictionary sources: a CALD3 folder and an OED2 disc image, mounted disc
// or OED2.DAT. A choice that cannot be used is explained in place, and the
// previous configuration stays.
FormCard.FormCardPage {
    id: page
    title: L10n.i18nc("@title", "Dictionaries")
    objectName: "dictionarySettings"

    DictionaryControl { id: dictionaryControl }
    ShortcutControl { id: shortcutControl }

    readonly property bool busy: Dictionary.rebuilding || Dictionary.state === Dictionary.Preparing

    FormCard.FormHeader { title: L10n.i18nc("@title:group", "Cambridge Advanced Learner’s Dictionary (CALD3)") }
    FormCard.FormCard {
        FormCard.FormTextDelegate {
            objectName: "caldSource"
            text: L10n.i18nc("@label", "Folder")
            description: dictionaryControl.caldSource.length === 0 ? L10n.i18nc("@info", "Not configured")
                : dictionaryControl.caldReachable ? dictionaryControl.caldSource
                : L10n.i18nc("@info", "%1 (cannot be reached)", dictionaryControl.caldSource)
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormButtonDelegate {
            objectName: "chooseDictionarySetting"
            text: L10n.i18nc("@action:button", "Choose CALD3 Folder…")
            icon.name: "document-open-folder"
            enabled: !page.busy
            onClicked: folderDialog.open()
        }
        FormCard.FormButtonDelegate {
            objectName: "removeCald"
            text: L10n.i18nc("@action:button", "Remove CALD3")
            icon.name: "list-remove"
            visible: dictionaryControl.caldSource.length > 0 && dictionaryControl.oedSource.length > 0
            onClicked: dictionaryControl.removeSource(Dictionary.Cald3)
        }
    }
    Kirigami.InlineMessage {
        objectName: "caldError"
        Layout.fillWidth: true
        type: Kirigami.MessageType.Error
        visible: dictionaryControl.caldError.length > 0
        text: dictionaryControl.caldError
    }

    FormCard.FormHeader { title: L10n.i18nc("@title:group", "Oxford English Dictionary, Second Edition (OED2)") }
    FormCard.FormCard {
        FormCard.FormTextDelegate {
            objectName: "oedSource"
            text: L10n.i18nc("@label", "Disc")
            description: dictionaryControl.oedSource.length === 0 ? L10n.i18nc("@info", "Not configured")
                : dictionaryControl.oedReachable ? dictionaryControl.oedSource
                : L10n.i18nc("@info", "%1 (cannot be reached)", dictionaryControl.oedSource)
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormButtonDelegate {
            objectName: "chooseOedImage"
            text: L10n.i18nc("@action:button", "Choose Disc Image or OED2.DAT…")
            icon.name: "media-optical"
            enabled: !page.busy
            onClicked: oedFileDialog.open()
        }
        FormCard.FormButtonDelegate {
            objectName: "chooseOedFolder"
            text: L10n.i18nc("@action:button", "Choose Mounted Disc…")
            icon.name: "document-open-folder"
            enabled: !page.busy
            onClicked: oedFolderDialog.open()
        }
        FormCard.FormButtonDelegate {
            objectName: "removeOed"
            text: L10n.i18nc("@action:button", "Remove OED2")
            icon.name: "list-remove"
            visible: dictionaryControl.oedSource.length > 0 && dictionaryControl.caldSource.length > 0
            onClicked: dictionaryControl.removeSource(Dictionary.Oed2)
        }
    }
    Kirigami.InlineMessage {
        objectName: "oedError"
        Layout.fillWidth: true
        type: Kirigami.MessageType.Error
        visible: dictionaryControl.oedError.length > 0
        text: dictionaryControl.oedError
    }
    Kirigami.InlineMessage {
        Layout.fillWidth: true
        type: Kirigami.MessageType.Error
        visible: Dictionary.errorMessage.length > 0 && dictionaryControl.caldError.length === 0 && dictionaryControl.oedError.length === 0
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
    FileDialog {
        id: oedFileDialog
        title: L10n.i18nc("@title:window", "Choose the OED2 Disc Image or OED2.DAT")
        nameFilters: [L10n.i18nc("@item:inlistbox", "OED2 disc image or data file (*.iso *.ISO *.dat *.DAT)"), L10n.i18nc("@item:inlistbox", "All files (*)")]
        onAccepted: dictionaryControl.openOedUrl(selectedFile)
    }
    FolderDialog {
        id: oedFolderDialog
        title: L10n.i18nc("@title:window", "Choose the Mounted OED2 Disc")
        onAccepted: dictionaryControl.openOedUrl(selectedFolder)
    }
}
