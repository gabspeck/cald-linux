pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import io.gabriels.cald3.services

// The results of a SMART or advanced search: a compact list of matches or,
// as the original showed them by default, each match's meaning in full.
// Choosing a match opens its entry in the main window.
Item {
    id: area

    // SearchModel.Smart or SearchModel.Advanced.
    required property int collection
    readonly property alias results: searchResults
    property bool expanded: true
    // The query and heading of the results shown; empty when there are none.
    readonly property string query: area.shownQuery
    property string shownQuery: ""
    property string shownTitle: ""
    readonly property alias controller: fullResults
    property string accessibleName: ""

    signal entryRequested(string entryId, string focus, string context, string highlight)
    signal categoryRequested(string code, list<string> also)
    // A word double-clicked in the full results.
    signal lookupRequested(string text)

    function show(query: string, title: string) {
        area.shownQuery = query;
        area.shownTitle = title;
        if (query.length === 0) {
            searchResults.clear();
            fullResults.clear();
            return;
        }
        searchResults.search(query, false);
        if (area.expanded)
            fullResults.openResults(area.collection, query, title);
    }

    function setExpanded(value: bool) {
        area.expanded = value;
        if (value && area.shownQuery.length > 0)
            fullResults.openResults(area.collection, area.shownQuery, area.shownTitle);
    }

    function openResult(row: int) {
        const target = searchResults.result(row);
        area.entryRequested(target.entryId, target.focus, target.context, target.highlight);
    }

    SearchModel {
        id: searchResults
        collection: area.collection
        // As after a reset: the first row current, the list at its top.
        onRowsReplaced: {
            compactList.currentIndex = 0;
            compactList.positionViewAtBeginning();
        }
    }

    OutputControl { id: output; objectName: "outputControl" }
    Kirigami.InlineMessage {
        id: outputError
        anchors { left: parent.left; right: parent.right; top: parent.top }
        visible: output.errorMessage.length > 0
        type: Kirigami.MessageType.Error
        text: output.errorMessage
    }
    QQC2.ToolBar {
        id: outputBar
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        visible: area.shownQuery.length > 0
        contentItem: RowLayout {
            QQC2.ToolButton {
                objectName: "discoveryCopySelection"
                display: area.width < 600 ? QQC2.AbstractButton.IconOnly : QQC2.AbstractButton.TextBesideIcon
                QQC2.ToolTip.text: text
                QQC2.ToolTip.visible: hovered
                text: L10n.i18nc("@action", "Copy Selection")
                icon.name: "edit-copy"
                enabled: area.expanded ? expandedView.hasSelection : compactList.currentIndex >= 0
                onClicked: {
                    if (area.expanded) output.copySelection(expandedView);
                    else output.copyResults(searchResults, compactList.currentIndex);
                }
            }
            QQC2.ToolButton {
                objectName: "discoveryCopyResults"
                display: area.width < 600 ? QQC2.AbstractButton.IconOnly : QQC2.AbstractButton.TextBesideIcon
                QQC2.ToolTip.text: text
                QQC2.ToolTip.visible: hovered
                text: L10n.i18nc("@action", "Copy Results")
                icon.name: "edit-copy"
                enabled: searchResults.count > 0
                onClicked: {
                    if (area.expanded) output.copyEntry(fullResults);
                    else output.copyResults(searchResults, -1);
                }
            }
            QQC2.ToolButton {
                objectName: "discoveryPrintSelection"
                display: area.width < 600 ? QQC2.AbstractButton.IconOnly : QQC2.AbstractButton.TextBesideIcon
                QQC2.ToolTip.text: text
                QQC2.ToolTip.visible: hovered
                text: L10n.i18nc("@action", "Print Selection…")
                icon.name: "document-print"
                enabled: area.expanded ? expandedView.hasSelection : compactList.currentIndex >= 0
                onClicked: {
                    if (area.expanded) output.printSelection(expandedView, area.shownTitle);
                    else output.printResults(searchResults, compactList.currentIndex);
                }
            }
            QQC2.ToolButton {
                objectName: "discoveryPrintResults"
                display: area.width < 600 ? QQC2.AbstractButton.IconOnly : QQC2.AbstractButton.TextBesideIcon
                QQC2.ToolTip.text: text
                QQC2.ToolTip.visible: hovered
                text: L10n.i18nc("@action", "Print Results…")
                icon.name: "document-print"
                enabled: searchResults.count > 0
                onClicked: {
                    if (area.expanded) output.printEntry(fullResults);
                    else output.printResults(searchResults, -1);
                }
            }
        }
    }

    QQC2.ScrollView {
        id: compactScroll
        anchors.fill: parent
        anchors.bottomMargin: outputBar.visible ? outputBar.height : 0
        anchors.topMargin: outputError.visible ? outputError.height : 0
        visible: !area.expanded && area.shownQuery.length > 0
        ListView {
            id: compactList
            objectName: "compactResults"
            width: compactScroll.availableWidth
            height: compactScroll.availableHeight
            model: searchResults
            reuseItems: true
            clip: true
            keyNavigationEnabled: true
            activeFocusOnTab: true
            highlightMoveDuration: 0
            Accessible.name: area.accessibleName
            delegate: QQC2.ItemDelegate {
                id: resultRow
                required property int index
                required property string summary
                width: ListView.view.width
                text: resultRow.summary
                highlighted: ListView.isCurrentItem
                onClicked: {
                    compactList.currentIndex = resultRow.index;
                    area.openResult(resultRow.index);
                }
            }
            Keys.onReturnPressed: area.openResult(compactList.currentIndex)
        }
    }

    QQC2.ScrollView {
        anchors.fill: parent
        anchors.bottomMargin: outputBar.visible ? outputBar.height : 0
        anchors.topMargin: outputError.visible ? outputError.height : 0
        visible: area.expanded && area.shownQuery.length > 0
        Flickable {
            id: expandedFlick
            contentWidth: width
            contentHeight: expandedView.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            EntryView {
                id: expandedView
                objectName: "expandedResults"
                width: expandedFlick.width
                height: implicitHeight
                viewportTop: expandedFlick.contentY
                viewportHeight: expandedFlick.height
                textColor: Kirigami.Theme.textColor
                contextColor: Kirigami.Theme.alternateBackgroundColor
                focusColor: Kirigami.Theme.focusColor
                selectionColor: Kirigami.Theme.highlightColor
                selectedTextColor: Kirigami.Theme.highlightedTextColor
                Accessible.name: area.accessibleName
                onLookupRequested: (text) => area.lookupRequested(text)
                onEnsureVisible: (rect) => {
                    if (rect.y < expandedFlick.contentY)
                        expandedFlick.contentY = Math.max(0, rect.y - Kirigami.Units.gridUnit);
                    else if (rect.y + rect.height > expandedFlick.contentY + expandedFlick.height)
                        expandedFlick.contentY = rect.y + rect.height - expandedFlick.height + Kirigami.Units.gridUnit;
                }
            }
        }
    }

    EntryController {
        id: fullResults
        discovery: true
        view: expandedView
        flickable: expandedFlick
        textColor: Kirigami.Theme.textColor
        mutedColor: Kirigami.Theme.disabledTextColor
        accentColor: Kirigami.Theme.neutralTextColor
        linkColor: Kirigami.Theme.linkColor
        font: Kirigami.Theme.defaultFont
        onEntryRequested: (entryId, focus) => area.entryRequested(entryId, focus, focus, focus)
        onCategoryRequested: (code, also) => area.categoryRequested(code, also)
    }
}
