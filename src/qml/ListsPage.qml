pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import io.gabriels.cald3.services

Kirigami.Page {
    id: page
    title: L10n.i18nc("@title", "My Lists")

    property int editing: 0 // 1 create, 2 rename
    property alias deleteDialog: deletePrompt

    LibraryControl { id: control }
    Preferences { id: preferences }

    function beginEdit(mode: int) {
        page.editing = mode;
        nameField.text = mode === 2 ? PersonalLibrary.selectedName : "";
        nameField.forceActiveFocus();
        nameField.selectAll();
    }

    function saveName() {
        if (page.editing === 1)
            control.createList(nameField.text);
        else
            control.renameList(nameField.text);
        if (PersonalLibrary.busy)
            page.editing = 0;
    }

    function confirmDelete() {
        deletePrompt.open();
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Kirigami.Units.largeSpacing

        QQC2.ComboBox {
            id: chooser
            objectName: "personalListChooser"
            Layout.fillWidth: true
            model: PersonalLibrary.lists
            textRole: "name"
            valueRole: "rowId"
            currentIndex: PersonalLibrary.lists.count > 0 ? control.listIndex(PersonalLibrary.selectedList) : -1
            enabled: !PersonalLibrary.busy
            Accessible.name: L10n.i18nc("@label", "Vocabulary list")
            // Keep the style's text input: desktop mobile-selection handles
            // depend on its cursor API, and the native label is plain text.
            delegate: QQC2.ItemDelegate {
                id: choice
                required property int index
                required property string name
                width: chooser.width
                text: choice.name
                highlighted: chooser.highlightedIndex === choice.index
                contentItem: QQC2.Label {
                    text: choice.name
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    verticalAlignment: Text.AlignVCenter
                }
            }
            onActivated: (index) => control.selectListAt(index)
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: page.editing !== 0
            QQC2.Label {
                text: page.editing === 1 ? L10n.i18nc("@title", "New List") : L10n.i18nc("@title", "Rename List")
            }
            QQC2.TextField {
                id: nameField
                objectName: "personalListName"
                Layout.fillWidth: true
                maximumLength: 100
                Accessible.name: L10n.i18nc("@label", "List name")
                onAccepted: page.saveName()
            }
            RowLayout {
                QQC2.Button {
                    objectName: "saveListName"
                    text: L10n.i18nc("@action:button", "Save")
                    icon.name: "document-save"
                    enabled: nameField.text.trim().length > 0 && !PersonalLibrary.busy
                    onClicked: page.saveName()
                }
                QQC2.Button {
                    text: L10n.i18nc("@action:button", "Cancel")
                    icon.name: "dialog-cancel"
                    onClicked: page.editing = 0
                }
            }
        }

        QQC2.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            ListView {
                id: entries
                objectName: "personalListEntries"
                model: PersonalLibrary.entries
                reuseItems: true
                activeFocusOnTab: true
                keyNavigationEnabled: true
                currentIndex: PersonalLibrary.selectedRow
                onCurrentIndexChanged: control.setSelectedRow(currentIndex)
                Accessible.name: L10n.i18nc("@label", "Saved dictionary entries")
                delegate: QQC2.ItemDelegate {
                    id: savedEntry
                    required property int index
                    required property string label
                    // The dictionary the entry was saved from ("CALD3", "OED2").
                    required property string dictionaryLabel
                    width: ListView.view.width
                    height: Math.ceil(Kirigami.Units.gridUnit * 2.5 * preferences.textScale)
                    font.pointSize: Kirigami.Theme.defaultFont.pointSize * preferences.textScale
                    text: savedEntry.dictionaryLabel.length > 0 ? L10n.i18nc("@item entry, dictionary", "%1 · %2", savedEntry.label, savedEntry.dictionaryLabel)
                                                                : savedEntry.label
                    highlighted: ListView.isCurrentItem
                    onClicked: control.setSelectedRow(savedEntry.index)
                    onDoubleClicked: {
                        control.setSelectedRow(savedEntry.index);
                        control.openEntry();
                    }
                }
                Keys.onReturnPressed: control.openEntry()
            }
        }
    }

    Kirigami.PlaceholderMessage {
        anchors.centerIn: parent
        width: parent.width - Kirigami.Units.gridUnit * 4
        visible: PersonalLibrary.entries.count === 0 && !PersonalLibrary.busy && page.editing === 0
        icon.name: "view-list-text"
        text: PersonalLibrary.lists.count === 0 ? L10n.i18nc("@info", "Create a vocabulary list") : L10n.i18nc("@info", "This list is empty")
        explanation: L10n.i18nc("@info", "Choose New List, then open a dictionary entry and add it to the list.")
    }

    Kirigami.PromptDialog {
        id: deletePrompt
        objectName: "deletePersonalList"
        title: L10n.i18nc("@title:window", "Delete List")
        subtitle: L10n.i18nc("@info", "Delete “%1” and its saved entries? Dictionary content and notes are kept.", PersonalLibrary.selectedName)
        mainItem: QQC2.Label {
            text: deletePrompt.subtitle
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            width: Math.max(0, deletePrompt.width - Kirigami.Units.largeSpacing * 4)
        }
        standardButtons: Kirigami.Dialog.NoButton
        customFooterActions: [
            Kirigami.Action {
                objectName: "confirmDeletePersonalList"
                text: L10n.i18nc("@action:button", "Delete List")
                icon.name: "edit-delete"
                onTriggered: {
                    control.deleteList();
                    deletePrompt.close();
                }
            },
            Kirigami.Action {
                objectName: "cancelDeletePersonalList"
                text: L10n.i18nc("@action:button", "Cancel")
                icon.name: "dialog-cancel"
                onTriggered: deletePrompt.close()
            }
        ]
    }
}
