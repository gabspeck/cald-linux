"""Reference playback and explicit, time-bounded pronunciation recording."""

import hashlib
from pathlib import Path
import tempfile

from PySide6.QtCore import QObject, QTimer, QUrl, Signal
from PySide6.QtMultimedia import (QAudioDevice, QAudioInput, QAudioOutput, QMediaCaptureSession,
    QMediaDevices, QMediaFormat, QMediaPlayer, QMediaRecorder)
from PySide6.QtWidgets import QDialog, QDialogButtonBox, QHBoxLayout, QLabel, QPushButton, QVBoxLayout


def preferred_input(inputs):
    """The desktop's default microphone when it is listed, else the first one."""
    default = QMediaDevices.defaultAudioInput()
    for device in inputs:
        if isinstance(device, QAudioDevice) and not default.isNull() and device == default:
            return device
    return inputs[0]


PLAYING = QMediaPlayer.PlaybackState.PlayingState
RECORDER_STOPPED = QMediaRecorder.RecorderState.StoppedState


class Audio(QObject):
    error = Signal(str)
    recording_changed = Signal(bool)
    # Source path of the reference recording now playing, or "" when stopped.
    playing = Signal(str)
    # The recorder finished writing the voice recording file.
    recording_ready = Signal()
    # Microphones or speakers were connected, removed or changed.
    devices_changed = Signal()

    def __init__(self, corpus, cache, parent=None):
        super().__init__(parent)
        self.corpus = corpus
        self.cache = Path(cache) / "audio"
        self.cache.mkdir(parents=True, exist_ok=True)
        self.output = QAudioOutput(self)
        self.player = QMediaPlayer(self)
        self.player.setAudioOutput(self.output)
        self.player.errorOccurred.connect(lambda error, message: self.error.emit("Audio playback failed: " + message))
        self.current = ""
        self.player.playbackStateChanged.connect(self.state_changed)
        self.recorder = None
        self.session = None
        self.recorded_path = None
        self.recording = False
        self.devices = QMediaDevices(self)
        self.devices.audioInputsChanged.connect(self.devices_changed)
        self.devices.audioOutputsChanged.connect(self.devices_changed)
        self.timeout = QTimer(self)
        self.timeout.setSingleShot(True)
        self.timeout.setInterval(10000)
        self.timeout.timeout.connect(self.stop_recording)

    def reference(self, path):
        try:
            if not QMediaDevices.audioOutputs():
                raise ValueError("No audio output device is available. Connect one and try again.")
            content = self.corpus.read("sound", path)
            destination = self.cache / (hashlib.sha256(content).hexdigest() + ".mp3")
            if not destination.exists():
                with tempfile.NamedTemporaryFile(dir=self.cache, delete=False) as stream:
                    temporary = Path(stream.name)
                    stream.write(content)
                temporary.replace(destination)
            self.player.stop()
            self.player.setSource(QUrl.fromLocalFile(str(destination)))
            self.current = path
            self.player.play()
        except (ValueError, OSError) as error:
            self.error.emit(str(error))

    def state_changed(self, state):
        # Like the original activeSound: the speaker shows as active while it plays.
        playing = state == PLAYING
        self.playing.emit(self.current if playing else "")
        if not playing:
            self.current = ""

    def record(self):
        # Merely opening this service/dialog does not initialize an input device.
        if self.recording:
            return
        inputs = QMediaDevices.audioInputs()
        if not inputs:
            self.error.emit("No microphone is available. Connect one, check desktop microphone access, and press Record again.")
            return
        device = preferred_input(inputs)
        self.player.stop()
        self.discard_recording()
        self.session = QMediaCaptureSession(self)
        self.input = QAudioInput(device, self.session)
        self.session.setAudioInput(self.input)
        self.recorder = QMediaRecorder(self.session)
        self.session.setRecorder(self.recorder)
        media_format = QMediaFormat(QMediaFormat.FileFormat.Wave)
        media_format.setAudioCodec(QMediaFormat.AudioCodec.Wave)
        self.recorder.setMediaFormat(media_format)
        self.recorder.setAudioChannelCount(1)
        self.recorder.setAudioSampleRate(22050)
        with tempfile.NamedTemporaryFile(dir=self.cache, suffix=".wav", delete=False) as stream:
            self.recorded_path = Path(stream.name)
        self.recorder.setOutputLocation(QUrl.fromLocalFile(str(self.recorded_path)))
        self.recorder.errorOccurred.connect(self.record_error)
        self.recorder.recorderStateChanged.connect(self.recorder_state)
        self.recording = True
        self.recording_changed.emit(True)
        self.recorder.record()
        self.timeout.start()

    def recorder_state(self, state):
        if state == RECORDER_STOPPED:
            self.recording_ready.emit()

    def record_error(self, error, message):
        self.stop_recording()
        self.error.emit("Recording failed. Check microphone access and try Record again: " + message)

    def stop_recording(self):
        self.timeout.stop()
        if self.recorder is not None:
            self.recorder.stop()
        if self.recording:
            self.recording = False
            self.recording_changed.emit(False)

    def listen(self):
        self.stop_recording()
        if not self.recorded_path or not self.recorded_path.exists() or not self.recorded_path.stat().st_size:
            self.error.emit("Record your pronunciation before choosing Listen.")
            return
        self.player.stop()
        self.player.setSource(QUrl.fromLocalFile(str(self.recorded_path)))
        self.player.play()

    def discard_recording(self):
        self.stop_recording()
        self.player.stop()
        self.player.setSource(QUrl())
        if self.session is not None:
            self.session.setAudioInput(None)
            self.session.setRecorder(None)
            self.session.deleteLater()
            self.session = None
            self.recorder = None
        if self.recorded_path:
            self.recorded_path.unlink(missing_ok=True)
            self.recorded_path = None

    def close(self):
        self.discard_recording()


class PronunciationDialog(QDialog):
    """The original Pronunciation practice popup: Test UK/US, Record, Stop, Listen."""

    def __init__(self, audio, word, uk, us, parent=None):
        super().__init__(parent)
        self.audio = audio
        self.setWindowTitle("Pronunciation practice")
        self.resize(460, 250)
        layout = QVBoxLayout(self)
        heading = QLabel(word or "")
        heading.setAccessibleName("Word to practise")
        font = heading.font()
        font.setPointSizeF(font.pointSizeF() * 1.6)
        font.setBold(True)
        heading.setFont(font)
        layout.addWidget(heading)
        layout.addWidget(QLabel("Listen to the reference, record your voice, then compare."))
        reference_buttons = QHBoxLayout()
        self.test_buttons = {}
        for variant, path in (("UK", uk), ("US", us)):
            button = QPushButton(f"Test {variant}")
            button.setAccessibleName(f"Play the {variant} reference pronunciation")
            button.setEnabled(path is not None)
            button.clicked.connect(lambda checked=False, path=path: audio.reference(path))
            reference_buttons.addWidget(button)
            self.test_buttons[variant] = button
        layout.addLayout(reference_buttons)
        controls = QHBoxLayout()
        self.record_button = QPushButton("Record")
        self.stop_button = QPushButton("Stop")
        self.listen_button = QPushButton("Listen")
        self.record_button.setAccessibleName("Record your pronunciation for up to ten seconds")
        self.listen_button.setAccessibleName("Listen to your recording")
        # As in the original, Record also stops a recording in progress.
        self.record_button.clicked.connect(lambda: audio.stop_recording() if audio.recording else audio.record())
        self.stop_button.clicked.connect(audio.stop_recording)
        self.listen_button.clicked.connect(audio.listen)
        for button in (self.record_button, self.stop_button, self.listen_button):
            controls.addWidget(button)
        layout.addLayout(controls)
        self.message = QLabel("Recording stops automatically after ten seconds.")
        self.message.setWordWrap(True)
        layout.addWidget(self.message)
        audio.error.connect(self.message.setText)
        audio.recording_changed.connect(self.changed)
        audio.recording_ready.connect(self.ready)
        audio.devices_changed.connect(self.devices_changed)
        close = QDialogButtonBox(QDialogButtonBox.StandardButton.Close | QDialogButtonBox.StandardButton.Help)
        close.rejected.connect(self.reject)
        close.helpRequested.connect(self.show_help)
        layout.addStretch()
        layout.addWidget(close)
        self.update_buttons(False)

    def has_recording(self):
        path = self.audio.recorded_path
        return bool(path and path.exists() and path.stat().st_size)

    def update_buttons(self, recording):
        self.stop_button.setEnabled(recording)
        # Listen becomes available once a recording has been stopped.
        self.listen_button.setEnabled(not recording and self.has_recording())

    def changed(self, recording):
        self.update_buttons(recording)
        self.message.setText("Recording… press Stop when finished." if recording else
                             "Ready. Listen to your recording or try again." if self.has_recording() else
                             "Recording stops automatically after ten seconds.")

    def ready(self):
        self.changed(self.audio.recording)

    def devices_changed(self):
        if self.audio.recording:
            return
        inputs = QMediaDevices.audioInputs()
        self.message.setText(f"Microphone: {preferred_input(inputs).description()}. Press Record to try again."
                             if inputs else "No microphone is connected. Connect one, then press Record.")

    def show_help(self):
        parent = self.parent()
        if hasattr(parent, "help"):
            parent.help("native:pronunciation")

    def done(self, result):
        self.audio.discard_recording()
        self.audio.error.disconnect(self.message.setText)
        self.audio.recording_changed.disconnect(self.changed)
        self.audio.recording_ready.disconnect(self.ready)
        self.audio.devices_changed.disconnect(self.devices_changed)
        super().done(result)
