import QtQuick
import org.kde.kirigamiaddons.formcard as FormCard
import io.gabriels.cald3.services

// FormCard uses KAboutData, including the original content acknowledgments.
// With an OED2 source configured, its acknowledgment follows.
FormCard.AboutPage {
    objectName: "aboutPage"

    FormCard.FormHeader {
        visible: Dictionary.hasOed
        title: L10n.i18nc("@title:group", "Oxford English Dictionary")
    }
    FormCard.FormCard {
        visible: Dictionary.hasOed
        FormCard.FormTextDelegate {
            objectName: "oedAcknowledgment"
            text: L10n.i18nc("@info", "The Oxford English Dictionary, Second Edition, on CD-ROM")
            description: Dictionary.oedDiscVersion === "unrecognized"
                ? L10n.i18nc("@info", "© Oxford University Press 1989, 1992. Read from your own copy of the disc (a version this application does not recognize); this application contains none of its content.")
                : Dictionary.oedDiscVersion.length > 0
                ? L10n.i18nc("@info", "Version %1. © Oxford University Press 1989, 1992. Read from your own copy of the disc; this application contains none of its content.", Dictionary.oedDiscVersion)
                : L10n.i18nc("@info", "© Oxford University Press 1989, 1992. Read from your own copy of the disc; this application contains none of its content.")
        }
    }
}
