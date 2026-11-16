#include "preferences.h"

#include "cald3settings.h"

namespace {

// Saves the file at once after a change, so nothing is lost on exit.
void save()
{
    Settings::self()->save();
}

}

Preferences::Preferences(QObject *parent)
    : QObject(parent)
{
    // Any change of the settings, from here or elsewhere, updates bindings.
    connect(Settings::self(), &KCoreConfigSkeleton::configChanged, this, &Preferences::changed);
}

qreal Preferences::scaleFor(int textSize)
{
    switch (textSize) {
    case Settings::EnumTextSize::Small:
        return 0.9;
    case Settings::EnumTextSize::Large:
        return 1.25;
    default:
        return 1.0;
    }
}

int Preferences::textSize() const
{
    return Settings::textSize();
}
void Preferences::setTextSize(int size)
{
    Settings::setTextSize(qBound(0, size, 2));
    save();
}
int Preferences::colorScheme() const
{
    return Settings::colorScheme();
}
void Preferences::setColorScheme(int scheme)
{
    Settings::setColorScheme(qBound(0, scheme, 2));
    save();
}
bool Preferences::showMenuBar() const
{
    return Settings::showMenuBar();
}
void Preferences::setShowMenuBar(bool show)
{
    Settings::setShowMenuBar(show);
    save();
}
int Preferences::autoplay() const
{
    return Settings::autoplay();
}
void Preferences::setAutoplay(int autoplay)
{
    Settings::setAutoplay(qBound(0, autoplay, 2));
    save();
}
bool Preferences::showPhonetics() const
{
    return Settings::showPhonetics();
}
void Preferences::setShowPhonetics(bool show)
{
    Settings::setShowPhonetics(show);
    save();
}
bool Preferences::showUkSpeakers() const
{
    return Settings::showUkSpeakers();
}
void Preferences::setShowUkSpeakers(bool show)
{
    Settings::setShowUkSpeakers(show);
    save();
}
bool Preferences::showUsSpeakers() const
{
    return Settings::showUsSpeakers();
}
void Preferences::setShowUsSpeakers(bool show)
{
    Settings::setShowUsSpeakers(show);
    save();
}
bool Preferences::showMicrophones() const
{
    return Settings::showMicrophones();
}
void Preferences::setShowMicrophones(bool show)
{
    Settings::setShowMicrophones(show);
    save();
}
bool Preferences::showGrammar() const
{
    return Settings::showGrammar();
}
void Preferences::setShowGrammar(bool show)
{
    Settings::setShowGrammar(show);
    save();
}
bool Preferences::showIrregularEndings() const
{
    return Settings::showIrregularEndings();
}
void Preferences::setShowIrregularEndings(bool show)
{
    Settings::setShowIrregularEndings(show);
    save();
}
bool Preferences::showSmart() const
{
    return Settings::showSmart();
}
void Preferences::setShowSmart(bool show)
{
    Settings::setShowSmart(show);
    save();
}
bool Preferences::showOtherButtons() const
{
    return Settings::showOtherButtons();
}
void Preferences::setShowOtherButtons(bool show)
{
    Settings::setShowOtherButtons(show);
    save();
}
QString Preferences::corpusFolder() const
{
    return Settings::corpusFolder();
}

void Preferences::restoreDefaults()
{
    const QString folder = Settings::corpusFolder();
    Settings::self()->setDefaults();
    Settings::setCorpusFolder(folder); // the dictionary folder is not a display preference
    Settings::self()->save();
}
