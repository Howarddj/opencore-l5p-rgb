#!/bin/sh
# Installs (or removes) l5prgbd, the Linux helper that carries the keyboard effect on after boot.
# Everything it touches is listed in the README ("Linux install") and printed below as it happens.
#
#   sudo ./install.sh                install and start it now and at every boot
#   sudo ./install.sh --uninstall    remove everything it installed
#   ./install.sh --dry-run           show what it would do, change nothing
#   options: --no-start (install but do not start), --no-deps (never install packages)
#
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu

BIN_DST=/usr/local/bin/l5prgbd
UNIT_DST=/etc/systemd/system/l5prgbd.service
RULE_DST=/etc/udev/rules.d/99-l5prgb.rules
CONF_DST=/etc/default/l5prgbd

HERE=$(cd "$(dirname "$0")" && pwd)
MODE=install DRY=0 START=1 DEPS=1
for a in "$@"; do
  case $a in
    --uninstall) MODE=uninstall ;;
    --dry-run)   DRY=1 ;;
    --no-start)  START=0 ;;
    --no-deps)   DEPS=0 ;;
    -h|--help)   sed -n '2,10p' "$0"; exit 0 ;;
    *) echo "unknown option: $a" >&2; exit 2 ;;
  esac
done

# DESTDIR (used by the tests) installs into a scratch tree and skips systemctl, udevadm and packages.
D=${DESTDIR:-}
[ -n "$D" ] && { START=0; DEPS=0; }

say() { printf 'l5prgbd: %s\n' "$*"; }
run() {                         # run a command, or only print it with --dry-run
  if [ "$DRY" = 1 ]; then printf '  would run: %s\n' "$*"; else "$@"; fi
}

if [ "$DRY" = 0 ] && [ -z "$D" ] && [ "$(id -u)" != 0 ]; then
  say "needs root to write to /usr/local, /etc/systemd and /etc/udev; asking sudo"
  exec sudo "$0" "$@"
fi

systemd_here() { [ -z "$D" ] && command -v systemctl >/dev/null 2>&1 && [ -d /run/systemd/system ]; }

# ------------------------------------------------------------------ uninstall
if [ "$MODE" = uninstall ]; then
  if systemd_here; then
    run systemctl disable --now l5prgbd.service || true
  fi
  for f in "$D$UNIT_DST" "$D$RULE_DST" "$D$BIN_DST"; do
    [ -e "$f" ] && { say "removing $f"; run rm -f "$f"; }
  done
  if [ -e "$D$CONF_DST" ]; then say "keeping $CONF_DST (your options); delete it by hand if you want"; fi
  if systemd_here; then run systemctl daemon-reload; fi
  if [ -z "$D" ] && command -v udevadm >/dev/null 2>&1; then run udevadm control --reload-rules; fi
  say "removed. The EFI files (driver and setup tool) were never touched by this script."
  exit 0
fi

# ------------------------------------------------------------------ find or build the program
BIN=
for c in "$HERE/l5prgbd" "$HERE/../../build/l5prgbd"; do [ -x "$c" ] && { BIN=$c; break; }; done
if [ -z "$BIN" ] && [ -f "$HERE/../../Makefile" ]; then
  say "no built l5prgbd found, building it from this source tree (needs a C compiler, make, pkg-config and the hidapi development files)"
  run make -C "$HERE/../.." host
  BIN="$HERE/../../build/l5prgbd"
fi
[ "$DRY" = 1 ] || [ -x "$BIN" ] || { say "cannot find l5prgbd next to this script" >&2; exit 1; }
[ -f "$HERE/l5prgbd.service" ] && [ -f "$HERE/99-l5prgb.rules" ] || { say "service or udev file missing next to this script" >&2; exit 1; }

# ------------------------------------------------------------------ runtime library (hidapi)
if [ "$DEPS" = 1 ] && [ -x "$BIN" ] && command -v ldd >/dev/null 2>&1 && ldd "$BIN" 2>/dev/null | grep -q 'not found'; then
  say "the hidapi library is missing; installing it with your package manager"
  if   command -v pacman  >/dev/null 2>&1; then run pacman -S --needed --noconfirm hidapi
  elif command -v apt-get >/dev/null 2>&1; then run apt-get install -y libhidapi-hidraw0
  elif command -v dnf     >/dev/null 2>&1; then run dnf install -y hidapi
  elif command -v zypper  >/dev/null 2>&1; then run zypper --non-interactive install libhidapi-hidraw0
  else say "install the hidapi package (hidraw backend) by hand, then run this script again" >&2; exit 1
  fi
fi

[ -d /sys/firmware/efi ] || say "note: this system did not boot in UEFI mode, so the look saved by the setup tool cannot be read; give options in $CONF_DST instead"

# ------------------------------------------------------------------ install
say "installing:"
say "  $BIN_DST        the program"
say "  $UNIT_DST   systemd service (starts it at every boot)"
say "  $RULE_DST   lets it open the keyboard's hidraw device"
say "  $CONF_DST   your options (only created if missing)"
run install -D -m 0755 "$BIN" "$D$BIN_DST"
run install -D -m 0644 "$HERE/l5prgbd.service" "$D$UNIT_DST"
run install -D -m 0644 "$HERE/99-l5prgb.rules" "$D$RULE_DST"
if [ ! -e "$D$CONF_DST" ]; then
  if [ "$DRY" = 1 ]; then printf '  would write: %s\n' "$CONF_DST"; else
    mkdir -p "$(dirname "$D$CONF_DST")"
    cat > "$D$CONF_DST" <<'CONF'
# Options for l5prgbd, the same words the EFI driver takes. Leave empty to play the look saved by
# "Save for boot" in L5pRgbSetup. Examples:
#   L5PRGBD_ARGS="effect=rainbow speed=2"
#   L5PRGBD_ARGS="--profile /boot/efi/EFI/OC/RgbProfiles/Gaming.cfg"
L5PRGBD_ARGS=""
CONF
  fi
fi

if systemd_here; then
  run systemctl daemon-reload
  if [ "$START" = 1 ]; then run systemctl enable --now l5prgbd.service; else run systemctl enable l5prgbd.service; fi
fi
if [ -z "$D" ] && command -v udevadm >/dev/null 2>&1; then
  run udevadm control --reload-rules
  run udevadm trigger --subsystem-match=hidraw
fi
if [ -z "$D" ] && ! systemd_here; then say "no systemd here: start $BIN_DST from your init system at boot instead"; fi
say "done. Check it with: systemctl status l5prgbd    Remove it with: sudo $0 --uninstall"
