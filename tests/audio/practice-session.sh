#!/usr/bin/env bash
# Pronunciation practice against real Qt Multimedia devices on a private
# PipeWire server: a virtual microphone that receives a 440 Hz tone and a
# virtual speaker. No hardware is opened, and the user's own audio server,
# microphone and speakers are not touched.
#
# Usage, inside `nix develop` after building: tests/audio/practice-session.sh
# The system's pipewire, wireplumber, pipewire-pulse, pw-cli, pw-play,
# pw-record and pw-dump must be on PATH.
set -euo pipefail
repo=$(cd "$(dirname "$0")/../.." && pwd)
export CALD_TEST_CORPUS=${CALD_TEST_CORPUS:-$repo/CALD3} CALD_TEST_INDEX=${CALD_TEST_INDEX:-$repo/build/test-index.cidx}
work=$(mktemp -d)
# Socket paths are limited to 108 bytes, so the runtime folder is short.
runtime=$(mktemp -d /tmp/cald-audio.XXXXXX)
trap 'rm -rf "$work" "$runtime"' EXIT
python3 -I - "$work/tone.wav" <<'PY'
import math, struct, sys, wave
with wave.open(sys.argv[1], 'wb') as out:
    out.setnchannels(1); out.setsampwidth(2); out.setframerate(22050)
    out.writeframes(b''.join(struct.pack('<h', int(12000 * math.sin(2 * math.pi * 440 * i / 22050))) for i in range(22050 * 2)))
PY
cat > "$work/inner.sh" <<'INNER'
set -u
work=$1 runtime=$2 test=$3
export XDG_RUNTIME_DIR=$runtime XDG_CONFIG_HOME=$work/config XDG_STATE_HOME=$work/state
unset PIPEWIRE_REMOTE PULSE_SERVER
mkdir -p "$XDG_CONFIG_HOME/wireplumber/wireplumber.conf.d" "$XDG_STATE_HOME"; chmod 700 "$XDG_RUNTIME_DIR"
# Only virtual devices: every hardware monitor is off.
cat > "$XDG_CONFIG_HOME/wireplumber/wireplumber.conf.d/90-no-hardware.conf" <<'CONF'
wireplumber.profiles = {
  main = {
    monitor.alsa = disabled
    monitor.alsa-midi = disabled
    monitor.bluez = disabled
    monitor.bluez.midi = disabled
    monitor.v4l2 = disabled
    monitor.libcamera = disabled
  }
}
CONF
pipewire > "$work/pipewire.log" 2>&1 & sleep 0.5
wireplumber > "$work/wireplumber.log" 2>&1 &
pipewire-pulse > "$work/pulse.log" 2>&1 & sleep 1
pw-cli create-node adapter '{ factory.name=support.null-audio-sink node.name=cald-speakers node.description="Test speakers" media.class=Audio/Sink object.linger=true audio.position=[FL FR] }' > /dev/null
# A virtual microphone: a loopback whose input is a sink the tone plays into
# and whose output is an ordinary source. The test removes and re-creates it.
export CALD_TEST_MICROPHONE_COMMAND="pw-loopback --capture-props='media.class=Audio/Sink node.name=cald-microphone-feed audio.position=[MONO]' --playback-props='media.class=Audio/Source node.name=cald-microphone node.description=\"Test microphone\" audio.position=[MONO]' > /dev/null 2>&1"
sh -c "$CALD_TEST_MICROPHONE_COMMAND" &
sleep 1
# The tone keeps playing into the microphone, also after it is re-created.
( while true; do pw-play --target cald-microphone-feed "$work/tone.wav" 2> /dev/null || sleep 0.2; done ) &
CALD_REAL_AUDIO_SESSION=1 "$test"
status=$?
kill $(jobs -p) 2> /dev/null
exit $status
INNER
dbus-run-session --config-file="$repo/tests/data/session-bus.conf" -- bash "$work/inner.sh" "$work" "$runtime" "$repo/build/bin/tst_practiceaudio"
