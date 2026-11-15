"""A global lookup shortcut through the desktop portal (GlobalShortcuts).

The shortcut runs the same lookup as `cald-native --clipboard --quickfind`:
copy a word anywhere, press the key, and QUICKfind shows it. The portal only
reports that the key was pressed; the text still comes from the clipboard.

PySide's QtDBus cannot marshal the portal's a(sa{sv}) argument, so this uses
jeepney on a background thread. Portal requests answer through a Response
signal on a request object whose path is known in advance; the match is added
before the call so a fast reply cannot be missed.
"""

import queue
import secrets
import threading

from PySide6.QtCore import QObject, Qt, Signal

SHORTCUT_ID = "lookup-clipboard"
DESCRIPTION = "Look up the clipboard in QUICKfind"
PREFERRED_TRIGGER = "CTRL+ALT+l"
APP_ID = "cald-native"
PORTAL_PATH = "/org/freedesktop/portal/desktop"
PORTAL_NAME = "org.freedesktop.portal.Desktop"
INTERFACE = "org.freedesktop.portal.GlobalShortcuts"
NEEDS_ENTRY = ("The desktop grants global shortcuts only to installed applications. Install CALD3's "
               "desktop entry (Preferences → Install desktop entry, or 'cald-native --install-desktop-entry') "
               "and turn the shortcut on again.")
FALLBACK = ("Bind the command 'cald-native --clipboard --quickfind' to a key in your desktop's "
            "keyboard settings instead.")


class PortalError(Exception):
    pass


class GlobalShortcut(QObject):
    """Registers the lookup shortcut while enabled.

    state(kind, text): kind is "off", "registering", "registered",
    "unavailable", "needs-entry", "denied" or "error"; text is for the user.
    """

    activated = Signal()
    state = Signal(str, str)
    _activated = Signal()
    _state = Signal(str, str)

    def __init__(self, parent=None, bus="SESSION", timeout=120):
        super().__init__(parent)
        self.bus = bus
        self.timeout = timeout          # how long to wait for a portal answer (a dialog may be open)
        self.current = ("off", "")
        self.trigger = ""
        self._thread = None
        self._stop = threading.Event()
        # Emitted from the worker thread, delivered on the object's thread.
        self._activated.connect(self.activated, Qt.ConnectionType.QueuedConnection)
        self._state.connect(self._set_state, Qt.ConnectionType.QueuedConnection)

    @property
    def running(self):
        return self._thread is not None and self._thread.is_alive()

    FAILED = ("unavailable", "needs-entry", "denied", "error")

    def set_enabled(self, enabled):
        """Start when off; stop when disabled. A failure stays until retry(),
        so reapplying preferences does not ask the desktop again."""
        if enabled and self.current[0] == "off":
            self.start()
        elif not enabled and (self.running or self.current[0] != "off"):
            self.stop()

    def start(self):
        self._stop.clear()
        self._set_state("registering", "Registering the global shortcut with the desktop…")
        self._thread = threading.Thread(target=self._run, name="cald-global-shortcut", daemon=True)
        self._thread.start()

    def stop(self, wait=2.0):
        self._stop.set()
        thread, self._thread = self._thread, None
        if thread is not None:
            thread.join(wait)
        self._set_state("off", "")

    def _set_state(self, kind, text):
        if self._stop.is_set() and kind != "off":
            return
        self.current = (kind, text)
        self.state.emit(kind, text)

    # Worker thread ---------------------------------------------------------

    def _run(self):
        try:
            from jeepney import DBusAddress, DBusErrorResponse, HeaderFields, MatchRule, Properties, message_bus, new_method_call
            from jeepney.io.threading import DBusRouter, Proxy, open_dbus_connection
        except ImportError:
            self._state.emit("unavailable", "Global shortcuts need the jeepney package. " + FALLBACK)
            return
        try:
            connection = open_dbus_connection(bus=self.bus)
        except Exception:
            self._state.emit("unavailable", "No desktop session bus is available. " + FALLBACK)
            return
        portal = DBusAddress(PORTAL_PATH, bus_name=PORTAL_NAME, interface=INTERFACE)
        session = None
        registered = False
        try:
            with connection, DBusRouter(connection) as router:
                bus = Proxy(message_bus, router)
                try:
                    version = router.send_and_get_reply(Properties(portal).get("version"), timeout=5)
                    if version.header.message_type.name == "error":
                        raise DBusErrorResponse(version)
                except Exception:
                    self._state.emit("unavailable", "This desktop offers no global shortcut service. " + FALLBACK)
                    return
                registered = self._register_app_id(router, new_method_call, DBusAddress)
                events = queue.Queue()
                for member in ("Activated", "ShortcutsChanged"):
                    rule = MatchRule(type="signal", interface=INTERFACE, member=member, path=PORTAL_PATH)
                    bus.AddMatch(rule)
                    router.filter(rule, queue=events, bufsize=64)
                sender = router.unique_name.lstrip(":").replace(".", "_")

                def request(method, signature, make_body):
                    token = "cald_" + secrets.token_hex(6)
                    path = f"{PORTAL_PATH}/request/{sender}/{token}"
                    rule = MatchRule(type="signal", interface="org.freedesktop.portal.Request", member="Response", path=path)
                    bus.AddMatch(rule)
                    with router.filter(rule) as responses:
                        reply = router.send_and_get_reply(new_method_call(portal, method, signature, make_body(token)), timeout=10)
                        if reply.header.message_type.name == "error":
                            raise PortalError(f"{method} failed: {reply.body[0] if reply.body else reply.header.fields}")
                        while True:
                            if self._stop.is_set():
                                return None
                            try:
                                code, results = responses.get(timeout=.25).body
                                return code, results
                            except queue.Empty:
                                continue

                created = request("CreateSession", "a{sv}", lambda token: (
                    {"handle_token": ("s", token), "session_handle_token": ("s", "cald_" + secrets.token_hex(6))},))
                if created is None:
                    return
                code, results = created
                if code != 0:
                    self._refused(code)
                    return
                session = results["session_handle"][1]
                shortcuts = [(SHORTCUT_ID, {"description": ("s", DESCRIPTION), "preferred_trigger": ("s", PREFERRED_TRIGGER)})]
                bound = request("BindShortcuts", "oa(sa{sv})sa{sv}", lambda token: (
                    session, shortcuts, "", {"handle_token": ("s", token)}))
                if bound is None:
                    return
                code, results = bound
                if code != 0:
                    self._refused(code)
                    return
                self._report_trigger(results.get("shortcuts", ("", []))[1])
                while not self._stop.is_set():
                    try:
                        message = events.get(timeout=.25)
                    except queue.Empty:
                        continue
                    member = message.header.fields.get(HeaderFields.member)
                    if member == "Activated":
                        handle, shortcut_id = message.body[0], message.body[1]
                        if handle == session and shortcut_id == SHORTCUT_ID:
                            self._activated.emit()
                    elif member == "ShortcutsChanged" and message.body[0] == session:
                        self._report_trigger(message.body[1])
                # The portal ends the session when asked, or when the connection closes.
                close = new_method_call(DBusAddress(session, bus_name=PORTAL_NAME, interface="org.freedesktop.portal.Session"), "Close")
                try:
                    router.send_and_get_reply(close, timeout=2)
                except Exception:
                    pass
        except PortalError as error:
            if not registered:
                self._state.emit("needs-entry", NEEDS_ENTRY)
                return
            self._state.emit("error", f"The global shortcut could not be registered ({error}). " + FALLBACK)
        except Exception as error:  # the bus went away, a malformed reply, …
            if not self._stop.is_set():
                self._state.emit("error", f"The global shortcut stopped working ({error}). " + FALLBACK)

    def _register_app_id(self, router, new_method_call, DBusAddress):
        """Tie this connection to the desktop entry, as Qt does for its own.

        Without an installed cald-native.desktop the portal refuses; the
        shortcut then works under an empty application name."""
        registry = DBusAddress(PORTAL_PATH, bus_name=PORTAL_NAME,
                               interface="org.freedesktop.host.portal.Registry")
        try:
            reply = router.send_and_get_reply(new_method_call(registry, "Register", "sa{sv}", (APP_ID, {})), timeout=5)
        except Exception:
            return False
        return reply.header.message_type.name != "error"

    def _refused(self, code):
        if code == 1:
            self._state.emit("denied", "The global shortcut was declined. " + FALLBACK)
        else:
            self._state.emit("denied", "The desktop refused the global shortcut. " + FALLBACK)

    def _report_trigger(self, shortcuts):
        trigger = ""
        for shortcut_id, properties in shortcuts:
            if shortcut_id == SHORTCUT_ID:
                trigger = properties.get("trigger_description", ("s", ""))[1]
        self.trigger = trigger
        if trigger:
            text = f"Global shortcut: {trigger}. Copy a word anywhere, then press it to look it up in QUICKfind."
        else:
            text = (f"The global shortcut “{DESCRIPTION}” is registered but has no key yet. "
                    "Assign one in your desktop's keyboard settings (see Help).")
        self._state.emit("registered", text)
