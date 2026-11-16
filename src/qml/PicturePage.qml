pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import io.gabriels.cald3.services

// The picture dictionary: every picture with its thumbnail, the picture with
// labelled hotspots (reachable with Tab), and the meaning of the hotspot
// chosen, as the original's Picture Look Up showed it. The picture stays
// open while its words are looked up.
Kirigami.Page {
    id: page
    objectName: "picturePage"
    title: L10n.i18nc("@title", "Picture Dictionary")
    padding: 0

    final readonly property alias browser: pictures
    readonly property alias lookupController: lookupEntries



    function showInDictionary() {
        if (pictures.lookupSense.length > 0)
            router.openEntry(pictures.lookupEntry, pictures.lookupSense, pictures.lookupSense, pictures.lookupSense);
    }

    // Requests to the main window.
    PageRouter {
        id: router
        onPictureShown: (tocRow, area) => {
            if (tocRow >= 0 || pictures.tocRow < 0)
                pictures.reveal(tocRow, area);
        }
    }

    actions: [
        Kirigami.Action {
            objectName: "pictureBack"
            icon.name: "go-previous"
            text: L10n.i18nc("@action", "Previous Picture")
            displayHint: Kirigami.DisplayHint.IconOnly
            enabled: pictures.canGoBack
            onTriggered: pictures.back()
        },
        Kirigami.Action {
            objectName: "pictureForward"
            icon.name: "go-next"
            text: L10n.i18nc("@action", "Next Picture")
            displayHint: Kirigami.DisplayHint.IconOnly
            enabled: pictures.canGoForward
            onTriggered: pictures.forward()
        },
        Kirigami.Action {
            objectName: "picturePrint"
            icon.name: "document-print"
            text: L10n.i18nc("@action", "Print Picture…")
            enabled: pictures.image.length > 0
            onTriggered: output.printPicture(pictures)
        }
    ]

    PictureBrowser {
        id: pictures
        onLookedUp: lookupEntries.openSense(pictures.lookupEntry, pictures.lookupSense, pictures.lookupTitle)
    }
    OutputControl { id: output; objectName: "outputControl" }

    header: Kirigami.InlineMessage {
        objectName: "pictureError"
        visible: pictures.errorMessage.length > 0 || output.errorMessage.length > 0
        type: Kirigami.MessageType.Error
        text: output.errorMessage.length > 0 ? output.errorMessage : pictures.errorMessage
    }

    QQC2.SplitView {
        anchors.fill: parent
        orientation: page.width > Kirigami.Units.gridUnit * 40 ? Qt.Horizontal : Qt.Vertical

        ColumnLayout {
            QQC2.SplitView.preferredWidth: Kirigami.Units.gridUnit * 14
            QQC2.SplitView.preferredHeight: page.height * 0.3
            QQC2.SplitView.minimumWidth: Kirigami.Units.gridUnit * 9
            spacing: Kirigami.Units.smallSpacing

            Kirigami.SearchField {
                id: filterField
                objectName: "pictureFilter"
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.smallSpacing
                placeholderText: L10n.i18nc("@info:placeholder", "Find a picture…")
                Accessible.name: L10n.i18nc("@label", "Find a picture")
                text: pictures.filter
                onTextChanged: pictures.filter = text
            }

            QQC2.ScrollView {
                id: listScroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                ListView {
                    id: pictureList
                    objectName: "pictureList"
                    width: listScroll.availableWidth
                    height: listScroll.availableHeight
                    model: pictures
                    reuseItems: true
                    clip: true
                    keyNavigationEnabled: true
                    activeFocusOnTab: true
                    highlightMoveDuration: 0
                    currentIndex: pictures.currentRow
                    Accessible.name: L10n.i18nc("@label", "Pictures")
                    delegate: QQC2.ItemDelegate {
                        id: row
                        required property int index
                        required property string title
                        required property string thumbnail
                        width: ListView.view.width
                        height: Kirigami.Units.gridUnit * 3
                        highlighted: row.index === pictures.currentRow
                        text: row.title
                        Accessible.name: row.title
                        contentItem: RowLayout {
                            spacing: Kirigami.Units.largeSpacing
                            Image {
                                Layout.preferredWidth: Kirigami.Units.gridUnit * 2.5
                                Layout.preferredHeight: Kirigami.Units.gridUnit * 2.5
                                source: row.thumbnail
                                sourceSize.width: Kirigami.Units.gridUnit * 2.5
                                sourceSize.height: Kirigami.Units.gridUnit * 2.5
                                fillMode: Image.PreserveAspectFit
                                asynchronous: true
                            }
                            QQC2.Label {
                                Layout.fillWidth: true
                                text: row.title
                                elide: Text.ElideRight
                                color: row.highlighted ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                            }
                        }
                        onClicked: pictures.openRow(row.index)
                    }
                    Keys.onReturnPressed: pictures.openRow(pictureList.currentIndex)
                }
            }
        }

        ColumnLayout {
            spacing: Kirigami.Units.smallSpacing
            QQC2.SplitView.fillWidth: true

            Kirigami.Heading {
                objectName: "pictureTitle"
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.largeSpacing
                wrapMode: Text.Wrap
                text: pictures.title
            }

            QQC2.Label {
                Layout.fillWidth: true
                Layout.leftMargin: Kirigami.Units.largeSpacing
                Layout.rightMargin: Kirigami.Units.largeSpacing
                wrapMode: Text.Wrap
                visible: pictures.areas.count > 0
                color: Kirigami.Theme.disabledTextColor
                text: L10n.i18nc("@info", "Click a part of the picture, or press Tab to move between its labelled parts, to look up the word.")
            }

            QQC2.ScrollView {
                id: pictureScroll
                Layout.fillWidth: true
                Layout.fillHeight: true

                Flickable {
                    id: pictureFlick
                    // Large pictures are shown smaller to fit; small ones as they are.
                    readonly property real fit: pictures.imageWidth > 0 ? Math.min(1, (pictureScroll.availableWidth - 2 * Kirigami.Units.largeSpacing) / pictures.imageWidth) : 1
                    contentWidth: Math.max(width, canvas.width + 2 * Kirigami.Units.largeSpacing)
                    contentHeight: canvas.height + 2 * Kirigami.Units.largeSpacing
                    clip: true

                    Item {
                        id: canvas
                        objectName: "pictureCanvas"
                        x: Math.max(Kirigami.Units.largeSpacing, (pictureFlick.width - width) / 2)
                        y: Kirigami.Units.largeSpacing
                        width: pictures.imageWidth * pictureFlick.fit
                        height: pictures.imageHeight * pictureFlick.fit

                        Image {
                            objectName: "pictureImage"
                            anchors.fill: parent
                            source: pictures.image
                            sourceSize.width: pictures.imageWidth
                            sourceSize.height: pictures.imageHeight
                            asynchronous: true
                            fillMode: Image.PreserveAspectFit
                            Accessible.role: Accessible.Graphic
                            Accessible.name: pictures.title
                        }

                        // Clicks anywhere on the picture: the hotspot under the
                        // pointer, else the picture's own word. (Hotspot items
                        // above take keyboard focus, not the mouse.)
                        MouseArea {
                            objectName: "pictureClick"
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: (mouse) => pictures.activateAt(mouse.x / pictureFlick.fit, mouse.y / pictureFlick.fit)
                        }

                        Repeater {
                            model: pictures.areas
                            delegate: Item {
                                id: hotspot
                                required property int index
                                required property string areaId
                                required property string title
                                required property real areaX
                                required property real areaY
                                required property real areaWidth
                                required property real areaHeight
                                required property bool target
                                readonly property bool outlined: hotspot.activeFocus || pictures.focusArea === hotspot.areaId
                                x: hotspot.areaX * pictureFlick.fit
                                y: hotspot.areaY * pictureFlick.fit
                                width: hotspot.areaWidth * pictureFlick.fit
                                height: hotspot.areaHeight * pictureFlick.fit
                                activeFocusOnTab: hotspot.target
                                Accessible.role: Accessible.Button
                                Accessible.name: hotspot.title
                                Accessible.focusable: hotspot.target
                                Accessible.onPressAction: pictures.activate(hotspot.index)
                                Keys.onReturnPressed: pictures.activate(hotspot.index)
                                Keys.onEnterPressed: pictures.activate(hotspot.index)
                                Keys.onSpacePressed: pictures.activate(hotspot.index)
                                onActiveFocusChanged: {
                                    if (hotspot.activeFocus) {
                                        const top = canvas.y + hotspot.y;
                                        if (top < pictureFlick.contentY || top + hotspot.height > pictureFlick.contentY + pictureFlick.height)
                                            pictureFlick.contentY = Math.max(0, top - Kirigami.Units.gridUnit);
                                    }
                                }

                                Rectangle {
                                    anchors.fill: parent
                                    anchors.margins: -2
                                    visible: hotspot.outlined
                                    color: "transparent"
                                    radius: Kirigami.Units.cornerRadius
                                    border.width: 2
                                    border.color: hotspot.activeFocus ? Kirigami.Theme.focusColor : Kirigami.Theme.highlightColor
                                }
                                QQC2.Label {
                                    anchors.top: parent.bottom
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    visible: hotspot.activeFocus
                                    text: hotspot.title
                                    padding: Kirigami.Units.smallSpacing
                                    background: Rectangle {
                                        color: Kirigami.Theme.backgroundColor
                                        border.color: Kirigami.Theme.focusColor
                                        radius: Kirigami.Units.cornerRadius
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        ColumnLayout {
            objectName: "pictureLookup"
            visible: pictures.lookupSense.length > 0
            QQC2.SplitView.preferredWidth: Kirigami.Units.gridUnit * 20
            QQC2.SplitView.preferredHeight: page.height * 0.35
            spacing: Kirigami.Units.smallSpacing

            RowLayout {
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.smallSpacing
                Kirigami.Heading {
                    Layout.fillWidth: true
                    level: 3
                    elide: Text.ElideRight
                    text: L10n.i18nc("@title", "Picture Look Up")
                }
                QQC2.Button {
                    objectName: "showInDictionary"
                    icon.name: "accessories-dictionary"
                    text: L10n.i18nc("@action:button", "Show in Dictionary")
                    onClicked: page.showInDictionary()
                }
            }

            QQC2.ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Flickable {
                    id: lookupFlick
                    contentWidth: width
                    contentHeight: lookupView.implicitHeight
                    boundsBehavior: Flickable.StopAtBounds
                    clip: true
                    EntryView {
                        id: lookupView
                        objectName: "pictureLookupView"
                        width: lookupFlick.width
                        height: implicitHeight
                        viewportTop: lookupFlick.contentY
                        viewportHeight: lookupFlick.height
                        textColor: Kirigami.Theme.textColor
                        contextColor: Kirigami.Theme.alternateBackgroundColor
                        focusColor: Kirigami.Theme.focusColor
                        selectionColor: Kirigami.Theme.highlightColor
                        selectedTextColor: Kirigami.Theme.highlightedTextColor
                        Accessible.name: L10n.i18nc("@label", "Meaning of the chosen part of the picture")
                        onLookupRequested: (text) => router.lookUp(text)
                    }
                }
            }
        }
    }

    EntryController {
        id: lookupEntries
        objectName: "pictureLookupController"
        discovery: true
        view: lookupView
        flickable: lookupFlick
        textColor: Kirigami.Theme.textColor
        mutedColor: Kirigami.Theme.disabledTextColor
        accentColor: Kirigami.Theme.neutralTextColor
        linkColor: Kirigami.Theme.linkColor
        font: Kirigami.Theme.defaultFont
        onEntryRequested: (entryId, focus) => router.openEntry(entryId, focus, focus, focus)
        onCategoryRequested: (code, also) => router.openCategory(code, also)
        onPictureRequested: (tocRow, area) => pictures.open(tocRow, area)
    }
}
