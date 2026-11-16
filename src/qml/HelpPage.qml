pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import QtWebEngine
import org.kde.kirigami as Kirigami
import io.gabriels.cald3.services

// Help: the native Linux pages and the original help centre's topics, with
// its contents, a text filter, and Back and Forward. Topics are shown
// without their scripts. The web view exists only while the page is shown.
Kirigami.Page {
    id: page
    objectName: "helpPage"
    title: L10n.i18nc("@title", "Help")
    padding: 0

    final readonly property alias contents: helpContents
    // The topic to show; the view follows links from there.
    property url requested: helpContents.topic("")
    property bool updatingFromView: false
    property url shown
    property url loadedUrl
    property bool canGoBack: false
    property bool canGoForward: false
    property bool loading: false
    // Topics that failed to load, for diagnostics and tests.
    property int failedLoads: 0
    property url lastFailed
    property string loadError
    signal navigateBackRequested()
    signal navigateForwardRequested()
    signal navigateTopicRequested(url destination)
    onRequestedChanged: {
        if (!updatingFromView)
            navigateTopicRequested(requested);
    }

    HelpBrowser {
        id: helpContents
    }

    PageRouter {
        id: router
        onHelpShown: (route) => {
            helpContents.load();
            page.requested = helpContents.topic(route);
        }
    }

    actions: [
        Kirigami.Action {
            objectName: "helpBack"
            icon.name: "go-previous"
            text: L10n.i18nc("@action", "Back")
            displayHint: Kirigami.DisplayHint.IconOnly
            enabled: page.canGoBack
            onTriggered: page.navigateBackRequested()
        },
        Kirigami.Action {
            objectName: "helpForward"
            icon.name: "go-next"
            text: L10n.i18nc("@action", "Forward")
            displayHint: Kirigami.DisplayHint.IconOnly
            enabled: page.canGoForward
            onTriggered: page.navigateForwardRequested()
        }
    ]

    header: Kirigami.InlineMessage {
        visible: helpContents.errorMessage.length > 0 || page.loadError.length > 0
        type: Kirigami.MessageType.Error
        text: helpContents.errorMessage.length > 0 ? helpContents.errorMessage : page.loadError
    }

    QQC2.SplitView {
        anchors.fill: parent
        orientation: page.width > Kirigami.Units.gridUnit * 40 ? Qt.Horizontal : Qt.Vertical

        ColumnLayout {
            QQC2.SplitView.preferredWidth: Kirigami.Units.gridUnit * 16
            QQC2.SplitView.preferredHeight: page.height * 0.3
            spacing: Kirigami.Units.smallSpacing

            Kirigami.SearchField {
                objectName: "helpFilter"
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.smallSpacing
                placeholderText: L10n.i18nc("@info:placeholder", "Find a help topic…")
                Accessible.name: L10n.i18nc("@label", "Find a help topic")
                onTextChanged: helpContents.filter = text
            }

            QQC2.ScrollView {
                id: contentsScroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                ListView {
                    id: contentsList
                    objectName: "helpContents"
                    width: contentsScroll.availableWidth
                    height: contentsScroll.availableHeight
                    model: helpContents
                    clip: true
                    reuseItems: true
                    keyNavigationEnabled: true
                    activeFocusOnTab: true
                    highlightMoveDuration: 0
                    currentIndex: helpContents.rowOf(page.shown)
                    Accessible.name: L10n.i18nc("@label", "Help contents")
                    delegate: QQC2.ItemDelegate {
                        id: row
                        required property int index
                        required property string title
                        required property url url
                        required property int depth
                        required property bool book
                        width: ListView.view.width
                        leftPadding: Kirigami.Units.largeSpacing + row.depth * Kirigami.Units.gridUnit
                        text: row.title
                        font.bold: row.book
                        enabled: !row.book
                        highlighted: ListView.isCurrentItem
                        onClicked: page.requested = row.url
                    }
                    Keys.onReturnPressed: {
                        const url = helpContents.urlAt(contentsList.currentIndex);
                        if (url.toString().length > 0)
                            page.requested = url;
                    }
                }
            }
        }

        // The view is created when the page is shown and destroyed when it
        // closes, which ends its web engine processes.
        Loader {
            id: viewLoader
            active: page.visible
            sourceComponent: Component {
                Item {
                    WebContent {
                        id: web
                        onActionRequested: (action, argument) => {
                            if (action === "lookup")
                                router.lookUp(argument);
                            else if (action === "help")
                                page.requested = helpContents.topic(argument);
                        }
                    }
                    Connections {
                        target: page
                        function onNavigateBackRequested() {
                            helpView.goBack();
                        }
                        function onNavigateForwardRequested() {
                            helpView.goForward();
                        }
                        function onNavigateTopicRequested(destination: url) {
                            if (helpView.url.toString() !== destination.toString())
                                helpView.url = destination;
                        }
                    }
                    Connections {
                        target: helpView
                        function onLoadingChanged(info: webEngineLoadingInfo) {
                            page.loading = helpView.loading;
                            if (info.status === WebEngineLoadingInfo.LoadSucceededStatus)
                                page.loadedUrl = info.url;
                            if (info.status === WebEngineLoadingInfo.LoadStartedStatus)
                                page.loadError = "";
                            if (info.status === WebEngineLoadingInfo.LoadFailedStatus) {
                                page.failedLoads += 1;
                                page.lastFailed = info.url;
                                page.loadError = L10n.i18nc("@info", "This help topic could not be opened: %1", info.url.toString());
                            }
                        }
                    }
                    WebEngineView {
                        id: helpView
                        objectName: "helpView"
                        anchors.fill: parent
                        profile: web.profile
                        Component.onCompleted: {
                            page.canGoBack = false;
                            page.canGoForward = false;
                            page.loadedUrl = "";
                            helpView.url = page.requested;
                        }
                        settings.javascriptEnabled: false
                        settings.localContentCanAccessRemoteUrls: false
                        settings.localContentCanAccessFileUrls: false
                        settings.javascriptCanOpenWindows: false
                        Accessible.name: L10n.i18nc("@label", "Help topic")
                        onNavigationRequested: (request) => web.handleNavigation(request, false)
                        onUrlChanged: {
                            page.shown = helpView.url;
                            page.updatingFromView = true;
                            page.requested = helpView.url;
                            page.updatingFromView = false;
                        }
                        onCanGoBackChanged: page.canGoBack = helpView.canGoBack
                        onCanGoForwardChanged: page.canGoForward = helpView.canGoForward
                        onTitleChanged: page.title = helpView.title.length > 0 ? L10n.i18nc("@title", "Help: %1", helpView.title) : L10n.i18nc("@title", "Help")
                    }
                }
            }
        }
    }
}
