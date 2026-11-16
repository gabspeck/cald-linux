pragma ComponentBehavior: Bound

import QtQuick
import org.kde.kirigamiaddons.formcard as FormCard
import io.gabriels.cald3.services

FormCard.FormCardPage {
    title: L10n.i18nc("@title", "Entry Content")
    objectName: "entrySettings"

    Preferences { id: preferences }

    FormCard.FormHeader { title: L10n.i18nc("@title:group", "Show in Entries") }
    FormCard.FormCard {
        FormCard.FormSwitchDelegate {
            objectName: "phoneticsSetting"
            text: L10n.i18nc("@option:check", "Phonetics")
            checked: preferences.showPhonetics
            onToggled: preferences.showPhonetics = checked
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormSwitchDelegate {
            text: L10n.i18nc("@option:check", "UK pronunciation buttons")
            checked: preferences.showUkSpeakers
            onToggled: preferences.showUkSpeakers = checked
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormSwitchDelegate {
            text: L10n.i18nc("@option:check", "US pronunciation buttons")
            checked: preferences.showUsSpeakers
            onToggled: preferences.showUsSpeakers = checked
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormSwitchDelegate {
            text: L10n.i18nc("@option:check", "Pronunciation practice buttons")
            checked: preferences.showMicrophones
            onToggled: preferences.showMicrophones = checked
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormSwitchDelegate {
            text: L10n.i18nc("@option:check", "Grammar labels")
            checked: preferences.showGrammar
            onToggled: preferences.showGrammar = checked
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormSwitchDelegate {
            text: L10n.i18nc("@option:check", "Irregular word endings")
            checked: preferences.showIrregularEndings
            onToggled: preferences.showIrregularEndings = checked
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormSwitchDelegate {
            text: L10n.i18nc("@option:check", "SMART thesaurus panels")
            checked: preferences.showSmart
            onToggled: preferences.showSmart = checked
        }
        FormCard.FormDelegateSeparator {}
        FormCard.FormSwitchDelegate {
            text: L10n.i18nc("@option:check", "Other supplements")
            description: L10n.i18nc("@info", "Collocations, learner errors, extra examples, usage notes, word building and verb endings.")
            checked: preferences.showOtherButtons
            onToggled: preferences.showOtherButtons = checked
        }
    }
}
