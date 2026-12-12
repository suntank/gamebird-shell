#!/bin/bash
# From SSH with the handheld idle at its menu. Never run the emulator as root.
set -eu
[ "$(id -u)" != 0 ] || { echo "Run as gamebird" >&2; exit 1; }
menu=$(pgrep -u "$(id -u)" -x gbshell)
if [[ ! $menu =~ ^[0-9]+$ ]] || pgrep -x 'retroarch|mupen64plus|gblaunch' >/dev/null; then
    echo "Expected one idle Game Bird menu" >&2
    exit 1
fi
sudo -n true
log=$(mktemp /tmp/gb64-console.XXXXXXXX)
cleanup() {
    kill -CONT "$menu" || true
    # A disconnected SSH client can close stdout before the session ends.
    cat "$log" || true
    unlink "$log"
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
kill -STOP "$menu"
# linuxraw needs a controlling VT. Allocate a spare one without switching the
# active keyboard or changing tty1. Drop privileges before running Python.
sudo -n openvt -w -- /usr/bin/setpriv --reuid="$(id -u)" --regid="$(id -g)" --init-groups \
    env HOME="$HOME" XDG_RUNTIME_DIR="/run/user/$(id -u)" /bin/bash -c \
    'exec python3 "$@" > "$0" 2>&1' "$log" "$(realpath "$(dirname "$0")/bench.py")" "$@"
