#pragma once

#include <QApplication>

#include "watchdog.h"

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

// Chooses the Qt Quick style and loads the main window. Returns the window,
// or nullptr when QML failed to load.
QQuickWindow *loadMainWindow(QQmlApplicationEngine &engine);

}
