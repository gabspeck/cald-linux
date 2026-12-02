pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import io.gabriels.cald3.services

// The search field with the alphabetical word list and search results.
Kirigami.Page {
    id: page

    // Emitted to open a result or a headword in the entry page; `terms` are
    // the words of a full-text query, to highlight.
    signal openResult(string entryId, string focus, string context, string highlight, string query, list<string> terms)
    // Emitted when the word list rests on a word while typing (for prefetch).
    signal positioned(string label)

    property alias searchText: searchField.text
    readonly property alias field: searchField
    readonly property alias wordList: wordListView
    readonly property alias resultList: resultListView
    readonly property alias results: searchModel
    property bool showingResults: false
    // OED2: search the whole entry text (the Full text scope) instead of
    // headwords, forms and lemmas.
    property bool fullText: false
    readonly property bool offersFullText: (Dictionary.capabilities & Dictionary.FullText) !== 0

    title: L10n.i18nc("@title", "Dictionary")
    padding: 0

    function focusSearch() {
        searchField.forceActiveFocus();
        searchField.selectAll();
    }

    // Searches the field's text and opens the first result.
    function search(headword: bool) {
        if (searchField.text.trim().length === 0)
            return;
        positionTimer.stop();
        page.openFirstResult = true;
        searchModel.search(searchField.text, headword);
    }

    property bool openFirstResult: false

    function focusList() {
        (page.showingResults ? resultListView : wordListView).forceActiveFocus(Qt.TabFocusReason);
    }

    function listHasFocus(): bool {
        return wordListView.activeFocus || resultListView.activeFocus;
    }

    function resultsText(): string {
        return searchModel.resultsText();
    }
    // After a history restore: the result row to select, without opening it.
    property string selectEntry: ""

    // Shows the results of `query` again, selecting the row of `entryId`.
    function restore(query: string, entryId: string) {
        searchField.text = query;
        page.openFirstResult = false;
        page.selectEntry = entryId;
        if (query.trim().length > 0)
            searchModel.search(query, true);
    }

    function openRow(row: int) {
        const r = searchModel.result(row);
        page.openResult(r.entryId, r.focus, r.context, r.highlight, searchModel.query, searchModel.terms);
    }

    // A word-list row: an OED2 row opens its own entry (homographs share a
    // spelling); a CALD3 row searches its headword.
    function openWord(row: int) {
        const entryId = wordModel.entryIdAt(row);
        if (entryId.length > 0) {
            positionTimer.stop();
            searchField.text = wordModel.headwordsAt(row);
            page.openResult(entryId, "", "", "", searchField.text, []);
            return;
        }
        searchField.text = wordModel.labelAt(row);
        page.search(true);
    }

    SearchModel {
        id: searchModel
        fullText: page.fullText && page.offersFullText
        // As after a reset: the first row current, the list at its top.
        onRowsReplaced: {
            resultListView.currentIndex = 0;
            resultListView.positionViewAtBeginning();
        }
        onFinished: {
            page.showingResults = searchModel.query.length > 0;
            if (page.openFirstResult && searchModel.count > 0) {
                resultListView.currentIndex = 0;
                page.openRow(0);
            } else if (page.selectEntry.length > 0) {
                for (let row = 0; row < searchModel.count; ++row) {
                    if (searchModel.result(row).entryId === page.selectEntry) {
                        resultListView.currentIndex = row;
                        resultListView.positionViewAtIndex(row, ListView.Center);
                        break;
                    }
                }
            }
            page.openFirstResult = false;
            page.selectEntry = "";
        }
    }

    WordListModel {
        id: wordModel
    }

    Preferences {
        id: preferences
    }

    // Typing positions the word list on every keystroke; a short pause
    // lets the entry under it be built ahead of time.
    Timer {
        id: positionTimer
        interval: 0
        onTriggered: {
            const row = wordModel.positionFor(searchField.text);
            if (row >= 0) {
                wordListView.currentIndex = row;
                wordListView.positionViewAtIndex(row, ListView.Center);
                page.positioned(searchField.text);
            }
        }
    }

    header: QQC2.ToolBar {
        contentItem: ColumnLayout {
            spacing: Kirigami.Units.smallSpacing
            Kirigami.SearchField {
                id: searchField
                Layout.fillWidth: true
                focus: true
                Accessible.name: L10n.i18nc("@label", "Look up a word or phrase")
                placeholderText: Dictionary.activeKind === Dictionary.Oed2 ? L10n.i18nc("@info:placeholder", "Look up a word in OED2")
                                                                           : L10n.i18nc("@info:placeholder", "Look up a word in CALD3")
                delaySearch: false
                autoAccept: false
                onTextEdited: {
                    page.showingResults = false;
                    positionTimer.restart();
                }
                onAccepted: page.search(false)
                Keys.onDownPressed: (page.showingResults ? resultListView : wordListView).forceActiveFocus()
            }
            QQC2.ComboBox {
                id: scope
                objectName: "searchScope"
                Layout.fillWidth: true
                visible: page.offersFullText
                Accessible.name: L10n.i18nc("@label", "Search in")
                model: [L10n.i18nc("@item:inlistbox search scope", "Headwords"), L10n.i18nc("@item:inlistbox search scope", "Full text")]
                currentIndex: page.fullText ? 1 : 0
                onActivated: (index) => {
                    page.fullText = index === 1;
                    if (page.showingResults && searchField.text.trim().length > 0) {
                        page.openFirstResult = false;
                        searchModel.search(searchField.text, false);
                    }
                }
            }
            QQC2.TabBar {
                id: tabs
                Layout.fillWidth: true
                currentIndex: page.showingResults ? 1 : 0
                QQC2.TabButton {
                    text: L10n.i18nc("@title:tab", "Words")
                    onClicked: page.showingResults = false
                }
                QQC2.TabButton {
                    text: searchModel.count > 0 ? L10n.i18ncp("@title:tab", "Result (%1)", "Results (%1)", searchModel.count)
                                                : L10n.i18nc("@title:tab", "Results")
                    onClicked: page.showingResults = true
                }
            }
        }
    }

    // A malformed query is explained in place; the user can correct it.
    Kirigami.InlineMessage {
        id: queryError
        objectName: "queryError"
        anchors { top: parent.top; left: parent.left; right: parent.right; margins: Kirigami.Units.smallSpacing }
        z: 1
        type: Kirigami.MessageType.Error
        position: Kirigami.InlineMessage.Position.Inline
        visible: page.showingResults && searchModel.errorMessage.length > 0
        text: searchModel.errorMessage
    }

    // Nothing found: say so, and offer similar spellings.
    Kirigami.PlaceholderMessage {
        id: noMatches
        objectName: "noMatches"
        anchors.centerIn: parent
        width: parent.width - Kirigami.Units.gridUnit * 2
        z: 1
        visible: page.showingResults && !searchModel.searching && searchModel.count === 0 && searchModel.query.length > 0
                 && searchModel.errorMessage.length === 0
        icon.name: "edit-find"
        text: L10n.i18nc("@info", "No matches for “%1”", searchModel.query)
        explanation: searchModel.suggestions.length > 0 ? L10n.i18nc("@info", "Did you mean:")
                                                       : L10n.i18nc("@info", "Try another spelling, or use * for any letters.")
        Flow {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignHCenter
            spacing: Kirigami.Units.smallSpacing
            Repeater {
                model: searchModel.suggestions
                delegate: QQC2.Button {
                    id: suggestion
                    required property string modelData
                    text: suggestion.modelData
                    onClicked: {
                        searchField.text = suggestion.modelData;
                        page.search(true);
                    }
                }
            }
        }
    }

    StackLayout {
        anchors.fill: parent
        anchors.topMargin: queryError.visible ? queryError.height + Kirigami.Units.smallSpacing * 2 : 0
        currentIndex: page.showingResults ? 1 : 0

        QQC2.ScrollView {
            id: wordsScroll
            // A result count must never become the layout's preferred height:
            // that briefly creates every delegate when switching tabs.
            implicitWidth: 0
            implicitHeight: 0
            ListView {
                id: wordListView
                objectName: "wordList"
                width: wordsScroll.availableWidth
                height: wordsScroll.availableHeight
                model: wordModel
                reuseItems: true
                keyNavigationEnabled: true
                activeFocusOnTab: true
                highlightMoveDuration: 0
                Accessible.name: L10n.i18nc("@label", "Alphabetical word list")
                delegate: QQC2.ItemDelegate {
                    id: wordDelegate
                    required property int index
                    required property string label
                    width: ListView.view.width
                    height: Math.ceil(Kirigami.Units.gridUnit * 2.5 * preferences.textScale)
                    font.pointSize: Kirigami.Theme.defaultFont.pointSize * preferences.textScale
                    text: wordDelegate.label
                    highlighted: ListView.isCurrentItem
                    onClicked: {
                        wordListView.currentIndex = wordDelegate.index;
                        page.openWord(wordDelegate.index);
                    }
                }
                Keys.onReturnPressed: page.openWord(wordListView.currentIndex)
            }
        }

        QQC2.ScrollView {
            id: resultsScroll
            implicitWidth: 0
            implicitHeight: 0
            ListView {
                id: resultListView
                objectName: "resultList"
                width: resultsScroll.availableWidth
                height: resultsScroll.availableHeight
                model: searchModel
                reuseItems: true
                keyNavigationEnabled: true
                activeFocusOnTab: true
                highlightMoveDuration: 0
                Accessible.name: L10n.i18nc("@label", "Search results")
                delegate: QQC2.ItemDelegate {
                    id: resultDelegate
                    required property int index
                    required property string summary
                    // The original colour of the result's kind (Help → Colour key),
                    // lightened on dark backgrounds to stay readable.
                    required property string colour
                    width: ListView.view.width
                    height: Math.ceil(Kirigami.Units.gridUnit * 2.5 * preferences.textScale)
                    font.pointSize: Kirigami.Theme.defaultFont.pointSize * preferences.textScale
                    text: resultDelegate.summary
                    highlighted: ListView.isCurrentItem
                    contentItem: QQC2.Label {
                        text: resultDelegate.summary
                        font: resultDelegate.font
                        elide: Text.ElideRight
                        verticalAlignment: Text.AlignVCenter
                        color: resultDelegate.highlighted || resultDelegate.colour.length === 0 ? (resultDelegate.highlighted ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor)
                            : Kirigami.Theme.backgroundColor.hslLightness < 0.5 ? Qt.lighter(resultDelegate.colour, 2.2) : resultDelegate.colour
                    }
                    onClicked: {
                        resultListView.currentIndex = resultDelegate.index;
                        page.openRow(resultDelegate.index);
                    }
                }
                Keys.onReturnPressed: page.openRow(resultListView.currentIndex)
            }
        }
    }
}
