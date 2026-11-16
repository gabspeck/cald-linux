pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import QtQuick.Pdf
import org.kde.kirigami as Kirigami
import io.gabriels.cald3.services

// The study pages: the original's topics and the chosen PDF, with page
// navigation, zoom and print. The document is read again when the page
// reopens, so a closed page holds no copy of it.
Kirigami.Page {
    id: page
    objectName: "studyPage"
    title: study.title.length > 0 ? L10n.i18nc("@title", "Study Pages: %1", study.title) : L10n.i18nc("@title", "Study Pages")
    padding: 0

    final readonly property alias browser: study
    final readonly property alias view: pdfView
    final readonly property alias pdf: pdfDocument

    StudyBrowser {
        id: study
    }

    PageRouter {
        onStudyShown: (group, row) => {
            if (group >= 0 || study.currentRow < 0)
                study.open(group, row);
        }
    }

    onVisibleChanged: {
        if (!visible)
            study.close();
        else if (study.currentRow >= 0 && study.document.toString().length === 0)
            study.openRow(study.currentRow);
    }

    actions: [
        Kirigami.Action {
            objectName: "studyPrevious"
            icon.name: "go-up"
            text: L10n.i18nc("@action", "Previous Page")
            displayHint: Kirigami.DisplayHint.IconOnly
            enabled: pdfView.currentPage > 0
            onTriggered: pdfView.goToPage(pdfView.currentPage - 1)
        },
        Kirigami.Action {
            objectName: "studyNext"
            icon.name: "go-down"
            text: L10n.i18nc("@action", "Next Page")
            displayHint: Kirigami.DisplayHint.IconOnly
            enabled: pdfView.currentPage + 1 < pdfDocument.pageCount
            onTriggered: pdfView.goToPage(pdfView.currentPage + 1)
        },
        Kirigami.Action {
            objectName: "studyZoomOut"
            icon.name: "zoom-out"
            text: L10n.i18nc("@action", "Zoom Out")
            displayHint: Kirigami.DisplayHint.IconOnly
            enabled: pdfView.renderScale > 0.3
            onTriggered: pdfView.renderScale = Math.max(0.25, pdfView.renderScale / 1.25)
        },
        Kirigami.Action {
            objectName: "studyZoomIn"
            icon.name: "zoom-in"
            text: L10n.i18nc("@action", "Zoom In")
            displayHint: Kirigami.DisplayHint.IconOnly
            enabled: pdfView.renderScale < 4
            onTriggered: pdfView.renderScale = Math.min(4, pdfView.renderScale * 1.25)
        },
        Kirigami.Action {
            objectName: "studyFitWidth"
            icon.name: "zoom-fit-width"
            text: L10n.i18nc("@action", "Fit Width")
            displayHint: Kirigami.DisplayHint.IconOnly
            enabled: pdfDocument.pageCount > 0
            onTriggered: pdfView.scaleToWidth(pdfView.width, pdfView.height)
        },
        Kirigami.Action {
            objectName: "studyPrint"
            icon.name: "document-print"
            text: L10n.i18nc("@action", "Print…")
            enabled: pdfDocument.pageCount > 0
            onTriggered: study.print()
        }
    ]

    header: Kirigami.InlineMessage {
        objectName: "studyError"
        visible: study.errorMessage.length > 0
        type: Kirigami.MessageType.Error
        text: study.errorMessage
    }

    PdfDocument {
        id: pdfDocument
        source: study.document
    }

    QQC2.SplitView {
        anchors.fill: parent
        orientation: page.width > Kirigami.Units.gridUnit * 40 ? Qt.Horizontal : Qt.Vertical

        QQC2.ScrollView {
            id: topicScroll
            QQC2.SplitView.preferredWidth: Kirigami.Units.gridUnit * 15
            QQC2.SplitView.preferredHeight: page.height * 0.3
            ListView {
                id: topics
                objectName: "studyTopics"
                width: topicScroll.availableWidth
                height: topicScroll.availableHeight
                model: study
                clip: true
                keyNavigationEnabled: true
                activeFocusOnTab: true
                highlightMoveDuration: 0
                currentIndex: study.currentRow
                Accessible.name: L10n.i18nc("@label", "Study topics")
                section.property: "section"
                section.delegate: Kirigami.ListSectionHeader {
                    required property string section
                    width: ListView.view.width
                    text: section
                }
                delegate: QQC2.ItemDelegate {
                    id: topic
                    required property int index
                    required property string title
                    width: ListView.view.width
                    text: topic.title
                    highlighted: topic.index === study.currentRow
                    onClicked: study.openRow(topic.index)
                }
                Keys.onReturnPressed: study.openRow(topics.currentIndex)
            }
        }

        ColumnLayout {
            spacing: 0
            RowLayout {
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.smallSpacing
                visible: pdfDocument.pageCount > 0
                QQC2.Label {
                    text: L10n.i18nc("@label:spinbox", "Page:")
                }
                QQC2.SpinBox {
                    id: pageBox
                    objectName: "studyPageNumber"
                    from: 1
                    to: Math.max(1, pdfDocument.pageCount)
                    value: pdfView.currentPage + 1
                    Accessible.name: L10n.i18nc("@label", "Study page number")
                    onValueModified: pdfView.goToPage(pageBox.value - 1)
                }
                QQC2.Label {
                    text: L10n.i18nc("@label page count", "of %1", pdfDocument.pageCount)
                }
                Item {
                    Layout.fillWidth: true
                }
                QQC2.Label {
                    objectName: "studyZoom"
                    text: L10n.i18nc("@label zoom percentage", "%1%", Math.round(pdfView.renderScale * 100))
                    color: Kirigami.Theme.disabledTextColor
                }
            }

            PdfMultiPageView {
                id: pdfView
                objectName: "studyView"
                Layout.fillWidth: true
                Layout.fillHeight: true
                document: pdfDocument
                Accessible.name: L10n.i18nc("@label", "Study document")
            }
        }
    }
}
