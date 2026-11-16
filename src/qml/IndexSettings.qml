pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kirigamiaddons.formcard as FormCard
import io.gabriels.cald3.services

FormCard.FormCardPage {
    title: L10n.i18nc("@title", "Search Index")
    objectName: "indexSettings"

    DictionaryControl { id: dictionaryControl }

    FormCard.FormHeader { title: L10n.i18nc("@title:group", "Search Index") }
    FormCard.FormCard {
        FormCard.FormTextDelegate {
            text: L10n.i18nc("@label", "Rebuild the search index")
            description: L10n.i18nc("@info", "You can keep looking up words during a rebuild. Personal lists and notes are kept.")
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormButtonDelegate {
            objectName: "rebuildIndexSetting"
            text: L10n.i18nc("@action:button", "Rebuild Search Index")
            icon.name: "view-refresh"
            enabled: Dictionary.ready && !Dictionary.rebuilding
            onClicked: dictionaryControl.rebuildIndex()
        }
    }
    ColumnLayout {
        Layout.fillWidth: true
        visible: Dictionary.rebuilding
        QQC2.ProgressBar {
            Layout.fillWidth: true
            value: Dictionary.progress
            indeterminate: Dictionary.progressStage.length === 0
            Accessible.name: L10n.i18nc("@label", "Search index progress")
        }
        QQC2.Label {
            Layout.fillWidth: true
            text: Dictionary.progressStage
            wrapMode: Text.WordWrap
        }
        QQC2.Button {
            text: L10n.i18nc("@action:button", "Cancel Rebuild")
            icon.name: "dialog-cancel"
            onClicked: dictionaryControl.cancel()
        }
    }
    Kirigami.InlineMessage {
        Layout.fillWidth: true
        type: Kirigami.MessageType.Error
        visible: Dictionary.errorMessage.length > 0
        text: Dictionary.errorMessage
    }
}
