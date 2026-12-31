#!/usr/bin/env python3
"""Test TV connector transitions with a sysfs fixture, never the real display."""

import os
from pathlib import Path
import subprocess
import tempfile
import unittest


SOURCE = Path(__file__).resolve().parents[1] / "scripts/tv-mode-manager.sh"
# Load the real function definitions without executing the service entry point.
DEFINITIONS = SOURCE.read_text().split('\ncase "${1:---watch}" in\n', 1)
assert len(DEFINITIONS) == 2


class DisplayTransitions(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="gamebird-tv-display-")
        self.root = Path(self.temporary.name)
        self.drm = self.root / "drm"
        self.drm.mkdir()
        self.panel = self.card(0, "spi0.0", "Unknown-1")
        self.hdmi = self.card(1, "vc4", "HDMI-A-1")
        self.decoy = self.card(2, "spi0.01", "Unknown-1")
        self.hdmi.with_name("modes").write_text("1920x1080\n1280x720\n")
        self.hdmi.with_name("enabled").write_text("enabled\n")
        self.graphics = self.root / "graphics"
        self.dev = self.root / "dev"
        self.dev.mkdir()
        self.framebuffer(0, self.drm / "card0")
        self.framebuffer(1, self.drm / "card1")
        self.tasks = self.root / "cgroup.procs"
        self.tasks.write_text("103\n")
        for pid, command in [(103, "gbshell"), (104, "gblaunch"), (105, "retroarch"),
                             (106, "plastic-platoon"), (107, "bash")]:
            path = self.root / "proc" / str(pid)
            path.mkdir(parents=True)
            (path / "comm").write_text(command + "\n")
        self.bin = self.root / "bin"
        self.bin.mkdir()
        # A real kernel status file reads connected/disconnected after accepting
        # detect/off. Emulate only that readback contract; writes are real files.
        reader = self.bin / "cat"
        reader.write_text(
            "#!/usr/bin/env python3\n"
            "from pathlib import Path\n"
            "import sys\n"
            "p = Path(sys.argv[1])\n"
            "value = p.read_text().strip()\n"
            "if p.with_name('reject').exists(): value = 'connected'\n"
            "else: value = {'off': 'disconnected', 'detect': 'connected'}.get(value, value)\n"
            "if p.read_text().strip() != value: p.write_text(value + '\\n')\n"
            "print(value)\n"
        )
        reader.chmod(0o755)
        self.environment = dict(os.environ, PATH=str(self.bin) + os.pathsep + os.environ["PATH"])

    def tearDown(self):
        self.temporary.cleanup()

    def card(self, number, hardware, connector):
        device = self.root / "devices" / hardware
        device.mkdir(parents=True, exist_ok=True)
        card = self.drm / f"card{number}"
        card.mkdir()
        (card / "device").symlink_to(device)
        output = self.drm / f"card{number}-{connector}"
        output.mkdir()
        status = output / "status"
        status.write_text("connected\n")
        return status

    def framebuffer(self, number, parent):
        fb = self.graphics / f"fb{number}"
        fb.mkdir(parents=True)
        (fb / "device").symlink_to(parent)
        (self.dev / fb.name).touch()

    def run_functions(self, commands, entry=None):
        # Redirect every privileged path before calling the real service loop.
        script = DEFINITIONS[0] + r'''
            drm_class=$1
            spi_device=$2/devices/spi0.0
            graphics_class=$2/graphics
            fb_devices=$2/dev
            shell_tasks=$2/cgroup.procs
            proc_root=$2/proc
            gpio_driver=$2/gpio
            state_file=$2/mode
            active_input_config=$2/input.cfg
            autoconfig_source_dir=$2/src
            autoconfig_destination_dir=$2/dst
            handheld_input_config=$2/local.cfg
            tv_input_config=$2/tv.cfg
            chown() { :; }
            systemctl() { echo "$*" >> "$drm_class/restarts"; }
        ''' + '\n' + commands + '\n'
        if entry:
            script += 'set -- ' + entry + '\ncase "${1:---watch}" in\n' + DEFINITIONS[1]
        return subprocess.run(
            ["/bin/sh", "-c", script, "tv-display-test", str(self.drm), str(self.root)],
            env=self.environment, capture_output=True, text=True, timeout=5,
        )

    def test_tv_then_handheld_without_repeated_writes(self):
        result = self.run_functions("set_panel_display tv\n")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(self.panel.read_text(), "disconnected\n")
        for untouched in (self.hdmi, self.decoy):
            self.assertEqual(untouched.read_text(), "connected\n")
        modified = self.panel.stat().st_mtime_ns
        result = self.run_functions("set_panel_display tv\n")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(self.panel.stat().st_mtime_ns, modified)
        result = self.run_functions("set_panel_display handheld\n")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(self.panel.read_text(), "connected\n")
        modified = self.panel.stat().st_mtime_ns
        result = self.run_functions("set_panel_display handheld\n")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(self.panel.stat().st_mtime_ns, modified)

    def test_rejected_transition_keeps_existing_handheld(self):
        self.panel.with_name("reject").touch()
        result = self.run_functions(
            'state_file="$2/mode"\n'
            'active_input_config="$2/input.cfg"\n'
            'gpio_driver="$2/gpio"\n'
            'mkdir -p "$gpio_driver"\n'
            'install_autoconfig() { :; }\n'
            'set_active_input_config() { : > "$active_input_config"; }\n'
            'apply_mode || :\n'
            '[ ! -e "$state_file" ]\n'
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("keeping handheld mode", result.stderr)
        self.assertEqual(self.panel.read_text(), "connected\n")
        self.assertFalse((self.root / "mode").exists())

    def test_existing_handheld_is_not_reprobed(self):
        modified = self.panel.stat().st_mtime_ns
        result = self.run_functions("set_panel_display handheld\n")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(self.panel.stat().st_mtime_ns, modified)

    def test_direct_device_and_profile_refresh(self):
        (self.root / "devices/spi0.0/drm").mkdir()
        self.hdmi.write_text("disconnected\n")
        self.decoy.write_text("disconnected\n")
        result = self.run_functions(r'''
            gpio_driver=$2/gpio
            state_file=$2/mode
            active_input_config=$2/active
            autoconfig_source_dir=$2/src
            autoconfig_destination_dir=$2/dst
            mkdir -p "$gpio_driver/$gpio_device" "$2/src/udev"
            : > "$active_input_config"
            source_profile="$2/src/udev/Test Pad.cfg"
            copy="$2/dst/udev/Test Pad.cfg"
            echo initial > "$source_profile"
            install() { cp "$source_profile" "$copy"; }
            set_active_input_config() { : > "$active_input_config"; }
            readlink() { : > "$drm_class/unexpected-readlink"; return 1; }
            apply_mode || :
            [ "$(cat "$copy")" = initial ]
            echo edited > "$copy"
            apply_mode || :
            [ "$(cat "$copy")" = edited ]
            rm "$copy"
            apply_mode || :
            [ "$(cat "$copy")" = initial ]
            echo changed > "$source_profile"
            i=0
            while [ "$i" -lt 28 ]; do apply_mode || :; i=$((i+1)); done
            [ "$(cat "$copy")" = changed ]
            echo switched > "$source_profile"
            echo connected > "$drm_class/card1-HDMI-A-1/status"
            apply_mode
            [ -e "$state_file" ] && [ "$(cat "$copy")" = switched ]
        ''')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(self.panel.read_text(), "disconnected\n")
        self.assertEqual(self.decoy.read_text(), "disconnected\n")
        self.assertFalse(list(self.root.rglob("unexpected-readlink")))

    def test_only_a_connected_hdmi_with_framebuffer_and_modes_is_usable(self):
        node = self.dev / "fb1"
        node.unlink()
        self.assertEqual(self.run_functions("hdmi_connected").returncode, 1)
        node.touch()
        modes = self.hdmi.with_name("modes")
        modes.write_text("")
        self.assertEqual(self.run_functions("hdmi_connected").returncode, 1)
        modes.write_text("1280x720\n")
        parent = self.graphics / "fb1/device"
        parent.unlink()
        parent.symlink_to(self.drm / "card2/device")
        self.assertEqual(self.run_functions("hdmi_connected").returncode, 1)
        parent.unlink()
        parent.symlink_to(self.drm / "card1/device")
        self.assertEqual(self.run_functions("hdmi_connected").returncode, 0)
        self.hdmi.write_text("disconnected\n")
        self.assertEqual(self.run_functions("hdmi_connected").returncode, 1)

    def test_first_watch_poll_restarts_once_and_unplug_restores_handheld(self):
        # Cable attached between the init service and the monitor's first poll.
        result = self.run_functions(r'''
            mkdir -p "$gpio_driver/$gpio_device"
            echo local > "$handheld_input_config"
            echo tv > "$tv_input_config"
            poll=0
            sleep() {
                poll=$((poll+1))
                case "$poll" in
                  1)
                    [ -e "$state_file" ]
                    [ "$(cat "$active_input_config")" = tv ]
                    [ "$(cat "$gpio_driver/unbind")" = "$gpio_device" ]
                    rmdir "$gpio_driver/$gpio_device" ;;
                  2) echo disconnected > "$drm_class/card1-HDMI-A-1/status" ;;
                  3)
                    [ ! -e "$state_file" ]
                    [ "$(cat "$active_input_config")" = local ]
                    [ "$(cat "$gpio_driver/bind")" = "$gpio_device" ]
                    mkdir "$gpio_driver/$gpio_device" ;;
                  4) exit 0 ;;
                esac
            }
        ''', "--watch")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(self.panel.read_text(), "connected\n")
        self.assertEqual((self.drm / "restarts").read_text().splitlines(),
                         ["try-restart gbshell.service"] * 2)

    def test_first_connect_waits_for_tv_framebuffer_then_encoder(self):
        self.hdmi.with_name("enabled").write_text("disabled\n")
        (self.dev / "fb1").unlink()
        modified = self.hdmi.stat().st_mtime_ns
        result = self.run_functions(r'''
            mkdir -p "$gpio_driver/$gpio_device"
            echo local > "$active_input_config"
            echo tv > "$tv_input_config"
            apply_mode || :
            [ ! -e "$state_file" ] && [ ! -e "$gpio_driver/unbind" ]
            [ "$(cat "$active_input_config")" = local ]
            [ "$(cat "$drm_class/card0-Unknown-1/status")" = connected ]
            : > "$fb_devices/fb1"
            if apply_mode; then exit 10; fi
            [ ! -e "$state_file" ]
            [ ! -e "$gpio_driver/unbind" ]
            echo enabled > "$drm_class/card1-HDMI-A-1/enabled"
            apply_mode
            [ -e "$state_file" ]
            [ "$(cat "$active_input_config")" = tv ]
        ''')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(self.hdmi.stat().st_mtime_ns, modified)

    def test_game_children_and_console_defer_handoff(self):
        result = self.run_functions(r'''
            mkdir -p "$gpio_driver/$gpio_device"
            echo playing > "$active_input_config"
            echo tv > "$tv_input_config"
            for child in 104 105 106 107; do
                printf '103\n%s\n' "$child" > "$shell_tasks"
                if apply_mode; then exit 11; fi
                [ ! -e "$state_file" ]
                [ ! -e "$gpio_driver/unbind" ]
                [ "$(cat "$active_input_config")" = playing ]
                [ "$(cat "$drm_class/card0-Unknown-1/status")" = connected ]
            done
            echo 103 > "$shell_tasks"
            apply_mode
            [ -e "$state_file" ]
            printf '103\n104\n105\n' > "$shell_tasks"
            echo disconnected > "$drm_class/card1-HDMI-A-1/status"
            if apply_mode; then exit 12; fi
            [ -e "$state_file" ]
            [ "$(cat "$active_input_config")" = tv ]
            echo 103 > "$shell_tasks"
            apply_mode
            [ ! -e "$state_file" ]
        ''')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(self.panel.read_text(), "connected\n")

    def test_failed_profile_handoff_restores_panel_and_leaves_buttons_alone(self):
        result = self.run_functions(r'''
            mkdir -p "$gpio_driver/$gpio_device"
            echo playing > "$active_input_config"
            echo tv > "$tv_input_config"
            chown() { return 1; }
            if apply_mode; then exit 11; fi
            [ ! -e "$state_file" ]
            [ ! -e "$gpio_driver/unbind" ]
            [ "$(cat "$active_input_config")" = playing ]
        ''')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("keeping handheld mode", result.stderr)
        self.assertEqual(self.panel.read_text(), "connected\n")

    def test_missing_tv_does_not_trap_player_if_profile_restore_fails(self):
        self.hdmi.write_text("disconnected\n")
        self.panel.write_text("disconnected\n")
        result = self.run_functions(r'''
            mkdir -p "$gpio_driver"
            echo external > "$active_input_config"
            : > "$state_file"
            chown() { return 1; }
            apply_mode
            [ ! -e "$state_file" ]
            [ "$(cat "$gpio_driver/bind")" = "$gpio_device" ]
        ''')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("could not restore", result.stderr)
        self.assertEqual(self.panel.read_text(), "connected\n")

    def test_restore_both_gamepad_drivers_without_overwriting_active_game_input(self):
        result = self.run_functions(r'''
            mkdir -p "$gpio_driver/$gpio_device" "$2/src/linuxraw" "$2/src/udev"
            echo local > "$active_input_config"
            echo built-in > "$2/src/linuxraw/GameBird Controls.cfg"
            echo usb > "$2/src/udev/External Controller.cfg"
            echo tv > "$tv_input_config"
            install() { cp "$7" "$8"; }
            apply_mode
            [ "$(cat "$2/dst/linuxraw/GameBird Controls.cfg")" = built-in ]
            [ "$(cat "$2/dst/udev/External Controller.cfg")" = usb ]
            echo external > "$active_input_config"
            apply_mode || :
            [ "$(cat "$active_input_config")" = external ]
        ''')
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_restarted_watcher_recovers_switch_after_game_exits(self):
        # Interrupt the watcher after a failed restart with TV mode committed.
        interrupted = self.run_functions(r'''
            mkdir -p "$gpio_driver/$gpio_device"
            echo tv > "$tv_input_config"
            systemctl() { return 1; }
            sleep() { exit 0; }
        ''', "--watch")
        self.assertEqual(interrupted.returncode, 0, interrupted.stderr)
        self.assertTrue((self.root / "mode.restart").exists())
        self.assertTrue((self.root / "mode").exists())
        result = self.run_functions(r'''
            rmdir "$gpio_driver/$gpio_device"
            printf '103\n104\n' > "$shell_tasks"
            echo playing > "$active_input_config"
            poll=0
            sleep() {
                poll=$((poll+1))
                case "$poll" in
                  1)
                    [ ! -e "$drm_class/restarts" ]
                    [ -e "$state_file.restart" ]
                    echo 103 > "$shell_tasks" ;;
                  2) [ ! -e "$state_file.restart" ] ;;
                  3) exit 0 ;;
                esac
            }
        ''', "--watch")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual((self.root / "input.cfg").read_text(), "playing\n")
        self.assertEqual((self.drm / "restarts").read_text().splitlines(),
                         ["try-restart gbshell.service"])

    def test_retry_failed_restart_without_reapplying_display_change(self):
        result = self.run_functions(r'''
            mkdir -p "$gpio_driver/$gpio_device"
            echo tv > "$tv_input_config"
            systemctl() {
                echo "$*" >> "$drm_class/restarts"
                [ "$poll" -gt 0 ]
            }
            poll=0
            sleep() {
                poll=$((poll+1))
                if [ "$poll" = 1 ]; then echo in_use > "$active_input_config"; fi
                if [ "$poll" = 3 ]; then exit 0; fi
            }
        ''', "--watch")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual((self.root / "input.cfg").read_text(), "in_use\n")
        self.assertEqual((self.drm / "restarts").read_text().splitlines(),
                         ["try-restart gbshell.service"] * 2)


if __name__ == "__main__":
    unittest.main()
