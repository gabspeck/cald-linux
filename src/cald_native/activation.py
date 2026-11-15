"""User-scoped local activation protocol; accepts text lookup only."""

import hashlib
import json
import os

from PySide6.QtCore import QByteArray, QCoreApplication, QEvent, QIODevice, QLockFile, QObject, Signal
from PySide6.QtNetwork import QLocalServer, QLocalSocket


def parse_message(payload):
    if len(payload) > 4096:
        raise ValueError("Activation message is too large")
    message = json.loads(payload)
    if not isinstance(message, dict) or not {"text", "clipboard"} <= set(message) <= {"text", "clipboard", "quick"}:
        raise ValueError("Invalid activation message")
    if type(message.setdefault("quick", False)) is not bool:
        raise ValueError("Invalid QUICKfind request")
    if type(message["clipboard"]) is not bool:
        raise ValueError("Invalid clipboard request")
    if message["text"] is not None and (not isinstance(message["text"], str) or len(message["text"]) > 256):
        raise ValueError("Lookup text must contain at most 256 characters")
    return message


class Instance(QObject):
    activated = Signal(object)

    def __init__(self, root, cache, parent=None):
        super().__init__(parent)
        identity = hashlib.sha256(str(root).encode()).hexdigest()[:20]
        self.name = f"cald-native-{os.getuid()}-{identity}"
        self.lock = QLockFile(str(cache / (self.name + ".lock")))
        self.server = None
        self.sockets = set()

    def start(self, message):
        parse_message(json.dumps(message))
        if not self.lock.tryLock(0):
            socket = QLocalSocket(self)
            socket.connectToServer(self.name)
            if not socket.waitForConnected(3000):
                raise ValueError("CALD3 is already starting. Try activation again in a moment.")
            socket.write((json.dumps(message) + "\n").encode())
            if not socket.waitForBytesWritten(1000):
                raise ValueError("Could not send the lookup to the running CALD3 application.")
            socket.disconnectFromServer()
            return False
        self.server = QLocalServer(self)
        self.server.setSocketOptions(QLocalServer.SocketOption.UserAccessOption)
        # Holding the process lock proves there is no live owner of this name.
        QLocalServer.removeServer(self.name)
        if not self.server.listen(self.name):
            self.lock.unlock()
            raise ValueError("Could not create the local CALD3 activation endpoint.")
        self.server.newConnection.connect(self.connected)
        return True

    def connected(self):
        while self.server.hasPendingConnections():
            socket = self.server.nextPendingConnection()
            self.sockets.add(socket)
            socket.setProperty("buffer", QByteArray())
            socket.readyRead.connect(lambda socket=socket: self.read(socket))
            socket.disconnected.connect(lambda socket=socket: self.release(socket))
            if socket.bytesAvailable():
                self.read(socket)

    def read(self, socket):
        buffer = bytes(socket.property("buffer")) + bytes(socket.readAll())
        if len(buffer) > 4096:
            socket.disconnectFromServer()
            return
        if b"\n" not in buffer:
            socket.setProperty("buffer", QByteArray(buffer))
            return
        try:
            message = parse_message(buffer.split(b"\n", 1)[0])
            self.activated.emit(message)
        except (ValueError, UnicodeError):
            pass
        socket.disconnectFromServer()

    def release(self, socket):
        self.sockets.discard(socket)
        socket.deleteLater()

    def close(self):
        if self.server:
            self.server.close()
            self.lock.unlock()
        # Released sockets wait for deleteLater. If this Python-owned object is
        # collected first, Qt deletes those children directly and crashes.
        QCoreApplication.sendPostedEvents(None, QEvent.Type.DeferredDelete)
