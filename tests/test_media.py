from pathlib import Path

import pytest
from PySide6.QtCore import QCoreApplication, QObject, Signal

from cald_native.corpus import Corpus
from cald_native.media import Audio


class Player(QObject):
    errorOccurred = Signal(int, str)
    playbackStateChanged = Signal(object)

    def __init__(self, parent=None):
        super().__init__(parent)
        self.stops = 0
        self.plays = 0
        self.sources = []

    def setAudioOutput(self, output):
        pass

    def stop(self):
        self.stops += 1

    def setSource(self, source):
        self.sources.append(source)

    def play(self):
        self.plays += 1


@pytest.fixture
def audio(tmp_path, monkeypatch, qt_app):
    # No playback or recording touches real devices in the automated tests.
    from PySide6.QtWidgets import QApplication
    app = qt_app
    monkeypatch.setattr("cald_native.media.QMediaPlayer", Player)
    monkeypatch.setattr("cald_native.media.QAudioOutput", QObject)
    corpus = Corpus(Path(__file__).resolve().parents[1] / "CALD3")
    service = Audio(corpus, tmp_path)
    yield service
    service.close()
    corpus.close()


def test_reference_uses_source_mp3_and_replaces_prior_playback(audio, monkeypatch):
    monkeypatch.setattr("cald_native.media.QMediaDevices.audioOutputs", lambda: [object()])
    path = next(iter(audio.corpus.collection("sound").paths))
    audio.reference(path)
    assert audio.player.plays == 1
    cached = Path(audio.player.sources[-1].toLocalFile())
    assert cached.read_bytes() == audio.corpus.read("sound", path)
    audio.reference(path)
    assert audio.player.stops == 2
    assert audio.player.sources[-1] == audio.player.sources[-2]


def test_missing_output_recovers_after_device_change(audio, monkeypatch):
    messages = []
    audio.error.connect(messages.append)
    monkeypatch.setattr("cald_native.media.QMediaDevices.audioOutputs", lambda: [])
    path = next(iter(audio.corpus.collection("sound").paths))
    audio.reference(path)
    assert "No audio output" in messages[-1]
    assert audio.player.plays == 0
    monkeypatch.setattr("cald_native.media.QMediaDevices.audioOutputs", lambda: [object()])
    audio.reference(path)
    assert audio.player.plays == 1


def test_no_capture_before_record_and_missing_microphone_is_actionable(audio, monkeypatch):
    assert audio.session is None
    assert audio.recorder is None
    assert not audio.timeout.isActive()
    messages = []
    audio.error.connect(messages.append)
    monkeypatch.setattr("cald_native.media.QMediaDevices.audioInputs", lambda: [])
    audio.record()
    assert audio.session is None
    assert not audio.recording
    assert "press Record again" in messages[-1]


def test_timeout_and_close_stop_capture_and_remove_temporary_recording(audio, tmp_path):
    class Recorder:
        stops = 0
        def stop(self):
            self.stops += 1
    recorder = Recorder()
    audio.recorder = recorder
    audio.recording = True
    assert audio.timeout.interval() == 10000
    audio.timeout.start()
    audio.timeout.timeout.emit()
    assert not audio.recording
    assert not audio.timeout.isActive()
    assert recorder.stops == 1
    recording = tmp_path / "voice.wav"
    recording.write_bytes(b"sample")
    audio.recorded_path = recording
    audio.close()
    assert not recording.exists()


def test_entry_recordings_map_to_source_variants_and_files():
    from cald_native.content import Renderer
    corpus = Corpus(Path(__file__).resolve().parents[1] / "CALD3")
    renderer = Renderer(corpus)
    html = renderer.render_entry("000000360")  # abandon
    corpus.close()
    assert renderer.audio[:2] == [("UK", "uk/uka_/uka__/uka____013.mp3"), ("US", "ab/aban/aband/abandon.mp3")]
    assert 'data-variant="US" data-path="ab/aban/aband/abandon.mp3" href="cald://action/play?path=ab%2Faban%2Faband%2Fabandon.mp3"' in html
    assert ("US", "ab/aban/aband/abandonment.mp3") in renderer.audio
    assert len(renderer.audio_ancestors) == len(renderer.audio)


def test_every_source_recording_has_a_consistent_variant_and_an_mp3():
    import re
    corpus = Corpus(Path(__file__).resolve().parents[1] / "CALD3")
    sounds = corpus.collection("sound").paths
    pattern = re.compile(rb'<spoken-pron file="([^"]+)"(?: title="([^"]*)")?><sk_img type="([^"]+)"')
    counts = {"UK": 0, "US": 0}
    try:
        for collection in ("fs", "fs/include"):
            for path in corpus.collection(collection).paths:
                data = corpus.read(collection, path)
                assert data.count(b"<spoken-pron ") == len(pattern.findall(data)), (collection, path)
                for file, title, icon in pattern.findall(data):
                    variant = {b"snd/uk_speak.png": "UK", b"snd/us_speak.png": "US"}[icon]
                    counts[variant] += 1
                    if title:
                        assert (b"British" in title) == (variant == "UK") and (b"American" in title) == (variant == "US"), (path, title)
                    assert file.decode() in sounds, (path, file)
    finally:
        corpus.close()
    assert counts["UK"] and counts["US"]


def test_autoplay_follows_the_selected_element(index_path):
    from cald_native.content import Renderer, autoplay_reference
    from cald_native.lookup import Lookup
    lookup = Lookup(index_path)
    result = next(r for r in lookup.search("abandonment") if r.text.startswith("abandonment"))
    lookup.close()
    # The ARL focus is the run-on entry; its context is the whole verb block.
    assert (result.sense_id, result.context) == ("000000407", "000000361")
    corpus = Corpus(Path(__file__).resolve().parents[1] / "CALD3")
    renderer = Renderer(corpus)
    renderer.render_entry(result.entry_id)
    corpus.close()
    choose = lambda variant, focus="": autoplay_reference(renderer.audio, renderer.audio_ancestors, variant, focus)
    # The focused run-on plays its own recordings, not the headword's.
    assert choose("US", result.sense_id) == "ab/aban/aband/abandonment.mp3"
    assert choose("UK", result.sense_id) == "uk/uka_/uka__/uka____016.mp3"
    # No focus: the first recording in the entry, as for a word-list click.
    assert choose("US") == "ab/aban/aband/abandon.mp3"
    assert choose("off", result.sense_id) is None
    # A focused element without a recording inside plays nothing.
    assert choose("US", "000000366") is None  # an extra-examples panel


def test_missing_recording_and_device_failure_are_reported(audio, monkeypatch):
    monkeypatch.setattr("cald_native.media.QMediaDevices.audioOutputs", lambda: [object()])
    messages = []
    audio.error.connect(messages.append)
    audio.reference("zz/zzzz/zzzzz/missing.mp3")
    assert audio.player.plays == 0 and messages and "missing.mp3" in messages[-1]
    path = next(iter(audio.corpus.collection("sound").paths))
    audio.reference(path)
    audio.player.errorOccurred.emit(1, "The audio device was disconnected")
    assert messages[-1] == "Audio playback failed: The audio device was disconnected"
    audio.reference(path)  # retry after the device returns
    assert audio.player.plays == 2


def test_playing_reference_is_reported_until_playback_stops(audio, monkeypatch):
    from PySide6.QtMultimedia import QMediaPlayer
    monkeypatch.setattr("cald_native.media.QMediaDevices.audioOutputs", lambda: [object()])
    states = []
    audio.playing.connect(states.append)
    path = next(iter(audio.corpus.collection("sound").paths))
    audio.reference(path)
    audio.player.playbackStateChanged.emit(QMediaPlayer.PlaybackState.PlayingState)
    audio.player.playbackStateChanged.emit(QMediaPlayer.PlaybackState.StoppedState)
    assert states == [path, ""]


class Recorder(QObject):
    errorOccurred = Signal(object, str)
    recorderStateChanged = Signal(object)

    def __init__(self, parent=None):
        super().__init__(parent)
        self.records = self.stops = 0
        self.location = None

    def setMediaFormat(self, value):
        pass

    def setAudioChannelCount(self, value):
        self.channels = value

    def setAudioSampleRate(self, value):
        self.rate = value

    def setOutputLocation(self, url):
        self.location = Path(url.toLocalFile())

    def record(self):
        self.records += 1

    def stop(self):
        self.stops += 1


class Session(QObject):
    def setAudioInput(self, value):
        self.input = value

    def setRecorder(self, value):
        self.recorder = value


@pytest.fixture
def capture(audio, monkeypatch):
    monkeypatch.setattr("cald_native.media.QMediaDevices.audioInputs", lambda: [object()])
    monkeypatch.setattr("cald_native.media.QMediaDevices.audioOutputs", lambda: [object()])
    monkeypatch.setattr("cald_native.media.QMediaCaptureSession", Session)
    monkeypatch.setattr("cald_native.media.QAudioInput", lambda device, parent: QObject(parent))
    monkeypatch.setattr("cald_native.media.QMediaRecorder", Recorder)
    return audio


def test_practice_links_use_the_recordings_next_to_the_microphone():
    import re
    from cald_native.content import Renderer, parse_action
    corpus = Corpus(Path(__file__).resolve().parents[1] / "CALD3")
    html = Renderer(corpus).render_entry("000000360")  # abandon
    corpus.close()
    links = [parse_action(url.replace("&amp;", "&"))[1] for url in re.findall(r'href="(cald://action/record\?[^"]+)"', html)]
    assert links[0] == {"id": "000000360", "word": "abandon", "uk": "uk/uka_/uka__/uka____013.mp3", "us": "ab/aban/aband/abandon.mp3"}
    assert {"id": "000000360", "word": "abandonment", "uk": "uk/uka_/uka__/uka____016.mp3", "us": "ab/aban/aband/abandonment.mp3"} in links


def test_practice_dialog_test_record_stop_listen_cycle(capture, qt_app):
    from PySide6.QtMultimedia import QMediaRecorder
    from cald_native.media import PronunciationDialog
    audio = capture
    dialog = PronunciationDialog(audio, "abandon", "uk/uka_/uka__/uka____013.mp3", None)
    # Opening the dialog captures nothing; US has no recording here.
    assert audio.session is None and not audio.recording
    assert dialog.test_buttons["UK"].isEnabled() and not dialog.test_buttons["US"].isEnabled()
    assert not dialog.stop_button.isEnabled() and not dialog.listen_button.isEnabled()
    dialog.test_buttons["UK"].click()
    assert audio.player.plays == 1 and audio.current == "uk/uka_/uka__/uka____013.mp3"
    # Record starts capture with the original format and a ten-second limit.
    dialog.record_button.click()
    recorder = audio.recorder
    assert audio.recording and recorder.records == 1 and (recorder.channels, recorder.rate) == (1, 22050)
    assert audio.timeout.isActive() and audio.timeout.interval() == 10000
    assert dialog.stop_button.isEnabled() and not dialog.listen_button.isEnabled()
    # Pressing Record again stops, like the original toggle.
    dialog.record_button.click()
    assert not audio.recording and recorder.stops == 1 and not audio.timeout.isActive()
    assert not dialog.listen_button.isEnabled()  # file not written yet
    recorder.location.write_bytes(b"RIFF voice")
    recorder.recorderStateChanged.emit(QMediaRecorder.RecorderState.StoppedState)
    assert dialog.listen_button.isEnabled()
    dialog.listen_button.click()
    assert Path(audio.player.sources[-1].toLocalFile()) == recorder.location
    # The reference stays available for comparison after listening.
    dialog.test_buttons["UK"].click()
    assert audio.player.plays == 3
    # Closing removes the recording and releases the capture session.
    recorded = recorder.location
    dialog.reject()
    assert audio.session is None and not recorded.exists()


def test_denied_microphone_access_stops_capture_and_allows_retry(capture, qt_app):
    from PySide6.QtMultimedia import QMediaRecorder
    from cald_native.media import PronunciationDialog
    audio = capture
    dialog = PronunciationDialog(audio, "abandon", None, None)
    dialog.record_button.click()
    audio.recorder.errorOccurred.emit(QMediaRecorder.Error.ResourceError, "Permission denied")
    assert not audio.recording and not audio.timeout.isActive()
    assert dialog.message.text().startswith("Recording failed. Check microphone access and try Record again")
    assert dialog.record_button.isEnabled() and not dialog.stop_button.isEnabled()
    dialog.record_button.click()  # retry after access is granted
    assert audio.recording
    dialog.reject()
    assert not audio.recording and audio.session is None


class Device:
    def __init__(self, name):
        self.name = name

    def description(self):
        return self.name


def test_device_change_updates_the_message_and_record_can_be_retried(capture, monkeypatch, qt_app):
    from cald_native.media import PronunciationDialog
    audio = capture
    dialog = PronunciationDialog(audio, "abandon", None, None)
    monkeypatch.setattr("cald_native.media.QMediaDevices.audioInputs", lambda: [])
    dialog.record_button.click()
    assert not audio.recording and "No microphone is available" in dialog.message.text()
    audio.devices.audioInputsChanged.emit()
    assert dialog.message.text() == "No microphone is connected. Connect one, then press Record."
    monkeypatch.setattr("cald_native.media.QMediaDevices.audioInputs", lambda: [Device("USB headset")])
    audio.devices.audioInputsChanged.emit()
    assert dialog.message.text() == "Microphone: USB headset. Press Record to try again."
    dialog.record_button.click()
    assert audio.recording
    dialog.reject()


def test_pronunciation_help_page_covers_recovery():
    from cald_native.help import TOPICS, page
    text = page("pronunciation")
    assert TOPICS["pronunciation"] == "Pronunciation practice"
    for message in ("No microphone is available", "Recording failed. Check microphone access",
                    "No audio output device is available", "Audio playback failed", "ten seconds"):
        assert message in text, message
    assert 'href="cald://content/help?path=pronunciation_symbols.htm"' in text
