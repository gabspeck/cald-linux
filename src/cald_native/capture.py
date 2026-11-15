"""Opt-in automatic lookup of text selected in other applications.

The original QUICKfind installed a Windows hook while the compact window was
open. Here the equivalent is the desktop's primary selection (select text, and
QUICKfind looks it up), when the session offers one to an unfocused window.
X11 does; Wayland compositors send selections only to the focused client, so
there the explicit clipboard lookup and a desktop shortcut remain the route.
"""

import os

from PySide6.QtCore import QObject, QTimer, Signal
from PySide6.QtGui import QClipboard, QGuiApplication


def capabilities():
    """What this session supports, in plain language, for the interface."""
    platform = QGuiApplication.platformName()
    session = os.environ.get("XDG_SESSION_TYPE", "")
    clipboard = QGuiApplication.clipboard()
    selection = clipboard.supportsSelection()
    if platform == "xcb":
        automatic = selection
        summary = ("Automatic lookup of selected text works in this X11 session." if selection
                   else "This X11 session offers no primary selection; copy text and use Look up clipboard.")
    elif platform.startswith("wayland"):
        automatic = False
        summary = ("Wayland does not let an unfocused window read text selected in other applications. "
                   "Copy the text and use Look up clipboard, or bind a desktop shortcut to 'cald-native --clipboard --quickfind'.")
    else:
        automatic = False
        summary = "Automatic lookup is not available on this display system; copy text and use Look up clipboard."
    return {"platform": platform, "session": session, "selection": selection, "automatic": automatic, "summary": summary}


class CaptureMonitor(QObject):
    """Turns new primary selections into lookups while enabled."""

    captured = Signal(str)

    def __init__(self, parent=None, clipboard=None):
        super().__init__(parent)
        self.clipboard = clipboard or QGuiApplication.clipboard()
        self.wanted = False      # the user's preference
        self.active = False      # a compact mode is showing
        self.last = ""
        self.delay = QTimer(self)
        # Selections change while the mouse is still dragging; wait for it to settle.
        self.delay.setSingleShot(True)
        self.delay.setInterval(350)
        self.delay.timeout.connect(self.emit_selection)
        self.clipboard.selectionChanged.connect(self.selection_changed)

    @property
    def enabled(self):
        return self.wanted and self.active

    def set_wanted(self, wanted):
        self.wanted = bool(wanted)

    def set_enabled(self, active):
        self.active = bool(active)
        if not self.enabled:
            self.delay.stop()

    def selection_changed(self):
        if not self.enabled:
            return
        # Ignore our own selections: selecting text in the dictionary must not
        # trigger another lookup of it.
        if self.clipboard.ownsSelection():
            return
        self.delay.start()

    def emit_selection(self):
        if not self.enabled or self.clipboard.ownsSelection():
            return
        from .window import lookup_text
        text = lookup_text(self.clipboard.text(QClipboard.Mode.Selection))
        if not text or len(text) > 256 or text == self.last:
            return
        self.last = text
        self.captured.emit(text)
