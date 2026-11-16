pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import io.gabriels.cald3.services

// The SMART thesaurus: the category hierarchy with a title filter, the
// selected category's related categories, and its vocabulary as a compact
// list or in full (the original's default). Opened above the entry it came
// from, which stays as it was.
Kirigami.Page {
    id: page
    objectName: "thesaurusPage"
    title: L10n.i18nc("@title", "SMART Thesaurus")
    padding: 0

    final readonly property alias browser: thesaurus
    readonly property SearchModel results: resultsArea.results
    readonly property EntryController expandedController: resultsArea.controller
    readonly property bool expanded: resultsArea.expanded



    function search() {
        resultsArea.show(thesaurus.code.length > 0 ? thesaurus.query : "", thesaurus.title);
    }

    function openResult(row: int) {
        resultsArea.openResult(row);
    }

    // Requests to the main window.
    PageRouter {
        id: router
        onCategoryShown: (code, also) => thesaurus.reveal(code, also)
    }

    actions: [
        Kirigami.Action {
            objectName: "thesaurusExpanded"
            icon.name: "view-list-details"
            text: L10n.i18nc("@option:check", "Expanded Results")
            tooltip: L10n.i18nc("@info:tooltip", "Show each word's meaning in full, or a compact list")
            checkable: true
            checked: resultsArea.expanded
            onToggled: resultsArea.setExpanded(checked)
        }
    ]

    ThesaurusBrowser {
        id: thesaurus
        onSelected: page.search()
    }

    header: Kirigami.InlineMessage {
        objectName: "thesaurusError"
        visible: thesaurus.errorMessage.length > 0 || resultsArea.controller.errorMessage.length > 0
        type: Kirigami.MessageType.Error
        text: thesaurus.errorMessage.length > 0 ? thesaurus.errorMessage : resultsArea.controller.errorMessage
    }

    QQC2.SplitView {
        anchors.fill: parent
        orientation: page.width > Kirigami.Units.gridUnit * 40 ? Qt.Horizontal : Qt.Vertical

        ColumnLayout {
            QQC2.SplitView.preferredWidth: Kirigami.Units.gridUnit * 18
            QQC2.SplitView.preferredHeight: page.height * 0.45
            QQC2.SplitView.minimumWidth: Kirigami.Units.gridUnit * 10
            spacing: Kirigami.Units.smallSpacing

            Kirigami.SearchField {
                id: filterField
                objectName: "categoryFilter"
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.smallSpacing
                placeholderText: L10n.i18nc("@info:placeholder", "Find a category…")
                Accessible.name: L10n.i18nc("@label", "Find a thesaurus category")
                text: thesaurus.filter
                onTextChanged: thesaurus.filter = text
            }

            QQC2.ScrollView {
                id: treeScroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: 3
                ListView {
                    id: tree
                    objectName: "categoryTree"
                    width: treeScroll.availableWidth
                    height: treeScroll.availableHeight
                    model: thesaurus
                    reuseItems: true
                    clip: true
                    keyNavigationEnabled: true
                    activeFocusOnTab: true
                    highlightMoveDuration: 0
                    currentIndex: thesaurus.currentRow
                    Accessible.name: L10n.i18nc("@label", "SMART category hierarchy")
                    delegate: QQC2.ItemDelegate {
                        id: row
                        required property int index
                        required property string title
                        required property int depth
                        required property bool expandable
                        required property bool expanded
                        width: ListView.view.width
                        highlighted: row.index === thesaurus.currentRow
                        leftPadding: Kirigami.Units.smallSpacing + row.depth * Kirigami.Units.gridUnit
                        text: row.title
                        Accessible.name: row.title
                        Accessible.description: row.expandable ? (row.expanded ? L10n.i18nc("@info", "Expanded") : L10n.i18nc("@info", "Collapsed")) : ""
                        contentItem: RowLayout {
                            spacing: Kirigami.Units.smallSpacing
                            Kirigami.Icon {
                                Layout.preferredWidth: Kirigami.Units.iconSizes.small
                                Layout.preferredHeight: Kirigami.Units.iconSizes.small
                                source: row.expanded ? "go-down-symbolic" : "go-next-symbolic"
                                opacity: row.expandable ? 1 : 0
                                TapHandler {
                                    enabled: row.expandable
                                    onTapped: thesaurus.toggle(row.index)
                                }
                            }
                            QQC2.Label {
                                Layout.fillWidth: true
                                text: row.title
                                elide: Text.ElideRight
                                color: row.highlighted ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                            }
                        }
                        onClicked: thesaurus.selectRow(row.index)
                        onDoubleClicked: thesaurus.toggle(row.index)
                    }
                    Keys.onReturnPressed: thesaurus.selectRow(tree.currentIndex)
                    Keys.onSpacePressed: thesaurus.toggle(tree.currentIndex)
                    Keys.onRightPressed: {
                        if (!thesaurus.isExpanded(tree.currentIndex))
                            thesaurus.toggle(tree.currentIndex);
                    }
                    Keys.onLeftPressed: {
                        if (thesaurus.isExpanded(tree.currentIndex))
                            thesaurus.toggle(tree.currentIndex);
                    }
                }
            }

            Kirigami.Heading {
                Layout.margins: Kirigami.Units.smallSpacing
                level: 4
                text: L10n.i18nc("@title", "Related Categories")
                visible: thesaurus.related.count > 0
            }

            QQC2.ScrollView {
                id: relatedScroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: 2
                visible: thesaurus.related.count > 0
                ListView {
                    id: relatedList
                    objectName: "relatedCategories"
                    width: relatedScroll.availableWidth
                    height: relatedScroll.availableHeight
                    model: thesaurus.related
                    clip: true
                    keyNavigationEnabled: true
                    activeFocusOnTab: true
                    Accessible.name: L10n.i18nc("@label", "Related SMART categories")
                    delegate: QQC2.ItemDelegate {
                        id: relatedRow
                        required property int index
                        required property string label
                        required property string code
                        required property string kind
                        required property bool available
                        width: ListView.view.width
                        text: relatedRow.label
                        enabled: relatedRow.available && relatedRow.kind !== "Current"
                        font.bold: relatedRow.kind === "Current"
                        font.italic: relatedRow.kind === "Unavailable"
                        onClicked: thesaurus.selectRelated(relatedRow.index)
                    }
                }
            }
        }

        ColumnLayout {
            spacing: Kirigami.Units.smallSpacing

            ColumnLayout {
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.largeSpacing
                visible: thesaurus.code.length > 0
                Kirigami.Heading {
                    objectName: "categoryTitle"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: thesaurus.title
                }
                QQC2.Label {
                    objectName: "matchCount"
                    text: resultsArea.results.searching ? L10n.i18nc("@info", "Searching…") : L10n.i18ncp("@info", "%1 match", "%1 matches", resultsArea.results.count)
                    color: Kirigami.Theme.disabledTextColor
                }
                Kirigami.InlineMessage {
                    objectName: "reconstructedNotice"
                    Layout.fillWidth: true
                    visible: thesaurus.reconstructed
                    type: Kirigami.MessageType.Information
                    text: L10n.i18nc("@info", "This category page is missing from the original distribution. It was reconstructed from the category’s label and the words indexed under it; its broader and narrower categories are unknown.")
                }
            }

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                Kirigami.LoadingPlaceholder {
                    anchors.centerIn: parent
                    visible: thesaurus.loading
                    text: L10n.i18nc("@info", "Reading the thesaurus…")
                }

                Kirigami.PlaceholderMessage {
                    anchors.centerIn: parent
                    width: parent.width - Kirigami.Units.gridUnit * 4
                    visible: !thesaurus.loading && thesaurus.ready && thesaurus.code.length === 0
                    icon.name: "view-list-tree"
                    text: L10n.i18nc("@info", "Choose a category")
                    explanation: L10n.i18nc("@info", "The SMART thesaurus groups words by meaning. Choose a category to see its words and related categories.")
                }

                DiscoveryResults {
                    id: resultsArea
                    anchors.fill: parent
                    visible: thesaurus.code.length > 0
                    collection: SearchModel.Smart
                    accessibleName: L10n.i18nc("@label", "Words in this category")
                    onEntryRequested: (entryId, focus, context, highlight) => router.openEntry(entryId, focus, context, highlight)
                    onLookupRequested: (text) => router.lookUp(text)
                    onCategoryRequested: (code, also) => thesaurus.select(code, also)
                }
            }
        }
    }
}
