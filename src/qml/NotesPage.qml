pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import io.gabriels.cald3.services

Kirigami.Page {
    id: page
    title: PersonalLibrary.noteLabel.length > 0 ? L10n.i18nc("@title", "Note: %1", PersonalLibrary.noteLabel) : L10n.i18nc("@title", "My Notes")
    property bool showingAll: false

    LibraryControl { id: control }
    Preferences { id: preferences }

    function editSelected() {
        control.selectNote(allNotes.currentIndex);
        page.showingAll = false;
    }

    function openSavedEntry() {
        if (page.showingAll)
            control.selectNote(allNotes.currentIndex);
        control.openNoteEntry();
    }

    function confirmDeleteAll() {
        deletePrompt.open();
    }

    header: QQC2.TabBar {
        currentIndex: page.showingAll ? 1 : 0
        QQC2.TabButton {
            text: L10n.i18nc("@title:tab", "Edit Note")
            enabled: PersonalLibrary.noteEntry.length > 0
            onClicked: page.showingAll = false
        }
        QQC2.TabButton {
            text: L10n.i18nc("@title:tab", "All Notes")
            onClicked: page.showingAll = true
        }
    }

    StackLayout {
        anchors.fill: parent
        currentIndex: page.showingAll ? 1 : 0
        ColumnLayout {
            spacing: Kirigami.Units.largeSpacing
            QQC2.Label {
                Layout.fillWidth: true
                text: L10n.i18nc("@label", "Title (optional)")
            }
            QQC2.TextField {
                objectName: "noteTitleField"
                Layout.fillWidth: true
                enabled: PersonalLibrary.noteEntry.length > 0 && !PersonalLibrary.busy
                text: PersonalLibrary.noteTitle
                Accessible.name: L10n.i18nc("@label", "Note title")
                onTextEdited: control.setNoteTitle(text)
            }
            QQC2.ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                QQC2.TextArea {
                    objectName: "noteBodyField"
                    enabled: PersonalLibrary.noteEntry.length > 0 && !PersonalLibrary.busy
                    text: PersonalLibrary.noteBody
                    textFormat: TextEdit.PlainText
                    wrapMode: TextEdit.Wrap
                    font.pointSize: Kirigami.Theme.defaultFont.pointSize * preferences.textScale
                    Accessible.name: L10n.i18nc("@label", "Personal entry note")
                    onTextChanged: control.setNoteBody(text)
                }
            }
        }
        QQC2.ScrollView {
            ListView {
                id: allNotes
                objectName: "allNotes"
                model: PersonalLibrary.notes
                reuseItems: true
                activeFocusOnTab: true
                keyNavigationEnabled: true
                Accessible.name: L10n.i18nc("@label", "All saved notes")
                delegate: QQC2.ItemDelegate {
                    id: savedNote
                    required property int index
                    required property string label
                    required property string dictionaryLabel
                    width: ListView.view.width
                    text: savedNote.dictionaryLabel.length > 0 ? L10n.i18nc("@item note, dictionary", "%1 · %2", savedNote.label, savedNote.dictionaryLabel)
                                                               : savedNote.label
                    contentItem: QQC2.Label {
                        text: savedNote.text
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        verticalAlignment: Text.AlignVCenter
                    }
                    highlighted: ListView.isCurrentItem
                    onClicked: allNotes.currentIndex = savedNote.index
                    onDoubleClicked: {
                        allNotes.currentIndex = savedNote.index;
                        page.editSelected();
                    }
                }
                Keys.onReturnPressed: page.editSelected()
                Kirigami.PlaceholderMessage {
                    anchors.centerIn: parent
                    width: parent.width - Kirigami.Units.gridUnit * 4
                    visible: PersonalLibrary.notes.count === 0
                    icon.name: "document-edit"
                    text: L10n.i18nc("@info", "No saved notes")
                    explanation: L10n.i18nc("@info", "Open a dictionary entry and choose Note for This Entry.")
                }
            }
        }
    }

    Kirigami.PromptDialog {
        id: deletePrompt
        objectName: "deleteAllNotesDialog"
        title: L10n.i18nc("@title:window", "Delete All Notes")
        subtitle: L10n.i18nc("@info", "Permanently delete all notes for this dictionary? Lists and dictionary content are kept.")
        standardButtons: Kirigami.Dialog.NoButton
        customFooterActions: [
            Kirigami.Action {
                objectName: "confirmDeleteAllNotes"
                text: L10n.i18nc("@action:button", "Delete All Notes")
                icon.name: "edit-delete"
                onTriggered: {
                    control.deleteAllNotes();
                    deletePrompt.close();
                }
            },
            Kirigami.Action {
                objectName: "cancelDeleteAllNotes"
                text: L10n.i18nc("@action:button", "Cancel")
                icon.name: "dialog-cancel"
                onTriggered: deletePrompt.close()
            }
        ]
    }
}
