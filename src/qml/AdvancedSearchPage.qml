pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import io.gabriels.cald3.services

// Advanced search: optional words combined with any of the original form's
// filters (category, frequency, part of speech, grammar, usage, region,
// topic), searched in the advanced-search index. Results show as a compact
// list or with each meaning in full.
Kirigami.Page {
    id: page
    objectName: "advancedSearchPage"
    title: L10n.i18nc("@title", "Advanced Search")
    padding: 0

    final readonly property alias filters: advancedFilters
    readonly property SearchModel results: resultsArea.results
    readonly property alias wordsField: words
    readonly property EntryController expandedController: resultsArea.controller
    readonly property bool expanded: resultsArea.expanded
    property string hint: ""


    // Opening the page (Tools → Advanced Search) reads the filters once and
    // puts the cursor in the words field.
    onVisibleChanged: {
        if (visible) {
            advancedFilters.load();
            words.forceActiveFocus(Qt.OtherFocusReason);
        }
    }


    function find() {
        const query = advancedFilters.query(words.text);
        if (query.length === 0) {
            page.hint = L10n.i18nc("@info", "Choose at least one filter or enter a word.");
            return;
        }
        page.hint = "";
        resultsArea.show(query, advancedFilters.summary(words.text));
    }

    function clear() {
        words.text = "";
        advancedFilters.clear();
        page.hint = "";
        resultsArea.show("", "");
    }

    function openResult(row: int) {
        resultsArea.openResult(row);
    }

    // Requests to the main window.
    PageRouter {
        id: router
    }

    actions: [
        Kirigami.Action {
            objectName: "advancedFind"
            icon.name: "edit-find"
            text: L10n.i18nc("@action:button", "Find")
            enabled: advancedFilters.ready
            onTriggered: page.find()
        },
        Kirigami.Action {
            objectName: "advancedClear"
            icon.name: "edit-clear-all"
            text: L10n.i18nc("@action:button", "Clear")
            tooltip: L10n.i18nc("@info:tooltip", "Set every filter to any and remove the results")
            onTriggered: page.clear()
        },
        Kirigami.Action {
            objectName: "advancedExpanded"
            icon.name: "view-list-details"
            text: L10n.i18nc("@option:check", "Expanded Results")
            tooltip: L10n.i18nc("@info:tooltip", "Show each word's meaning in full, or a compact list")
            checkable: true
            checked: resultsArea.expanded
            onToggled: resultsArea.setExpanded(checked)
        }
    ]

    AdvancedFilters {
        id: advancedFilters
    }

    header: Kirigami.InlineMessage {
        objectName: "advancedMessage"
        readonly property string message: advancedFilters.errorMessage.length > 0 ? advancedFilters.errorMessage
            : resultsArea.results.errorMessage.length > 0 ? resultsArea.results.errorMessage
            : resultsArea.controller.errorMessage.length > 0 ? resultsArea.controller.errorMessage : page.hint
        visible: message.length > 0
        type: page.hint.length > 0 && message === page.hint ? Kirigami.MessageType.Information : Kirigami.MessageType.Error
        text: message
    }

    QQC2.SplitView {
        anchors.fill: parent
        orientation: page.width > Kirigami.Units.gridUnit * 40 ? Qt.Horizontal : Qt.Vertical

        QQC2.ScrollView {
            id: formScroll
            QQC2.SplitView.preferredWidth: Kirigami.Units.gridUnit * 22
            QQC2.SplitView.preferredHeight: page.height * 0.45
            QQC2.SplitView.minimumWidth: Kirigami.Units.gridUnit * 14
            contentWidth: availableWidth

            Kirigami.FormLayout {
                width: formScroll.availableWidth

                QQC2.TextField {
                    id: words
                    objectName: "advancedWords"
                    Kirigami.FormData.label: L10n.i18nc("@label:textbox", "Words:")
                    placeholderText: L10n.i18nc("@info:placeholder", "Optional")
                    Accessible.name: L10n.i18nc("@label", "Optional advanced-search words")
                    onAccepted: page.find()
                }

                Repeater {
                    model: advancedFilters
                    delegate: QQC2.ComboBox {
                        id: filter
                        required property int index
                        required property string name
                        required property list<string> choices
                        required property int selected
                        Kirigami.FormData.label: L10n.i18nc("@label:listbox advanced-search filter name", "%1:", filter.name)
                        Accessible.name: filter.name
                        model: filter.choices
                        currentIndex: filter.selected
                        onActivated: (choice) => advancedFilters.choose(filter.index, choice)
                    }
                }
            }
        }

        ColumnLayout {
            spacing: Kirigami.Units.smallSpacing

            ColumnLayout {
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.largeSpacing
                visible: resultsArea.query.length > 0
                Kirigami.Heading {
                    objectName: "advancedTitle"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    level: 2
                    text: resultsArea.shownTitle
                }
                QQC2.Label {
                    objectName: "advancedCount"
                    text: resultsArea.results.searching ? L10n.i18nc("@info", "Searching…")
                        : L10n.i18ncp("@info", "%1 match", "%1 matches", resultsArea.results.count)
                    color: Kirigami.Theme.disabledTextColor
                }
            }

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                Kirigami.PlaceholderMessage {
                    anchors.centerIn: parent
                    width: parent.width - Kirigami.Units.gridUnit * 4
                    visible: resultsArea.query.length === 0
                    icon.name: "edit-find"
                    text: L10n.i18nc("@info", "Find words by their features")
                    explanation: L10n.i18nc("@info", "Choose filters such as part of speech, topic or frequency, optionally enter words, and press Find.")
                }

                DiscoveryResults {
                    id: resultsArea
                    anchors.fill: parent
                    visible: resultsArea.query.length > 0
                    collection: SearchModel.Advanced
                    accessibleName: L10n.i18nc("@label", "Advanced search results")
                    onEntryRequested: (entryId, focus, context, highlight) => router.openEntry(entryId, focus, context, highlight)
                    onLookupRequested: (text) => router.lookUp(text)
                    onCategoryRequested: (code, also) => router.openCategory(code, also)
                }
            }
        }
    }
}
