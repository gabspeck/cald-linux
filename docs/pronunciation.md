# Pronunciation and recording

UK and US entry buttons play the corresponding original MP3. The variant comes
from the source speaker icon (`snd/uk_speak.png` or `snd/us_speak.png`), which is
how the original attached its Pronuk and Pronus bindings; every one of the
107,267 entry recordings has one of the two icons, its British/American title
agrees with it, and its MP3 exists. Starting another reference stops prior
playback, and the playing button is highlighted until playback ends (the
original `activeSound`).

**Preferences** sets autoplay to UK, US or off. Autoplay follows the original
`selectDictItemResult`/`autoPlayPron`: it plays the first recording of the chosen
variant inside the selected element. For a search result that is the result's
focus element, so "abandonment" plays `abandonment.mp3`, not the headword's
`abandon.mp3`. A selected element without its own recording plays nothing. An
entry opened without a focus (word list, plain entry link) plays its first
recording. Clicking a block of an entry (not a link) selects it, as the
original `SelectInEntry` binding did: it gets the focus box, becomes the
current location for lists, notes and history, and autoplays its own recording.
Only the entry that ends up displayed plays; earlier entries opened in quick
succession are dropped before rendering, which matches the original's 250 ms
autoplay delay.

Missing audio and unavailable or failing output devices produce an actionable
message while dictionary lookup remains usable. Connecting an output device and
activating the reference again retries playback.

**Practise pronunciation** opens the native version of the original practice
popup. Like the original micro binding, it shows the word from the source
`pword` attribute and its **Test UK** and **Test US** buttons play the recordings
next to the microphone icon, so a run-on or phrasal verb tests its own
recording; a missing variety disables its button. **Record** starts capture
(pressing it again stops, as in the original), **Stop** stops, and capture also
stops after ten seconds or when the window closes. **Listen** becomes available
once the recorder has finished writing the take, and replays it; the reference
stays available for comparison. Opening the window does not open a microphone.
**Help** opens a native help page with the steps and recovery advice; it links
to the original help's pronunciation symbol chart.

Recording uses the desktop's default microphone (or the first one listed),
16-bit mono WAV at 22,050 Hz, matching the original recorder's settings
(`Init(16,1,22050,10)`). When microphones or speakers are connected, removed or
changed, the practice window says which microphone Record will use, or that none
is connected, and Record can be pressed again. A recorder error such as denied
access stops capture, explains how to allow access, and leaves Record available
for a retry.

Reference MP3s are cached by content hash under the user's cache directory.
Temporary voice recordings are removed when the practice dialog closes. Device
and permission failures explain how to retry; no network service is used.

## Recording lifecycle

1. Opening the practice window creates no capture session.
2. Record creates a capture session for the chosen microphone and a recorder
   writing to a new temporary WAV file in the user's cache directory, and starts
   a ten-second timer.
3. Stop, Record, the timer or an error stops the recorder; the recorder signals
   when the file is complete, which enables Listen.
4. Recording again, or closing the window, deletes the previous file and
   releases the session.

## Tested backend

Qt Multimedia 6.10.2 (PySide6) with its FFmpeg 7.1.2 backend, on NixOS with
PipeWire's PulseAudio service. Qt lists the built-in "HD Audio Microphones" input
and the speaker and HDMI outputs on the development machine.

Automated tests (`tests/test_media.py`) use device substitutes to check source
bytes, the abandon entry's UK/US files, every corpus recording's variant and MP3,
autoplay element selection, missing recordings, player errors and retry,
overlapping playback, the playing indicator, practice links per microphone,
the Test/Record/Stop/Listen cycle, the recording format, denied access, device
changes and retry, the ten-second timeout, and cleanup.
`tests/test_gui_integration.py` checks rapid navigation, block selection and the
help page in the real entry view. The automated tests do not capture sound, so the hardware path was checked by
hand on 2026-11-15 (Hyprland on Wayland, PipeWire 1.6.11, PySide6 6.10.2 with
FFmpeg 7.1.2, the default microphone and speakers): UK/US reference playback;
Test; Record, Stop and Listen with comparison against the reference; the
automatic stop after ten seconds; no capture before Record; and closing the
window while recording. Missing microphones and denied access are covered by
the automated tests above.
