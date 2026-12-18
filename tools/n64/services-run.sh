#!/bin/bash
# Compare the two services still active while gbshell waits for RetroArch.
# The candidate processes run as the menu user, never as system services.
set -euo pipefail
here=$(dirname "$(realpath "$0")")
if [[ $# -lt 3 || ( $1 != installed && $1 != combined ) ]]; then
    echo "Usage: bash services-run.sh installed|combined ROM OUT [bench.py arguments]" >&2
    exit 2
fi
mode=$1
shift
units=(gbhud.service gamebird-tv-mode.service)
check_units() {
    local unit
    for unit in "${units[@]}"; do
        systemctl is-active --quiet "$unit" || return 1
        [[ $(systemctl show -p FreezerState --value "$unit") == "$1" ]] || return 1
    done
}
if [[ $(id -u) == 0 || -e /run/gamebird-tv-mode || -e "$2" ||
      ! $(pgrep -u "$(id -u)" -x gbshell) =~ ^[0-9]+$ ||
      $(cat /sys/class/drm/card*-HDMI-A-*/status) != disconnected ||
      $(cat /sys/class/drm/card*-SPI-*/status) != connected ||
      ! -e /sys/bus/platform/drivers/gpio-keys/gamebird-controls ]] ||
    pgrep -x 'retroarch|gblaunch|mupen64plus' >/dev/null || ! check_units running; then
    echo "Expected an idle handheld, active services and a fresh output directory" >&2
    exit 1
fi
sudo -n true
hud=
tv=
installed_hud=$(systemctl show -p MainPID --value gbhud.service)
installed_tv=$(systemctl show -p MainPID --value gamebird-tv-mode.service)
stamp() {
    date -Ins
    vcgencmd get_throttled
    vcgencmd measure_temp
    local unit pid
    for unit in "${units[@]}"; do
        echo "$unit $(head -1 /sys/fs/cgroup/system.slice/"$unit"/cpu.stat)"
    done
    # Same accounting for both builds, including reaped helper processes.
    for pid in "${hud:-$installed_hud}" "${tv:-$installed_tv}"; do
        awk '{print $1,$2,$3,"ticks",$14+$15+$16+$17}' "/proc/$pid/stat"
    done
}
cleanup() {
    local status=$? pid unit
    trap - EXIT
    trap '' HUP INT TERM
    for pid in "$hud" "$tv"; do
        if [[ -n $pid ]]; then
            kill -TERM "$pid" 2>/dev/null || true
            wait "$pid" || true
        fi
    done
    if [[ $paused == yes ]]; then
        sudo -n systemctl thaw "${units[@]}" || {
            for unit in "${units[@]}"; do sudo -n systemctl thaw "$unit" || true; done
        }
        check_units running || { echo "Check HUD and TV manager state" >&2; status=1; }
    fi
    rm -rf -- "$work"
    exit "$status"
}

echo "services=$mode ticks_per_second=$(getconf CLK_TCK)"
if [[ $mode == combined ]]; then
    bundle=${GB_HANDHELD_BUNDLE:?Set GB_HANDHELD_BUNDLE to the extracted test bundle}
    [[ -x "$bundle/bin/gbhud" && -f "$bundle/scripts/tv-mode-manager.sh" ]]
    sha256sum "$bundle/bin/gbhud" "$bundle/scripts/tv-mode-manager.sh"
    profiles=$HOME/gamebird-shell/config/retroarch-autoconfig
    for f in "$profiles"/*/*.cfg; do
        cmp -s "$f" "$HOME/.config/retroarch/autoconfig/${f#"$profiles"/}" || exit 1
    done
    work=$(mktemp -d /tmp/gb64-services.XXXXXXXX)
    paused=no
    trap cleanup EXIT
    trap 'exit 1' HUP INT TERM
    cp -r "$profiles" "$work/profiles"
    cp /run/gamebird-retroarch-input.cfg "$work/input.cfg"
    # Read live connector state. Redirect all profile writes and abort on a
    # mode change, without asking systemd to restart the installed shell.
    sed -e "s|^state_file=.*|state_file=$work/tv-mode|" \
        -e "s|^active_input_config=.*|active_input_config=$work/input.cfg|" \
        -e "s|^autoconfig_destination_dir=.*|autoconfig_destination_dir=$work/profiles|" \
        -e '/systemctl try-restart gbshell.service/c\        exit 1' \
        "$bundle/scripts/tv-mode-manager.sh" > "$work/tv.sh"
    paused=yes
    sudo -n systemctl freeze "${units[@]}"
    "$bundle/bin/gbhud" > "$work/hud.log" 2>&1 & hud=$!
    /bin/sh "$work/tv.sh" --watch > "$work/tv.log" 2>&1 & tv=$!
    sleep 2
    check_units frozen
    grep -F 'GameBird Controls' "$work/hud.log"
    kill -0 "$tv" "$hud"
fi
stamp
bash "$here/pi-run.sh" "$@"
stamp
if [[ $mode == combined ]]; then
    check_units frozen
    kill -0 "$tv" "$hud"
    [[ ! -s "$work/tv.log" && ! -e "$work/tv-mode" ]]
else
    check_units running
fi
