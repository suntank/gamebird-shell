#!/usr/bin/env python3
"""Replay synthetic menus on an idle Game Bird. Restore the panel in memory."""
import mmap
import os
from pathlib import Path
import signal
import subprocess
import sys
import time


def check(condition, message):
    if not condition:
        raise SystemExit(message)


def contents(path):
    return Path(path).read_text().strip()


def check_idle():
    check(not Path("/run/gamebird-tv-mode").exists(), "TV mode active")
    for proc in Path("/proc").glob("[0-9]*"):
        try:
            name = (proc / "comm").read_bytes().strip()
        except FileNotFoundError:
            continue
        check(name not in (b"retroarch", b"gblaunch", b"mupen64plus"), "game active")


def main(executable, rounds):
    executable = Path(executable).resolve(strict=True)
    check(executable.is_file() and 1 <= rounds <= 4, "expected executable and 1-4 rounds")
    check(Path("assets/system-art/gb-icon.png").is_file() and
          Path("assets/system-art/apps-icon.png").is_file(), "run from the checkout root")
    fb = Path("/sys/class/graphics/fb1")
    check(contents(fb / "name").startswith("panel-mipi-dbi") and
          [contents(fb / key) for key in ("bits_per_pixel", "stride", "virtual_size", "pan")] ==
          ["16", "480", "240,240", "0,0"], "requires the 240-square RGB565 panel on fb1")
    stats = Path("/sys/bus/spi/devices/spi0.0/statistics")
    check((fb / "device").samefile(stats.parent), "unexpected SPI device")
    pid = int(subprocess.check_output(["pgrep", "-u", str(os.getuid()), "-x", "gbshell"]))
    proc = Path("/proc") / str(pid)
    handle = os.pidfd_open(pid)
    check(b"/dev/fb1\0" in (proc / "cmdline").read_bytes(), "shell is not on fb1")
    check_idle()

    def counters():
        return [int(contents(stats / key)) for key in ("bytes_tx", "errors", "timedout")]

    counters()
    with open("/dev/fb1", "r+b", buffering=0) as device, mmap.mmap(device.fileno(), 115200) as panel:
        # The installed shell can be in a kernel wait closing evdev probes.
        until = time.monotonic() + 2
        while contents(proc / "stat").split()[2] == "D" and time.monotonic() < until:
            time.sleep(.02)
        check(contents(proc / "stat").split()[2] in ("R", "S"), "shell is not running")
        saved = None
        try:
            signal.pidfd_send_signal(handle, signal.SIGSTOP)
            time.sleep(.2)
            check(contents(proc / "stat").split()[2] == "T", "shell did not pause")
            check_idle()
            saved = panel[:]
            for i in range(rounds):
                for scene in ("home", "browser"):
                    for mode in (("full", "rows") if i % 2 == 0 else ("rows", "full")):
                        check_idle()
                        check(contents(proc / "stat").split()[2] == "T", "shell resumed")
                        start, errors, timeouts = counters()
                        result = subprocess.run([executable, mode, scene], stdin=device,
                                                stdout=subprocess.PIPE, text=True, check=True, timeout=10)
                        time.sleep(.2)
                        end, e, t = counters()
                        check((e, t) == (errors, timeouts), "SPI error")
                        print(result.stdout, "spi_bytes=", (end - start) % (1 << 32), sep="", flush=True)
        finally:
            try:
                if saved is not None:
                    panel[:] = saved
                    time.sleep(.2)
                    check(panel[:] == saved, "panel restore mismatch")
            finally:
                signal.pidfd_send_signal(handle, signal.SIGCONT)
                os.close(handle)


if __name__ == "__main__":
    for sig in (signal.SIGHUP, signal.SIGTERM):
        signal.signal(sig, lambda *_: sys.exit(1))
    main(sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 2)
