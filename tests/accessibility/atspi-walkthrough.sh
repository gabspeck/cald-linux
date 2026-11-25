#!/usr/bin/env bash
# Keyboard walkthrough of the dictionary as an assistive technology sees it:
# a private D-Bus session with its own AT-SPI bus, a headless sway compositor,
# the application on Wayland with accessibility enabled, and a pyatspi
# script that types through wtype and records focus events and the entry
# document. It needs no desktop and leaves the user's session alone.
#
# Usage, from the checkout inside `nix develop`, after building:
#   tests/accessibility/atspi-walkthrough.sh [CORPUS] > walkthrough.json
set -euo pipefail
repo=$(cd "$(dirname "$0")/../.." && pwd)
corpus=${1:-$repo/CALD3}
tool() { nix build --no-link --print-out-paths --inputs-from "$repo" "nixpkgs#$1^out" 2>/dev/null; }
python=$(nix build --no-link --print-out-paths --impure --expr \
  "let p = (builtins.getFlake \"$repo\").inputs.nixpkgs.legacyPackages.x86_64-linux; in p.python3.withPackages (ps: [ ps.pyatspi ps.pygobject3 ])")
export ATSPI=$(tool at-spi2-core) SWAY=$(tool sway) WTYPE=$(tool wtype)/bin/wtype PYTHON=$python/bin/python3
# DBus-1.0 comes from gobject-introspection, outside the Python closure.
typelibs=$ATSPI/lib/girepository-1.0:$(tool gobject-introspection)/lib/girepository-1.0
for p in $(nix-store -qR "$ATSPI" "$python"); do [ -d "$p/lib/girepository-1.0" ] && typelibs=$typelibs:$p/lib/girepository-1.0; done
export GI_TYPELIB_PATH=$typelibs
work=$(mktemp -d)
# Wayland socket paths are limited to 108 bytes, so the runtime folder is short.
export CALD_WALK_RUNTIME=$(mktemp -d /tmp/cald-a11y.XXXXXX)
trap 'rm -rf "$work" "$CALD_WALK_RUNTIME"' EXIT
dbus-run-session --config-file="$repo/tests/data/session-bus.conf" -- \
  bash "$repo/tests/accessibility/session-inner.sh" "$work" "$repo" "$corpus"
