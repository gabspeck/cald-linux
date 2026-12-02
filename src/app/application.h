#pragma once

#include <QApplication>

#include "watchdog.h"

class Dictionary;
class QQmlApplicationEngine;
class QQuickWindow;

namespace cald::app {

using Application = Watched<QApplication>;

// Must run before the application object is constructed.
void initializeBeforeApplication();

// Cheap identity required before the single-instance check. A duplicate
// invocation must not initialize settings, colors, icons or the dictionary.
void setupIdentity(Application &app);

// About data, translation domain, window icon.
void setupApplication(Application &app);

// The desktop's icon theme, or Breeze where the desktop names none (other
// desktops, the offscreen platform). Without a theme every icon lookup
// searches all hicolor folders and fails. Part of setupApplication().
void applyIconTheme();

// Opens the configured dictionaries at launch: the CALD3 folder from
// `corpusOption` (--corpus), CALD_CORPUS or the saved folder, and the OED2
// source from `oedOption` (--oed), CALD_OED or the saved source. An OED2
// source given on the command line or in CALD_OED is active for this run, a
// CALD3 folder given that way likewise; otherwise the dictionary active when
// the application last quit. When that one cannot be reached and the other
// can, the other opens and Dictionary::notice says which source is missing.
void openDictionaries(Dictionary &dictionary, const QString &corpusOption, const QString &oedOption);

// Chooses the Qt Quick style and loads the main window. Returns the window,
// or nullptr when QML failed to load.
QQuickWindow *loadMainWindow(QQmlApplicationEngine &engine);

}
