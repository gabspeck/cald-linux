pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import io.gabriels.cald3.services

QQC2.ApplicationWindow {
    id: root
    required property DesktopControl desktop
    required property int mode
    objectName: mode === 1 ? "quickFindWindow" : "superWriteWindow"
    title: mode === 1 ? L10n.i18nc("@title:window", "QUICKfind — CALD3") : L10n.i18nc("@title:window", "SUPERwrite — CALD3")
    minimumWidth: 300
    minimumHeight: 340
    flags: Qt.Window | Qt.WindowStaysOnTopHint
    color: Kirigami.Theme.backgroundColor
    onClosing: (close) => {
        close.accepted = false;
        desktopActions.returnToMain(root.desktop);
    }

    DictionaryControl { id: dictionaryControl }
    DesktopActions { id: desktopActions }
    OutputControl { id: output; objectName: "outputControl" }

    function lookUp(text: string) {
        lookup.searchText = text;
        lookup.search(false);
    }
    function restoreLookup(query: string, entryId: string) {
        lookup.restore(query, entryId);
    }

    header: QQC2.ToolBar {
        RowLayout {
            anchors.fill: parent
            QQC2.ToolButton {
                objectName: "mainDictionary"
                text: L10n.i18nc("@action", "Main Dictionary")
                icon.name: "go-home"
                onClicked: desktopActions.returnToMain(root.desktop)
            }
            Item { Layout.fillWidth: true }
            QQC2.ToolButton {
                objectName: "compactClipboard"
                text: L10n.i18nc("@action", "Clipboard")
                icon.name: "edit-paste"
                onClicked: desktopActions.lookupClipboard(root.desktop)
            }
            QQC2.ToolButton {
                text: L10n.i18nc("@action", "More")
                icon.name: "application-menu"
                onClicked: menu.popup()
                QQC2.Menu {
                    id: menu
                    QQC2.MenuItem {
                        text: L10n.i18nc("@action", "Copy Selection")
                        enabled: entry.entryView.hasSelection
                        onTriggered: output.copySelection(entry.entryView)
                    }
                    QQC2.MenuItem {
                        text: L10n.i18nc("@action", "Copy Entry")
                        enabled: entry.entryId.length > 0
                        onTriggered: output.copyEntry(entry.entryController)
                    }
                    QQC2.MenuItem {
                        text: L10n.i18nc("@action", "Copy Results")
                        enabled: lookup.results.count > 0
                        onTriggered: output.copyResults(lookup.results, -1)
                    }
                    QQC2.MenuItem {
                        objectName: "compactPrintSelection"
                        text: L10n.i18nc("@action", "Print Selection…")
                        enabled: entry.entryView.hasSelection
                        onTriggered: output.printSelection(entry.entryView, entry.entryController.title)
                    }
                    QQC2.MenuItem {
                        objectName: "compactPrintEntry"
                        text: L10n.i18nc("@action", "Print Entry…")
                        enabled: entry.entryId.length > 0
                        onTriggered: output.printEntry(entry.entryController)
                    }
                    QQC2.MenuItem {
                        objectName: "compactPrintResults"
                        text: L10n.i18nc("@action", "Print Results…")
                        enabled: lookup.results.count > 0
                        onTriggered: output.printResults(lookup.results, -1)
                    }
                    QQC2.MenuSeparator { }
                    QQC2.MenuItem {
                        objectName: "compactStudy"
                        text: L10n.i18nc("@action", "Study Pages")
                        onTriggered: desktopActions.showReference(root.desktop, "study")
                    }
                    QQC2.MenuItem {
                        text: L10n.i18nc("@action", "Help")
                        onTriggered: desktopActions.showReference(root.desktop, root.mode === 1 ? "quick" : "super")
                    }
                }
            }
        }
    }

    footer: Kirigami.InlineMessage {
        visible: root.desktop.errorMessage.length > 0 || output.errorMessage.length > 0
        text: output.errorMessage.length > 0 ? output.errorMessage : root.desktop.errorMessage
        type: Kirigami.MessageType.Error
    }

    QQC2.SplitView {
        anchors.fill: parent
        orientation: Qt.Vertical
        LookupPage {
            id: lookup
            objectName: "lookupPage"
            QQC2.SplitView.preferredHeight: 180
            QQC2.SplitView.minimumHeight: 100
            onOpenResult: (entryId, focus, context, highlight, query) => entry.open(entryId, focus, context, highlight, query)
            onPositioned: (label) => entry.prefetchLookup(label)
        }
        EntryPage {
            id: entry
            objectName: "entryPage"
            QQC2.SplitView.fillHeight: true
            QQC2.SplitView.minimumHeight: 100
            Connections {
                target: entry.entryController
                function onRestored(query: string) { lookup.restore(query, entry.entryId); }
                function onActionRequested(href: string) {
                    if (href.startsWith("lookup:")) root.lookUp(href.substring(7));
                }
            }
            Connections {
                target: entry.entryView
                function onLookupRequested(text: string) { root.lookUp(text); }
            }
        }
    }
    Shortcut { sequence: "Escape"; onActivated: desktopActions.returnToMain(root.desktop) }
    Shortcut { sequence: "Ctrl+F"; onActivated: lookup.focusSearch() }
    Shortcut { sequence: "Ctrl+Shift+V"; onActivated: desktopActions.lookupClipboard(root.desktop) }
    Shortcut { sequence: "F1"; onActivated: desktopActions.showReference(root.desktop, root.mode === 1 ? "quick" : "super") }
    Shortcut { sequence: "Ctrl+P"; onActivated: output.printEntry(entry.entryController) }
}
