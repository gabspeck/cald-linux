pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import io.gabriels.cald3.services

// A dictionary entry or supplement page.
Kirigami.Page {
    id: page

    readonly property alias entryController: controller
    readonly property alias entryView: entryViewItem
    readonly property alias entryFlickable: flick
    readonly property string entryId: controller.entryId
    signal notesRequested(string entryId, string senseId)
    // The dictionary settings, offered when an item's source is missing.
    signal dictionarySettingsRequested()

    title: controller.title.length > 0 ? controller.title : L10n.i18nc("@title", "Entry")
    padding: 0

    header: ColumnLayout {
        spacing: 0
        Kirigami.InlineMessage {
            objectName: "entryNoteIndicator"
            Layout.fillWidth: true
            visible: controller.entryId.length > 0 && PersonalLibrary.notedEntries.indexOf(controller.entryId) >= 0
            type: Kirigami.MessageType.Information
            text: L10n.i18nc("@info", "Notes are saved for this entry.")
            actions: [
                Kirigami.Action {
                    text: L10n.i18nc("@action", "View Notes")
                    icon.name: "document-edit"
                    enabled: PersonalLibrary.available && !PersonalLibrary.busy
                    onTriggered: page.notesRequested(controller.entryId, controller.focusId)
                }
            ]
        }
        // An entry that could not open, such as an item whose dictionary is
        // missing; the current entry stays.
        Kirigami.InlineMessage {
            objectName: "entryError"
            Layout.fillWidth: true
            visible: controller.errorMessage.length > 0
            type: Kirigami.MessageType.Error
            text: controller.errorMessage
            actions: [
                Kirigami.Action {
                    objectName: "openDictionarySettings"
                    text: L10n.i18nc("@action", "Dictionary Settings")
                    icon.name: "configure"
                    visible: controller.sourceMissing
                    onTriggered: page.dictionarySettingsRequested()
                }
            ]
        }
        // Missing recordings and audio device failures; reading goes on.
        Kirigami.InlineMessage {
            objectName: "audioMessage"
            Layout.fillWidth: true
            visible: AudioPlayer.errorMessage.length > 0
            type: Kirigami.MessageType.Warning
            showCloseButton: true
            text: AudioPlayer.errorMessage
            onVisibleChanged: if (!visible) audioControl.clearError()
        }
    }

    // Opens an entry found from `query` (the search text, kept in the history).
    // Opens an entry of `dictionary` (Dictionary.Kind), switching to it when
    // it is not active; false when that dictionary cannot be reached.
    function openIn(dictionary: int, entryId: string, focus: string): bool {
        return controller.openIn(dictionary, entryId, focus, -1);
    }

    // A search result; `terms` are the words of a full-text query, highlighted.
    function openResult(entryId: string, focus: string, context: string, highlight: string, query: string, terms: list<string>) {
        controller.query = query;
        controller.open(entryId, focus, context, highlight, -1, terms);
    }

    function open(entryId: string, focus: string, context: string, highlight: string, query: string) {
        controller.query = query;
        controller.open(entryId, focus, context, highlight, -1);
    }

    function prefetchLookup(text: string) {
        controller.prefetchLookup(text);
    }

    function focusEntry() {
        entryViewItem.forceActiveFocus(Qt.TabFocusReason);
    }

    function entryHasFocus(): bool {
        return entryViewItem.activeFocus;
    }

    function selectedText(): string {
        return entryViewItem.selectedText();
    }

    function pageText(): string {
        return controller.pageText();
    }

    function goBack() {
        controller.back();
    }

    function goForward() {
        controller.forward();
    }

    // The original's three text sizes: Small, Medium, Large.
    Preferences {
        id: preferences
    }

    // step 1 larger, -1 smaller, 0 normal.
    function stepTextSize(step: int) {
        preferences.textSize = step === 0 ? 1 : Math.max(0, Math.min(2, preferences.textSize + step));
    }

    actions: [
        Kirigami.Action {
            icon.name: "go-previous"
            text: L10n.i18nc("@action", "Back")
            tooltip: L10n.i18nc("@info:tooltip", "Go back to the previous page")
            displayHint: Kirigami.DisplayHint.IconOnly
            enabled: controller.canGoBack
            onTriggered: controller.back()
        },
        Kirigami.Action {
            icon.name: "go-next"
            text: L10n.i18nc("@action", "Forward")
            tooltip: L10n.i18nc("@info:tooltip", "Go forward to the next page")
            displayHint: Kirigami.DisplayHint.IconOnly
            enabled: controller.canGoForward
            onTriggered: controller.forward()
        },
        Kirigami.Action {
            icon.name: "view-history"
            text: L10n.i18nc("@action", "History")
            tooltip: L10n.i18nc("@info:tooltip", "Return to a page you opened before")
            displayHint: Kirigami.DisplayHint.IconOnly
            enabled: controller.historyTitles.length > 1
            onTriggered: historyMenu.popup()
        }
    ]

    // The history menu: one item per page, the current one checked.
    QQC2.Menu {
        id: historyMenu
        objectName: "historyMenu"
        Repeater {
            model: controller.historyTitles
            delegate: QQC2.MenuItem {
                id: historyItem
                required property int index
                required property string modelData
                text: historyItem.modelData
                checkable: true
                checked: historyItem.index === controller.historyIndex
                onTriggered: controller.goTo(historyItem.index)
            }
        }
    }

    QQC2.ScrollView {
        anchors.fill: parent
        Flickable {
            id: flick
            contentWidth: width
            contentHeight: entryViewItem.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            EntryView {
                id: entryViewItem
                objectName: "entryView"
                width: flick.width
                height: implicitHeight
                viewportTop: flick.contentY
                viewportHeight: flick.height
                textColor: Kirigami.Theme.textColor
                contextColor: Qt.tint(Kirigami.Theme.backgroundColor, Qt.alpha(Kirigami.Theme.positiveTextColor, 0.12))
                focusColor: Kirigami.Theme.focusColor
                selectionColor: Kirigami.Theme.highlightColor
                selectedTextColor: Kirigami.Theme.highlightedTextColor
                Accessible.name: L10n.i18nc("@label", "Dictionary entry")
                onEnsureVisible: (rect) => {
                    if (rect.y < flick.contentY)
                        flick.contentY = Math.max(0, rect.y - Kirigami.Units.gridUnit);
                    else if (rect.y + rect.height > flick.contentY + flick.height)
                        flick.contentY = rect.y + rect.height - flick.height + Kirigami.Units.gridUnit;
                }
            }
        }
    }

    AudioControl {
        id: audioControl
    }

    EntryController {
        id: controller
        objectName: "entryController"
        view: entryViewItem
        flickable: flick
        textColor: Kirigami.Theme.textColor
        mutedColor: Kirigami.Theme.disabledTextColor
        accentColor: Kirigami.Theme.neutralTextColor
        linkColor: Kirigami.Theme.linkColor
        font: Kirigami.Theme.defaultFont
        onNavigated: audioControl.autoplay(controller)
    }

    Kirigami.PlaceholderMessage {
        anchors.centerIn: parent
        width: parent.width - Kirigami.Units.gridUnit * 4
        visible: entryViewItem.entryId.length === 0 && !controller.loading
        icon.name: "accessories-dictionary"
        text: L10n.i18nc("@info", "Words open worlds")
        explanation: L10n.i18nc("@info", "Search the dictionary, or choose a word from the alphabetical list.")
    }
}
