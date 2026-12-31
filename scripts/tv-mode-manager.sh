#!/bin/sh
# Switch between the GamePi13 panel and HDMI without leaving the GPIO buttons
# active while the console is being used as a TV system.
set -eu

state_file=/run/gamebird-tv-mode
active_input_config=/run/gamebird-retroarch-input.cfg
config_dir=/home/gamebird/gamebird-shell/config
handheld_input_config=$config_dir/retroarch-input-gamebird.cfg
tv_input_config=$config_dir/retroarch-tv-input.cfg
autoconfig_source_dir=$config_dir/retroarch-autoconfig
autoconfig_destination_dir=/home/gamebird/.config/retroarch/autoconfig
gpio_device=gamebird-controls
gpio_driver=/sys/bus/platform/drivers/gpio-keys
drm_class=/sys/class/drm
graphics_class=/sys/class/graphics
fb_devices=/dev
shell_tasks=/sys/fs/cgroup/system.slice/gbshell.service/cgroup.procs
proc_root=/proc
spi_device=/sys/bus/spi/devices/spi0.0
last_display_error=
profile_checks_left=0

# Restarting gbshell also kills its children. Leave its display, buttons and
# active input file alone until the game (or console) has actually returned.
# Reading cgroup.procs avoids a process-table scan on the Zero 2 W.
shell_busy() {
  if [ -r "$shell_tasks" ]; then
    while IFS= read -r pid; do
      if IFS= read -r name 2>/dev/null < "$proc_root/$pid/comm"; then
        case "$name" in gbshell|gbshell-start.s*) ;; *) return 0 ;; esac
      fi
    done < "$shell_tasks"
    return 1
  fi
  # Older images without unified cgroups still run games under gblaunch.
  pgrep -x 'gblaunch|retroarch' >/dev/null 2>&1
}

hdmi_framebuffer_ready() {
  # Match both fbdev parent layouts accepted by gbshell-start.sh. HPD can
  # arrive well before KMS publishes a usable framebuffer, especially at boot.
  card=${1%-HDMI-A-*}
  for fb in "$graphics_class"/fb[0-9]*; do
    [ -e "$fb/device" ] && [ -e "$fb_devices/${fb##*/}" ] || continue
    if [ "$fb/device" -ef "$card" ] || [ "$fb/device" -ef "$card/device" ]; then
      return 0
    fi
  done
  return 1
}

hdmi_connected() {
  for status in "$drm_class"/card*-HDMI-A-*/status; do
    [ -r "$status" ] || continue
    IFS= read -r connection < "$status" && [ "$connection" = connected ] || continue
    connector=${status%/status}
    # A vc4 framebuffer can outlive the link. During a hotplug the connector
    # reports connected before it has an active encoder or valid timings.
    if [ -e "$connector/enabled" ]; then
      IFS= read -r encoder < "$connector/enabled" && [ "$encoder" = enabled ] || continue
    fi
    if [ -e "$connector/modes" ]; then
      IFS= read -r timing < "$connector/modes" && [ -n "$timing" ] || continue
    fi
    hdmi_framebuffer_ready "$connector" && return 0
  done
  return 1
}

# RetroArch's KMS backend scans usable DRM connectors across cards. The early
# splash can register the SPI card first, so framebuffer numbers cannot select
# HDMI for games. Force only the hardware-matched panel connector off in TV
# mode; restore normal detection when returning to the handheld. This keeps
# both DRM devices registered and avoids disturbing render-node numbering.
set_panel_display() {
  panel_error=
  panel_force=${2:-}
  if [ "$1" = tv ]; then
    panel_request=off
    panel_expected=disconnected
  else
    panel_request=detect
    panel_expected=connected
  fi

  for panel_card in "$drm_class"/card[0-9]*; do
    panel_number=${panel_card##*/card}
    case "$panel_number" in ''|*[!0-9]*) continue ;; esac
    if [ -d "$spi_device/drm" ]; then
      # Both paths resolve to the same device on the GamePi13. Use the
      # shell's inode comparison instead of spawning readlink per card.
      [ "$panel_card/device" -ef "$spi_device" ] || continue
    else
      # Older drivers may register the DRM card below a child device.
      panel_device=$(readlink -f "$panel_card/device") || continue
      case "$panel_device" in
        */spi0.0|*/spi0.0/*) ;;
        *) continue ;;
      esac
    fi
    panel_found=0
    for panel_status in "$panel_card"-*/status; do
      [ -e "$panel_status" ] || continue
      panel_found=1
      IFS= read -r panel_current < "$panel_status" || {
        panel_error="cannot read $panel_status"
        return 1
      }
      # Reprobing every second can cause flicker. Touch sysfs only on a change.
      if [ "$panel_current" = "$panel_expected" ] && [ "$panel_force" != force ]; then
        continue
      fi
      if ! { printf '%s\n' "$panel_request" > "$panel_status"; } 2>/dev/null; then
        panel_error="cannot set $panel_status to $panel_request"
        return 1
      fi
      panel_current=$(cat "$panel_status") || panel_current=unknown
      if [ "$panel_current" != "$panel_expected" ]; then
        panel_error="$panel_status did not become $panel_expected"
        return 1
      fi
    done
    if [ "$panel_found" = 0 ]; then
      panel_error="no connector status found for $panel_card"
      return 1
    fi
  done
  return 0
}

set_active_input_config() {
  source=$1
  # Keep this distinct from gbshell's own atomic-write temporary file.
  temporary="${active_input_config}.tv-mode.tmp"
  if [ -r "$source" ]; then
    cp "$source" "$temporary" || return 1
  elif [ "$source" = "$handheld_input_config" ]; then
    # A missing saved handheld profile is valid: RetroArch will use its
    # controller autoconfiguration instead of failing launch validation.
    : > "$temporary" || return 1
  else
    return 1
  fi
  # gbshell runs as the gamebird user and refreshes the handheld bindings just
  # before launching RetroArch.  Keep the volatile handoff writable by it.
  chown gamebird:gamebird "$temporary" || return 1
  chmod 0644 "$temporary" || return 1
  mv -f "$temporary" "$active_input_config"
}

install_autoconfig() {
  [ -d "$autoconfig_source_dir" ] || return 0
  for driver in linuxraw udev; do
    source_dir=$autoconfig_source_dir/$driver
    destination_dir=$autoconfig_destination_dir/$driver
    [ -d "$source_dir" ] || continue
    [ -d "$destination_dir" ] || mkdir -p "$destination_dir"
    for profile in "$source_dir"/*.cfg; do
      [ -r "$profile" ] || continue
      destination="$destination_dir/${profile##*/}"
      # Restored copies can predate identical source files. Check missing
      # profiles every poll, existing content on startup, switches and every
      # 30 polls. Leave the one-second display and GPIO checks independent.
      if [ "$profile_checks_left" -gt 0 ] && [ -r "$destination" ]; then continue; fi
      if [ ! -r "$destination" ] || ! cmp -s "$profile" "$destination"; then
        install -o gamebird -g gamebird -m 0644 "$profile" "$destination"
      fi
    done
  done
}

apply_mode() {
  if shell_busy; then return 1; fi
  if hdmi_connected; then
    mode=tv
  else
    mode=handheld
  fi

  previous=handheld
  [ -e "$state_file" ] && previous=tv

  if [ "$mode" != "$previous" ]; then profile_checks_left=0; fi
  install_autoconfig
  if [ "$profile_checks_left" -eq 0 ]; then profile_checks_left=30; fi
  profile_checks_left=$((profile_checks_left - 1))

  # A game may have started while HDMI modes or profiles were being read.
  if [ "$mode" != "$previous" ] && shell_busy; then return 1; fi
  if ! set_panel_display "$mode"; then
    display_error=$panel_error
    if [ "$display_error" != "$last_display_error" ]; then
      echo "GameBird TV mode: $display_error; keeping $previous mode" >&2
      last_display_error=$display_error
    fi
    # A partly completed transition must not send the launcher, games and
    # controllers to different outputs. Restore the prior panel state first.
    if [ "$mode" != "$previous" ]; then
      set_panel_display "$previous" force || true
    fi
    mode=$previous
  else
    last_display_error=
  fi

  if [ "$mode" != "$previous" ] || [ ! -e "$active_input_config" ]; then
    profile=$handheld_input_config
    if [ "$mode" = tv ]; then profile=$tv_input_config; fi
    if ! set_active_input_config "$profile"; then
      if [ "$mode" = tv ] && [ "$previous" = handheld ]; then
        echo "GameBird TV mode: cannot prepare $profile; keeping handheld mode" >&2
        set_panel_display handheld force || :
        return 1
      fi
      # Never strand the player on a disconnected TV. The shell also writes
      # this runtime file when it starts and before launching RetroArch.
      echo "GameBird TV mode: could not restore $profile" >&2
    fi
  fi

  # Record the handoff in /run before changing the marker that the launcher
  # reads. A watcher restart must not lose a pending display switch. The
  # boot-time --apply runs before gbshell, so it needs no restart.
  if [ "$mode" != "$previous" ] && [ "${1:-}" = --watch ]; then
    : > "$state_file.restart"
  fi
  if [ "$mode" = tv ]; then
    if [ "$previous" != tv ]; then : > "$state_file"; fi
    if [ -e "$gpio_driver/$gpio_device" ]; then
      printf '%s' "$gpio_device" > "$gpio_driver/unbind"
    fi
  else
    if [ "$previous" = tv ]; then rm -f "$state_file"; fi
    if [ ! -e "$gpio_driver/$gpio_device" ]; then
      printf '%s' "$gpio_device" > "$gpio_driver/bind"
    fi
  fi

  [ "$mode" != "$previous" ]
}

case "${1:---watch}" in
  --apply)
    apply_mode || true
    ;;
  --watch)
    # A cable change between --apply and this service starting still needs a
    # restart, as does one observed on the first poll after monitor recovery.
    while :; do
      apply_mode --watch || :
      if [ -e "$state_file.restart" ] && ! shell_busy; then
        # gbshell-start.sh reads state_file and selects the correct framebuffer.
        if systemctl try-restart gbshell.service; then rm -f "$state_file.restart"; fi
      fi
      sleep 1
    done
    ;;
  *)
    echo "usage: $0 [--apply|--watch]" >&2
    exit 2
    ;;
esac
