pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import io.gabriels.cald3.services

// Pronunciation practice for one word, opened from an entry's microphone
// icon. Closing the page stops capture and deletes the recording.
Kirigami.Page {
    id: page
    objectName: "practicePage"
    title: L10n.i18nc("@title", "Practise Pronunciation")

    final readonly property alias session: practice


    onVisibleChanged: {
        if (!visible)
            practice.close();
    }

    PageRouter {
        onPracticeShown: (word, ukPath, usPath) => practice.begin(word, ukPath, usPath)
    }

    PracticeSession {
        id: practice
        onWordChanged: recordButton.forceActiveFocus(Qt.OtherFocusReason)
    }

    AudioControl {
        id: audioControl
    }

    header: ColumnLayout {
        spacing: 0
        Kirigami.InlineMessage {
            objectName: "practiceMessage"
            Layout.fillWidth: true
            visible: practice.message.length > 0
            type: Kirigami.MessageType.Warning
            text: practice.message
        }
        Kirigami.InlineMessage {
            objectName: "practiceAudioMessage"
            Layout.fillWidth: true
            visible: AudioPlayer.errorMessage.length > 0
            type: Kirigami.MessageType.Warning
            showCloseButton: true
            text: AudioPlayer.errorMessage
            onVisibleChanged: if (!visible) audioControl.clearError()
        }
    }

    ColumnLayout {
        anchors.centerIn: parent
        width: Math.min(parent.width - Kirigami.Units.gridUnit * 2, Kirigami.Units.gridUnit * 24)
        spacing: Kirigami.Units.largeSpacing

        Kirigami.Heading {
            objectName: "practiceWord"
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: practice.word
        }

        QQC2.Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: L10n.i18nc("@info", "Listen to the dictionary’s pronunciation, record yourself saying the word, then listen to compare.")
        }

        Kirigami.FormLayout {
            Layout.fillWidth: true

            RowLayout {
                Kirigami.FormData.label: L10n.i18nc("@label", "Dictionary:")
                QQC2.Button {
                    objectName: "testUk"
                    text: L10n.i18nc("@action:button", "Test UK")
                    icon.name: "audio-volume-high"
                    enabled: practice.hasUk && !practice.recording
                    Accessible.description: L10n.i18nc("@info:tooltip", "Play the British pronunciation")
                    onClicked: practice.testUk()
                }
                QQC2.Button {
                    objectName: "testUs"
                    text: L10n.i18nc("@action:button", "Test US")
                    icon.name: "audio-volume-high"
                    enabled: practice.hasUs && !practice.recording
                    Accessible.description: L10n.i18nc("@info:tooltip", "Play the American pronunciation")
                    onClicked: practice.testUs()
                }
            }

            RowLayout {
                Kirigami.FormData.label: L10n.i18nc("@label", "Your voice:")
                QQC2.Button {
                    id: recordButton
                    objectName: "record"
                    text: L10n.i18nc("@action:button", "Record")
                    icon.name: "media-record"
                    checkable: true
                    checked: practice.recording
                    enabled: practice.microphone.length > 0 || practice.recording
                    Accessible.description: L10n.i18nc("@info:tooltip", "Record for up to ten seconds")
                    onClicked: practice.record()
                }
                QQC2.Button {
                    objectName: "stop"
                    text: L10n.i18nc("@action:button", "Stop")
                    icon.name: "media-playback-stop"
                    enabled: practice.recording
                    onClicked: practice.stop()
                }
                QQC2.Button {
                    objectName: "listen"
                    text: L10n.i18nc("@action:button", "Listen")
                    icon.name: "media-playback-start"
                    enabled: practice.canListen
                    Accessible.description: L10n.i18nc("@info:tooltip", "Play your recording")
                    onClicked: practice.listen()
                }
            }

            QQC2.Label {
                objectName: "microphoneLabel"
                Kirigami.FormData.label: L10n.i18nc("@label", "Microphone:")
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: practice.recording ? L10n.i18nc("@info", "Recording from %1. Recording stops after ten seconds.", practice.microphone)
                    : practice.microphone.length > 0 ? practice.microphone
                    : L10n.i18nc("@info", "No microphone is connected. Connect one to record.")
            }
        }
    }
}
