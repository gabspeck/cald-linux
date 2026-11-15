"""Global lookup shortcut against a fake GlobalShortcuts portal on a private bus."""

import queue
import shutil
import subprocess
import threading
import time

import pytest

pytestmark = pytest.mark.skipif(shutil.which("dbus-daemon") is None, reason="needs dbus-daemon for a private bus")
PORTAL_PATH = "/org/freedesktop/portal/desktop"


# No <servicedir>: nothing may be activated on the test bus (the default
# session configuration would start the real portal there).
BUS_CONFIG = """<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN"
 "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">
<busconfig>
  <type>session</type>
  <listen>unix:dir={folder}</listen>
  <auth>EXTERNAL</auth>
  <policy context="default"><allow send_destination="*" eavesdrop="true"/><allow eavesdrop="true"/><allow own="*"/></policy>
</busconfig>
"""


@pytest.fixture
def private_bus(tmp_path):
    config = tmp_path / "bus.conf"
    config.write_text(BUS_CONFIG.format(folder=tmp_path))
    process = subprocess.Popen(["dbus-daemon", f"--config-file={config}", "--nofork", "--nopidfile", "--print-address=1"],
                               stdout=subprocess.PIPE, text=True)
    address = process.stdout.readline().strip()
    yield address
    process.terminate()
    process.wait(5)


class FakePortal:
    """Enough of xdg-desktop-portal's GlobalShortcuts and host Registry."""

    def __init__(self, address, *, require_app_id=True, register_ok=True, create_code=0, bind_code=0, trigger="Ctrl+Alt+L"):
        from jeepney import message_bus
        from jeepney.io.blocking import open_dbus_connection
        self.options = dict(require_app_id=require_app_id, register_ok=register_ok, create_code=create_code,
                            bind_code=bind_code, trigger=trigger)
        self.connection = open_dbus_connection(address)
        self.connection.send_and_get_reply(message_bus.RequestName("org.freedesktop.portal.Desktop"))
        self.registered, self.bound, self.closed, self.session = set(), [], [], None
        self.pending = queue.Queue()
        self.running = True
        self.thread = threading.Thread(target=self.serve, daemon=True)
        self.thread.start()

    def activate(self, shortcut_id="lookup-clipboard", session=None):
        self.pending.put((shortcut_id, session))

    def serve(self):
        from jeepney import DBusAddress, HeaderFields, MessageType, new_error, new_method_return, new_signal
        send = self.connection.send
        while self.running:
            while not self.pending.empty():
                shortcut_id, session = self.pending.get()
                portal = DBusAddress(PORTAL_PATH, interface="org.freedesktop.portal.GlobalShortcuts")
                send(new_signal(portal, "Activated", "osta{sv}", (session or self.session, shortcut_id, 0, {})))
            try:
                message = self.connection.receive(timeout=.05)
            except TimeoutError:
                continue
            if message.header.message_type != MessageType.method_call:
                continue
            fields = message.header.fields
            member, sender = fields[HeaderFields.member], fields[HeaderFields.sender]
            request_base = f"{PORTAL_PATH}/request/{sender.lstrip(':').replace('.', '_')}/"

            def respond(token, code, results):
                path = request_base + token
                send(new_method_return(message, "o", (path,)))
                send(new_signal(DBusAddress(path, interface="org.freedesktop.portal.Request"), "Response", "ua{sv}", (code, results)))

            if member == "Get":
                send(new_method_return(message, "v", (("u", 1),)))
            elif member == "Register":
                if self.options["register_ok"]:
                    self.registered.add(sender)
                    send(new_method_return(message))
                else:
                    send(new_error(message, "org.freedesktop.portal.Error.Failed", "s", ("App info not found",)))
            elif member == "CreateSession":
                if self.options["require_app_id"] and sender not in self.registered:
                    send(new_error(message, "org.freedesktop.portal.Error.Failed", "s", ("An app id is required",)))
                    continue
                self.session = f"{PORTAL_PATH}/session/{sender.lstrip(':').replace('.', '_')}/{message.body[0]['session_handle_token'][1]}"
                respond(message.body[0]["handle_token"][1], self.options["create_code"], {"session_handle": ("o", self.session)})
            elif member == "BindShortcuts":
                session, shortcuts, _, options = message.body
                self.bound.append(shortcuts)
                described = [(shortcut_id, {**properties, "trigger_description": ("s", self.options["trigger"])})
                             for shortcut_id, properties in shortcuts]
                respond(options["handle_token"][1], self.options["bind_code"], {"shortcuts": ("a(sa{sv})", described)})
            elif member == "Close":
                self.closed.append(fields[HeaderFields.path])
                send(new_method_return(message))
            else:
                send(new_error(message, "org.freedesktop.DBus.Error.UnknownMethod"))

    def close(self):
        self.running = False
        self.thread.join(2)
        self.connection.close()


def pump(app, seconds, until=lambda: False):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline and not until():
        app.processEvents()
        time.sleep(.01)


def service(app, address):
    from cald_native.shortcuts import GlobalShortcut
    shortcut = GlobalShortcut(bus=address)
    states, hits = [], []
    shortcut.state.connect(lambda kind, text: states.append((kind, text)))
    shortcut.activated.connect(lambda: hits.append(True))
    return shortcut, states, hits


def settled(states):
    return bool(states) and states[-1][0] != "registering"


def test_registers_reports_the_key_and_activates(qt_app, private_bus):
    portal = FakePortal(private_bus)
    shortcut, states, hits = service(qt_app, private_bus)
    shortcut.set_enabled(True)
    pump(qt_app, 10, lambda: settled(states))
    assert states[-1][0] == "registered" and "Ctrl+Alt+L" in states[-1][1]
    assert shortcut.trigger == "Ctrl+Alt+L"
    [(shortcut_id, properties)] = portal.bound[0]
    assert shortcut_id == "lookup-clipboard" and properties["description"][1] == "Look up the clipboard in QUICKfind"
    # Only this session's own shortcut counts.
    portal.activate("something-else")
    portal.activate(session=PORTAL_PATH + "/session/other/x")
    portal.activate()
    pump(qt_app, 5, lambda: bool(hits))
    pump(qt_app, .3)
    assert hits == [True]
    shortcut.set_enabled(False)
    assert portal.closed == [portal.session] and shortcut.current == ("off", "")
    portal.close()


def test_a_portal_without_a_key_explains_how_to_assign_one(qt_app, private_bus):
    portal = FakePortal(private_bus, trigger="")
    shortcut, states, _ = service(qt_app, private_bus)
    shortcut.start()
    pump(qt_app, 10, lambda: settled(states))
    assert states[-1][0] == "registered" and "no key yet" in states[-1][1]
    shortcut.stop()
    portal.close()


def test_missing_portal_and_missing_bus_fall_back_to_launcher_bindings(qt_app, private_bus):
    shortcut, states, _ = service(qt_app, private_bus)
    shortcut.start()
    pump(qt_app, 10, lambda: settled(states))
    assert states[-1][0] == "unavailable" and "cald-native --clipboard --quickfind" in states[-1][1]
    shortcut, states, _ = service(qt_app, "unix:path=/nonexistent/bus")
    shortcut.start()
    pump(qt_app, 10, lambda: settled(states))
    assert states[-1][0] == "unavailable" and "cald-native --clipboard --quickfind" in states[-1][1]


def test_an_uninstalled_application_is_told_to_install_its_desktop_entry(qt_app, private_bus):
    portal = FakePortal(private_bus, register_ok=False)
    shortcut, states, _ = service(qt_app, private_bus)
    shortcut.start()
    pump(qt_app, 10, lambda: settled(states))
    assert states[-1][0] == "needs-entry" and "Install desktop entry" in states[-1][1]
    portal.close()


@pytest.mark.parametrize("refusal", [{"create_code": 1}, {"bind_code": 1}, {"bind_code": 2}])
def test_a_denied_shortcut_falls_back_and_is_not_requested_again(qt_app, private_bus, refusal):
    portal = FakePortal(private_bus, **refusal)
    shortcut, states, _ = service(qt_app, private_bus)
    shortcut.set_enabled(True)
    pump(qt_app, 10, lambda: settled(states))
    assert states[-1][0] == "denied" and "cald-native --clipboard --quickfind" in states[-1][1]
    # Reapplying preferences does not ask again; turning it off and on does.
    shortcut.set_enabled(True)
    assert not shortcut.running and states[-1][0] == "denied"
    shortcut.set_enabled(False)
    assert shortcut.current[0] == "off"
    portal.close()
