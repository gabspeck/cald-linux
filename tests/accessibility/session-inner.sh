#!/usr/bin/env bash
# Runs inside the private D-Bus session; see atspi-walkthrough.sh.
set -u
work=$1 repo=$2 corpus=$3
export XDG_RUNTIME_DIR=$CALD_WALK_RUNTIME XDG_CONFIG_HOME=$work/config XDG_DATA_HOME=$work/data \
  XDG_CACHE_HOME=$work/cache XDG_STATE_HOME=$work/state
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME/cald3" "$XDG_STATE_HOME"; chmod 700 "$XDG_RUNTIME_DIR"
# Reuse the user's search index; without one the application builds it first.
for index in "$HOME"/.cache/cald3/*.cidx; do [ -e "$index" ] && ln -s "$index" "$XDG_CACHE_HOME/cald3/"; done
"$ATSPI/libexec/at-spi-bus-launcher" --launch-immediately & sleep 1
# The registry is normally started through systemd, which this bus lacks.
"$ATSPI/libexec/at-spi2-registryd" --use-gnome-session=false > "$work/registryd.log" 2>&1 & sleep 1
printf 'output HEADLESS-1 resolution 1600x1000\n' > "$work/sway.conf"
WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_LIBINPUT_NO_DEVICES=1 "$SWAY/bin/sway" -c "$work/sway.conf" > "$work/sway.log" 2>&1 &
for _ in $(seq 50); do ls "$XDG_RUNTIME_DIR"/wayland-* > /dev/null 2>&1 && break; sleep 0.1; done
export WAYLAND_DISPLAY=$(basename "$(ls "$XDG_RUNTIME_DIR"/wayland-* | grep -v lock | head -1)")
QT_QPA_PLATFORM=wayland QT_LINUX_ACCESSIBILITY_ALWAYS_ON=1 QT_FORCE_STDERR_LOGGING=1 \
  "$repo/build/bin/cald" --corpus "$corpus" > "$work/app.log" 2>&1 &
"$PYTHON" "$repo/tests/accessibility/walkthrough.py"
status=$?
kill $(jobs -p) 2> /dev/null
exit $status
