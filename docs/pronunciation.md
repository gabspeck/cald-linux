# Pronunciation and recording

## Reference pronunciations

Each entry shows a speaker button per recording, labelled UK or US. The variety
comes from the source speaker icon (`snd/uk_speak.png` or `snd/us_speak.png`),
which is how the original attached its Pronuk and Pronus bindings. Activating a
button (click, or Tab to it and Enter) plays that recording; Preferences →
Entry Content hides the UK or US buttons.

`AudioPlayer` (`src/app/services/audioplayer.cpp`) owns one `QMediaPlayer` and
`QAudioOutput` for the whole session. They are created one second after the
main window's first frame, so they delay neither launch nor a word typed right
away; a pronunciation activated before then creates them. Hardware video
decoder probing is disabled, since only audio is played (see
`performance.md`). A clip is read from the `sound` collection on the
thread pool and played from memory through a `QBuffer`; no temporary file is
written. A new activation stops the current clip at once, before the new one is
read, and a clip still being read when a newer one is requested is dropped, so
quick UK-then-US clicks play only the US recording.

**Preferences → Audio → Autoplay pronunciation** is Off, UK or US. Autoplay
follows the original `selectDictItemResult`/`autoPlayPron`: when a page is
opened by navigation (a search result, a link, Back, Forward or the history
menu) it plays the first recording of the chosen variety inside the result's
focus element. A search for "abandonment" therefore plays the recording of the
"abandonment" run-on, not the headword's. An entry opened without a focus
(word list, plain entry link) plays its first recording of that variety. A
focus element without its own recording plays nothing. Resizing, changing the
text size or opening a panel in place does not replay.

Failures are shown in an inline message at the top of the entry, which can be
closed; reading and searching continue:

- The recording is missing from the dictionary folder.
- No audio output device is available. Connecting speakers or headphones and
  activating the button again plays it; the output follows the desktop's
  default device.
- The player reports an error (shown with the backend's message).

## Practising pronunciation

The microphone button next to a recording opens **Practise Pronunciation**, a
page above the window's columns. As in the original micro binding, it shows the
word from the source `pword` attribute, and **Test UK** and **Test US** play the
recordings next to the microphone icon, so a run-on or phrasal verb tests its
own recording. A missing variety disables its button.

| Control | Effect |
| --- | --- |
| Test UK, Test US | Play the reference recording. Disabled while recording. |
| Record | Starts recording. Pressing it again while recording stops, as in the original. |
| Stop | Stops recording. |
| Listen | Plays the last recording. Available once the recording is complete. |

Recording stops after ten seconds. The page names the microphone Record will
use (the desktop's default input, or the first one listed) and updates when
microphones are connected or removed. Record is disabled while no microphone
is connected.

Recording uses Qt Multimedia's capture session and recorder, writing 16-bit
mono WAV at 22,050 Hz, the original recorder's settings (`Init(16,1,22050,10)`).
Failures are shown in an inline message on the page and leave Record available
for a retry:

- No microphone is connected.
- Access to the microphone is denied (the Qt microphone permission, or an
  error from the audio system).
- The recorder fails or the device disappears while recording.

Missing reference audio on the practice page is reported in the same way as in
entries.

## Recording lifecycle

1. Opening the page creates no capture session and opens no microphone.
2. Record creates a capture session for the chosen microphone and a recorder
   writing to a new `practice-<uuid>.wav` in the user's cache directory
   (`~/.cache/cald3`), and starts the ten-second timer.
3. Stop, Record, the timer or an error stops the recorder. When the recorder
   reports that the file is complete, Listen becomes available.
4. Recording again deletes the previous file. Closing the page with Back
   stops capture, releases the session and deletes the file. Quitting the
   application does the same.

## Verification

`tst_audio` (full corpus, muted output) checks that a US button hands the
player exactly the US recording's bytes and that decoded audio reaches the
output, that UK then US in quick succession plays only US, that a playing clip
is stopped before the next starts, autoplay for UK and US with and without a
focus element (abandon, abandonment, run), autoplay off, and an inline message
for a missing recording.

`tst_practice` drives the page in the main window with a substitute
microphone (Qt has no fake capture device): no capture when the page opens;
Record, Stop and Listen, with the reference still playable; Record as a toggle
and replacement of the previous take; the time limit; closing the page while
recording (device released, file deleted); no microphone, then a microphone
connected and Record working; denied access and retry; and a missing reference
recording. None of these opens a modal dialog.

`cald-bench` measures activation to the first decoded audio delivered to the
output (budget 150 ms, `docs/performance.md`), half of the samples timed from
a second activation 30 ms after the first. On 2026-11-15 the 95th percentile
was 14 ms on the emulated reference tier and 24 ms on the minimum tier (budget
300 ms).

A manual session with a real microphone is recorded in `acceptance.md`.
