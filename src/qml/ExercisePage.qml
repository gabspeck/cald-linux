pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import QtWebEngine
import org.kde.kirigami as Kirigami
import io.gabriels.cald3.services

Kirigami.Page {
    id: page
    objectName: "exercisePage"
    title: catalog.title.length > 0 ? L10n.i18nc("@title", "Exercises: %1", catalog.title) : L10n.i18nc("@title", "Exercises")
    padding: 0
    final readonly property alias browser: catalog
    property bool contentReady: false
    property int generation: 0
    signal commandRequested(string command)

    ExerciseBrowser { id: catalog }
    PageRouter { id: router }
    WebPrinter { id: printer; objectName: "exercisePrinter" }

    onVisibleChanged: {
        if (visible)
            catalog.resume();
    }
    QQC2.StackView.onRemoved: {
        catalog.close();
        page.contentReady = false;
    }

    actions: [
        Kirigami.Action {
            objectName: "exerciseCheck"
            text: L10n.i18nc("@action", "Check Answers")
            icon.name: "dialog-ok-apply"
            visible: !catalog.picture
            enabled: page.contentReady && !catalog.picture
            onTriggered: page.commandRequested("check")
        },
        Kirigami.Action {
            objectName: "exerciseShowAnswers"
            text: L10n.i18nc("@action", "Show Answers")
            icon.name: "view-visible"
            visible: !catalog.picture
            enabled: page.contentReady && !catalog.picture
            onTriggered: page.commandRequested("answers")
        },
        Kirigami.Action {
            objectName: "exerciseClear"
            text: L10n.i18nc("@action", "Clear")
            icon.name: "edit-clear"
            enabled: page.contentReady
            onTriggered: page.commandRequested("clear")
        },
        Kirigami.Action {
            objectName: "exerciseMore"
            text: L10n.i18nc("@action", "More")
            icon.name: "go-next"
            visible: catalog.moreAvailable
            enabled: page.contentReady && catalog.moreAvailable
            onTriggered: catalog.more()
        },
        Kirigami.Action {
            id: showMe
            objectName: "exerciseShowMe"
            text: L10n.i18nc("@action", "Show Me")
            icon.name: "help-hint"
            visible: catalog.picture
            checkable: true
            enabled: page.contentReady && catalog.picture && catalog.selected
            onCheckedChanged: page.commandRequested(checked ? "showMe" : "hideMe")
        },
        Kirigami.Action {
            objectName: "exercisePrint"
            text: L10n.i18nc("@action", "Print…")
            icon.name: "document-print"
            enabled: page.contentReady
            onTriggered: page.commandRequested("print")
        },
        Kirigami.Action {
            objectName: "exerciseHelp"
            text: L10n.i18nc("@action", "Help")
            icon.name: "help-contents"
            onTriggered: router.showHelp("exercises")
        }
    ]

    header: Kirigami.InlineMessage {
        visible: catalog.errorMessage.length > 0 || printer.errorMessage.length > 0
        type: Kirigami.MessageType.Error
        text: catalog.errorMessage.length > 0 ? catalog.errorMessage : printer.errorMessage
    }

    Connections {
        target: catalog
        function onDocumentChanged() { page.generation += 1; page.contentReady = false; showMe.checked = false; }
        function onStateChanged() { if (!catalog.selected) showMe.checked = false; }
    }

    QQC2.SplitView {
        anchors.fill: parent
        orientation: page.width > Kirigami.Units.gridUnit * 40 ? Qt.Horizontal : Qt.Vertical
        QQC2.ScrollView {
            id: catalogScroll
            QQC2.SplitView.preferredWidth: Kirigami.Units.gridUnit * 16
            QQC2.SplitView.preferredHeight: page.height * 0.3
            ListView {
                id: items
                objectName: "exerciseCatalog"
                width: catalogScroll.availableWidth
                height: catalogScroll.availableHeight
                model: catalog
                clip: true
                reuseItems: true
                activeFocusOnTab: true
                keyNavigationEnabled: true
                currentIndex: catalog.currentRow
                Accessible.name: L10n.i18nc("@label", "Exercise catalog")
                section.property: "section"
                section.delegate: Kirigami.ListSectionHeader {
                    required property string section
                    width: ListView.view.width
                    text: section
                }
                delegate: QQC2.ItemDelegate {
                    id: row
                    required property int index
                    required property string title
                    width: ListView.view.width
                    text: row.title
                    highlighted: ListView.isCurrentItem
                    onClicked: catalog.open(row.index)
                }
                Keys.onReturnPressed: catalog.open(items.currentIndex)
            }
        }

        ColumnLayout {
            spacing: Kirigami.Units.smallSpacing
            Loader {
                id: viewLoader
                Layout.fillWidth: true
                Layout.fillHeight: true
                active: page.QQC2.StackView.index >= 0
                sourceComponent: Component {
                    Item {
                        WebContent {
                            id: web
                            objectName: "exerciseWeb"
                            onActionRequested: (action, argument) => {
                                if (action === "lookup") router.lookUp(argument);
                                else if (action === "help") router.showHelp(argument);
                            }
                            onScriptResult: (token, result) => {
                                if (token === "state:" + page.generation) catalog.acceptState(result);
                                else if (token === "ready:" + page.generation && result === "yes") page.contentReady = true;
                            }
                        }
                        Connections {
                            target: catalog
                            function onReloadRequested() { exerciseView.reload(); }
                        }
                        Connections {
                            target: page
                            function onCommandRequested(command: string) {
                                if (command === "print") { printer.preview(exerciseView, catalog.title); return; }
                                let code = "";
                                if (command === "check") code = "Exercises.evaluate()";
                                else if (command === "answers") code = "Exercises.showAnswers()";
                                else if (command === "clear") code = "Exercises.clear()";
                                else if (command === "showMe") code = "Exercises.showPE(true)";
                                else if (command === "hideMe") code = "Exercises.showPE(false)";
                                if (code.length > 0) web.runScript(exerciseView, "window.Exercises ? " + code + " : ''", "state:" + page.generation);
                            }
                        }
                        WebEngineView {
                            id: exerciseView
                            objectName: "exerciseView"
                            anchors.fill: parent
                            profile: web.profile
                            url: catalog.document
                            settings.localContentCanAccessRemoteUrls: false
                            settings.localContentCanAccessFileUrls: false
                            settings.javascriptCanOpenWindows: false
                            Accessible.name: L10n.i18nc("@label", "Exercise")
                            onNavigationRequested: (request) => web.handleNavigation(request, true)
                            onLoadingChanged: function(info: webEngineLoadingInfo): void {
                                if (info.status === WebEngineLoadingInfo.LoadStartedStatus) {
                                    page.generation += 1;
                                    page.contentReady = false;
                                }
                                else if (info.status === WebEngineLoadingInfo.LoadFailedStatus)
                                    catalog.reportMessage(L10n.i18nc("@info", "This exercise could not be opened: %1", info.url.toString()));
                            }
                            onJavaScriptConsoleMessage: (level, message, line, source) => {
                                catalog.reportConsole(level, message);
                            }
                        }
                        Timer {
                            interval: 200
                            running: page.visible
                            repeat: true
                            onTriggered: {
                                if (page.contentReady)
                                    web.runScript(exerciseView, "window.Exercises && Exercises.poll ? Exercises.poll() : ''", "state:" + page.generation);
                                else
                                    web.runScript(exerciseView, catalog.readinessScript(), "ready:" + page.generation);
                            }
                        }
                    }
                }
            }
            QQC2.Label {
                objectName: "exerciseAnswers"
                Layout.fillWidth: true
                text: catalog.answers
                Accessible.name: text
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 0
                readonly property int total: Math.max(1, catalog.correct + catalog.wrong + catalog.unanswered)
                Rectangle { Layout.fillWidth: true; Layout.preferredWidth: catalog.correct; implicitHeight: 8; color: "#2f9e44" }
                Rectangle { Layout.fillWidth: true; Layout.preferredWidth: catalog.wrong; implicitHeight: 8; color: "#c92a2a" }
                Rectangle { Layout.fillWidth: true; Layout.preferredWidth: catalog.unanswered; implicitHeight: 8; color: "#adb5bd" }
            }
            QQC2.Button {
                objectName: "exerciseShowMeHold"
                text: L10n.i18nc("@action", "Show Me")
                visible: catalog.picture
                enabled: page.contentReady && catalog.selected
                Accessible.name: L10n.i18nc("@label", "Show Me: press and hold to show the selected object")
                onPressed: page.commandRequested("showMe")
                onReleased: page.commandRequested("hideMe")
                onCanceled: page.commandRequested("hideMe")
            }
        }
    }
}
