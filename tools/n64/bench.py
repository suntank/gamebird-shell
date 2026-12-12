#!/usr/bin/env python3
"""Cold-boot N64 benchmarks. All emulator-writable files live in a temporary HOME."""
import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import platform
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
RA = Path.home() / ".config/retroarch"
PIN = "81616bec8a0ca8c6edb7a6607d3bdef58bcfaa6119c06e0765a7960f32bc0d4f"
SMASH = "15592e79d3c5295cef4371d4992f0bd25bec2102fc29644c93e682f7ea99ef3d"
EXTREME = "9e67bc574e40ef273759d587972655003d5213e625bfa68d3071dc9782d2071c"


def digest(path):
    sha = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            sha.update(chunk)
    return sha.hexdigest()


def identify(path):
    with path.open("rb") as f:
        header = f.read(64)
    if path.suffix.lower() not in (".z64", ".v64", ".n64") or path.stat().st_size < 4096:
        raise ValueError("Expected a raw N64 cartridge image")
    swap = {bytes.fromhex(magic): mask for magic, mask in
            [("80371240", 0), ("37804012", 1), ("40123780", 3)]}.get(header[:4])
    if swap is None:
        raise ValueError("Unrecognized N64 byte order")
    h = bytes(header[i ^ swap] for i in range(64))
    region = chr(h[62])
    if region not in "EJPDFISUXY":
        raise ValueError(f"Unverified VI target for region {region!r}")
    return dict(sha256=digest(path), title=h[32:52].decode("ascii", "replace").strip(" \0"),
                revision=h[63], region=region, hz=60 if region in "EJ" else 50)


def intervals(times):
    ms = sorted((b-a)/1e6 for a, b in zip(times, times[1:]))
    if not ms:
        return None
    return {name: round(ms[math.ceil(len(ms)*p)-1], 3)
            for name, p in [("p50", .5), ("p95", .95), ("p99", .99), ("max", 1)]}


def time_share(events, begin, end, seconds):
    started = None
    spans = []
    for kind, t in events:
        if kind == begin:
            started = t
        elif kind == end and started is not None:
            spans.append(t-started)
            started = None
    return round(sum(spans) / 1e7 / seconds, 2) if spans else None


def summarize(lines, start, count, hz, standalone, host, *, allow_static=False):
    events = [(kind, int(t)) for kind, t in (line.split() for line in lines)]
    vis = [t for kind, t in events if kind == "V"]
    if len(vis) != start + count or any(b <= a for a, b in zip(vis, vis[1:])):
        raise ValueError("Incomplete or invalid VI trace")
    vis = vis[start-1:]
    window = [(kind, t) for kind, t in events if vis[0] < t <= vis[-1]]
    kinds = [k for k, _ in window]
    frames = [t for k, t in window if k == "F"]
    if len(frames) < 2 and not allow_static:
        raise ValueError("No measurable frame submissions")
    seconds = (vis[-1]-vis[0])/1e9
    worst = max((b-a for a, b in zip(vis, vis[hz:])), default=None)
    return dict(speed_pct=round(100*count/(seconds*hz), 3),
                slowest_second_pct=round(1e11/worst, 3) if worst else None,
                vi_ms=intervals(vis), submitted_frames=len(frames), submission_ms=intervals(frames),
                display_list_pct=time_share(window, "D", "d", seconds),
                update_screen_pct=time_share(window, "S", "s", seconds),
                shader_build_pct=time_share(window, "C", "c", seconds),
                video_callback_pct=time_share(window, "F", "R", seconds),
                egl_swap_pct=time_share(window, "B", "E", seconds),
                flip_requests=kinds.count("k") if "K" in kinds else None,
                drm_events=kinds.count("H") if "H" in kinds else None,
                atomic_commits=kinds.count("Q") if "Q" in kinds else None,
                drm_errors=kinds.count("!") if "K" in kinds else None,
                alsa_writes=kinds.count("A"),
                sdl_sync_pauses=kinds.count("P") if standalone and "M" in kinds else None,
                alsa_epipe=kinds.count("X") if not host and "A" in kinds else None,
                sdl_starved_callbacks=kinds.count("U") if standalone and "M" in kinds else None)


def retroarch(args, work, rom, mode, save_check=None):
    # Mirror Game Bird's append order. Never give RetroArch a writable reference
    # to persistent core options, playlists, SRAM, or Continue directories.
    base = work / "base.cfg"
    allowed = {"aspect_ratio_index", "video_force_aspect", "video_aspect_ratio",
               "video_aspect_ratio_auto", "video_vsync", "video_smooth", "video_refresh_rate",
               "video_context_driver", "video_scale_integer", "audio_sync", "audio_out_rate",
               "audio_rate_control", "audio_rate_control_delta", "audio_resampler", "audio_volume"}
    original = (RA / "retroarch.cfg").read_text().splitlines() if not args.host else []
    base.write_text("".join(s+"\n" for s in original if s.partition("=")[0].strip() in allowed))
    options = work / "core-options.cfg"
    shutil.copyfile(args.config / "retroarch-mupen64plus-options.cfg", options)
    configs = [args.config / "retroarch-gamebird.cfg", args.config / "retroarch-n64.cfg"]
    if not args.host:
        configs.append(args.input)
    if mode in ("buffer-128", "vsync-off"):
        configs.append(HERE / (mode + ".cfg"))
    core = args.fast_core if mode == "fast" else args.lr
    guard = work / "scratch.cfg"
    settings = dict(core_options_path=options, savefile_directory=work, savestate_directory=work,
                    system_directory=work, config_save_on_exit="false", auto_overrides_enable="false",
                    savestate_auto_load="false", savestate_auto_save="false", network_cmd_enable="false",
                    content_history_write="false", audio_enable="true", audio_mute_enable="false",
                    joypad_autoconfig_dir=args.config / "retroarch-autoconfig")
    if mode == "fast" and args.fast_audio_ms is not None:
        settings["audio_latency"] = args.fast_audio_ms
    if args.host:
        settings.update(video_threaded="false", gamemode_enable="false", video_fullscreen="false", video_windowed_fullscreen="false",
                        video_window_width="240", video_window_height="240",
                        video_window_custom_size_enable="true", input_driver="x", input_joypad_driver="sdl2",
                        input_overlay_enable="false", audio_driver="sdl2", audio_device="")
    if save_check:
        settings.update(savestate_auto_save="true" if save_check == "save" else "false",
                        savestate_auto_load="true" if save_check == "load" else "false",
                        sort_savestates_enable="false", sort_savefiles_enable="false")
    guard.write_text("".join(f'{k} = "{v}"\n' for k, v in settings.items()))
    configs.append(guard)
    for p in configs:
        if not p.is_file() or "|" in str(p):
            raise ValueError(f"Missing or invalid Game Bird configuration: {p}")
    return [args.ra, "--verbose", "--config", base, "--appendconfig", "|".join(map(str, configs)),
            "-L", core, rom], [core, base, options, *configs]


def standalone(args, work, rom):
    plugin = args.plugins
    core, audio = args.measured / "core.so", args.measured / "audio.so"
    video = plugin / "mupen64plus-video-glide64mk2.so"
    rsp = plugin / "mupen64plus-rsp-hle.so"
    pad = plugin / "mupen64plus-input-sdl.so"
    cmd = [args.m64, "--configdir", work, "--datadir", args.data,
           "--plugindir", plugin, "--corelib", core, "--gfx", video, "--audio", audio,
           "--input", pad, "--rsp", rsp, "--emumode", "2", "--noosd",
           "--windowed" if args.host else "--fullscreen", "--resolution", "240x240"]
    for setting in ["Video-Glide64mk2[aspect]=0", "Video-Glide64mk2[autoframeskip]=False",
                    "Video-Glide64mk2[maxframeskip]=0", "Audio-SDL[AUDIO_SYNC]=True",
                    "Audio-SDL[RESAMPLE]=src-sinc-fastest",
                    f"Core[SaveSRAMPath]={work}", f"Core[SaveStatePath]={work}"]:
        cmd.extend(["--set", setting])
    return [*cmd, rom], [core, audio, video, rsp, pad, args.data / "mupen64plus.ini",
                         args.data / "InputAutoCfg.ini", args.data / "Glide64mk2.ini"]


def check_saves(args):
    # Use regular, graceful RetroArch exits so SRAM and auto states are flushed.
    with tempfile.TemporaryDirectory(prefix="gb64-saves-") as tmp:
        work = Path(tmp)
        rom = work / ("game" + args.rom.suffix.lower())
        shutil.copyfile(args.rom, rom)
        env = dict(os.environ, HOME=tmp, XDG_CONFIG_HOME=tmp, XDG_DATA_HOME=tmp,
                   XDG_CACHE_HOME=tmp, XDG_STATE_HOME=tmp, TMPDIR=tmp)
        env.pop("GAMEBIRD_N64_SHADER_KEYS", None)
        if args.spi:
            env["LD_PRELOAD"] = str(args.spi)
        elif args.save_check == "fast":
            env["GAMEBIRD_N64_SHADER_KEYS"] = str(work / "scratch.keys")
        for which in ("save", "load"):
            cmd, _ = retroarch(args, work, rom, args.save_check, save_check=which)
            log = args.out / (which + ".log")
            with log.open("w") as stream:
                subprocess.run(cmd + ["--max-frames=150"], cwd=tmp, env=env, stdout=stream,
                               stderr=subprocess.STDOUT, check=True, timeout=args.timeout)
            print(which, [(p.name, p.stat().st_size) for p in work.glob("game.*") if p != rom])
            if not all((work / name).stat().st_size for name in ("game.state.auto", "game.srm")):
                raise ValueError("Missing scratch state or SRAM")
            if which == "load" and not any("Auto-loading save state" in line and "succeeded" in line
                                           for line in log.read_text(errors="replace").splitlines()):
                raise ValueError("Could not verify scratch state reload")


def frame_checksums(log, start, count):
    """Read the pre-swap RGBA checksums in submission order, including the VI."""
    lines = log.read_text(errors="replace").splitlines()
    frames = [(int(v), digest) for _, v, digest in
              (line.split() for line in lines if line.startswith("GB_PIXEL "))]
    if not frames or len({digest for _, digest in frames}) < 2:
        raise ValueError("No changing frames to verify")
    previous = start
    for vi, digest in frames:
        if not previous < vi <= start + count:
            raise ValueError("Frame outside requested VI window or out of order")
        if len(digest) != 8 or any(c not in "0123456789abcdef" for c in digest):
            raise ValueError("Invalid frame checksum")
        previous = vi
    return frames


def verify_spi(metrics, log):
    # A real flip can complete one VI beyond the measured boundary.
    n = metrics["submitted_frames"]
    if ("Game Bird SPI damage enabled" not in log or "Game Bird SPI disabled" in log
            or metrics["drm_errors"] != 0 or metrics["flip_requests"] != n
            or any(not metrics[k] or abs(metrics[k] - n) > 1
                   for k in ("atomic_commits", "drm_events"))):
        raise ValueError("Incomplete SPI presentation or fallback to full flips")


def run(args, mode, info, out, probe):
    is_m64 = mode == "standalone"
    with tempfile.TemporaryDirectory(prefix="gb64-") as tmp:
        work = Path(tmp)
        rom = work / ("game" + args.rom.suffix.lower())
        shutil.copyfile(args.rom, rom)
        if digest(rom) != info["sha256"]:
            raise ValueError("Cartridge changed during benchmark")
        cmd, files = (standalone(args, work, rom) if is_m64 else
                      retroarch(args, work, rom, mode))
        cmd = list(map(str, cmd))
        env = os.environ.copy()
        env.update(HOME=tmp, XDG_CONFIG_HOME=tmp, XDG_DATA_HOME=tmp, XDG_CACHE_HOME=tmp,
                   XDG_STATE_HOME=tmp, TMPDIR=tmp, LD_PRELOAD=str(probe),
                   SDL_AUDIODRIVER="dummy" if args.host else "alsa",
                   AUDIODEV="hw:0,0", GB_END_VI=str(args.start + args.count))
        env.pop("GAMEBIRD_N64_SHADER_KEYS", None)
        env.pop("GB_VERIFY_CLIPS", None)
        keys = None
        if (mode == "fast" and not args.spi) or (args.prewarm and not is_m64):
            keys = args.out / (info["sha256"] + ".keys")
            env["GAMEBIRD_N64_SHADER_KEYS"] = str(keys)
        if not args.host:
            env["SDL_VIDEODRIVER"] = "kmsdrm"
        if mode == "glthread":
            env["mesa_glthread"] = "true"
        if args.check_video:
            env["GB_START_VI"] = str(args.start)
        if args.spi and mode == "fast":
            env["LD_PRELOAD"] += ":" + str(args.spi)
            files.append(args.spi)
            if args.check_video:
                env["GB_VERIFY_CLIPS"] = "1"
        meta = dict(mode=mode, profile=args.profile, host_smoke=args.host, arch=platform.machine(), rom=info,
                    mesa_glthread=env.get("mesa_glthread"),
                    start=args.start, count=args.count, command=cmd,
                    hashes={str(f): digest(f) for f in files + [Path(shutil.which(cmd[0])), probe]})
        if keys:
            meta["preload_keys"] = len(keys.read_text().splitlines()) if keys.exists() else 0
            if keys.exists():
                meta["preload_sha256"] = digest(keys)
        if args.extreme_race:
            meta["replay"] = "extreme-g-atomic-novice-v1"
        if mode == "fast" and args.fast_audio_ms is not None:
            meta["fast_audio_ms"] = args.fast_audio_ms
        out.mkdir()
        report = out / "result.json"
        report.write_text(json.dumps(meta, indent=2)+"\n")
        trace = out / "events.txt"
        with trace.open("w") as stream, (out / "emulator.log").open("w") as log:
            fd = stream.fileno()
            env["GB_TRACE_FD"] = str(fd)
            subprocess.run(cmd, cwd=tmp, env=env, pass_fds=(fd,), stdout=log,
                           stderr=subprocess.STDOUT, check=True, timeout=args.timeout)
        metrics = summarize(trace.read_text().splitlines(), args.start, args.count,
                            info["hz"], is_m64, args.host)
        if mode == "fast" and keys and not keys.is_file():
            raise ValueError("Fast core did not record combiner keys")
        if args.spi and mode == "fast":
            verify_spi(metrics, (out / "emulator.log").read_text(errors="replace"))
            meta["spi"] = str(args.spi)
        if args.check_video:
            if args.extreme_race:
                if "GB_RENDER_SEED 64" not in (out / "emulator.log").read_text(errors="replace").splitlines():
                    raise ValueError("No deterministic renderer seed for race image check")
                meta["render_seed"] = 64
            frames = frame_checksums(out / "emulator.log", args.start, args.count)
            if len(frames) != metrics["submitted_frames"]:
                raise ValueError("Expected a checksum for each frame submission")
            meta["video_crc32"] = frames
            meta["presentation"] = {k: metrics[k] for k in
                                    ("flip_requests", "atomic_commits", "drm_events", "drm_errors")}
            if args.spi and mode == "fast":
                window = trace.read_text().splitlines()
                indices = [i for i, line in enumerate(window) if line.startswith("V ")]
                checked = sum(s.startswith("J ") for s in window[indices[args.start-1]:])
                if checked != len(frames) or metrics["atomic_commits"] != checked:
                    raise ValueError("Missing damage checks or KMS submissions")
                meta["reconstructed_frames"] = checked
            report.write_text(json.dumps(meta, indent=2)+"\n")
            print(out, len(frames), "frames checked", flush=True)
            return frames
        meta["metrics"] = metrics
        if args.profile and not is_m64 and meta["metrics"]["display_list_pct"] is None:
            raise ValueError("No display list probes in profiled core")
        report.write_text(json.dumps(meta, indent=2)+"\n")
        print(out, meta["metrics"], flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rom", type=Path)
    parser.add_argument("out", type=Path, help="new directory for results")
    parser.add_argument("--save-check", choices=["baseline", "fast"],
                        help="save and reload SRAM and auto state with one core in scratch storage")
    parser.add_argument("--check-video", action="store_true",
                        help="compare stock and Fast 240x240 pre-swap frames separately from timing")
    parser.add_argument("--extreme-race", action="store_true",
                        help="play the US rev 0 Extreme-G race using fixed controller inputs")
    parser.add_argument("--fast-audio-ms", type=int, choices=range(64, 193), metavar="64..192",
                        help="override RetroArch audio latency only on Extreme-G Fast runs")
    parser.add_argument("--warm-from", type=Path, help="copy this cartridge's shader keys from a prior batch")
    parser.add_argument("--host", action="store_true", help="smoke only, no real audio or panel")
    parser.add_argument("--start", type=int, default=3600, help="first cold-boot VI, one-based")
    parser.add_argument("--count", type=int, default=1800, help="number of VI intervals")
    parser.add_argument("--repeats", type=int, default=3)
    parser.add_argument("--timeout", type=int, default=480)
    parser.add_argument("--modes", nargs="+", choices=["baseline", "fast", "buffer-128", "vsync-off",
                                                      "glthread", "standalone"],
                        default=["baseline", "fast", "standalone"])
    parser.add_argument("--prewarm", action="store_true",
                        help="share only the patched core's combiner keys across repeated runs")
    parser.add_argument("--profile", action="store_true", help="use --lr built with profile-lr.sh")
    parser.add_argument("--ra", default="retroarch")
    parser.add_argument("--m64", default="mupen64plus")
    parser.add_argument("--lr", type=Path, default=RA / "cores/mupen64plus_libretro.so")
    variant = parser.add_mutually_exclusive_group()
    variant.add_argument("--fast-core", type=Path, default=RA / "cores/mupen64plus_gbfast_libretro.so")
    variant.add_argument("--spi", type=Path, help="Fast Smash US rev 0 with the stock core and SPI presenter")
    parser.add_argument("--config", type=Path, default=Path.home() / "gamebird-shell/config")
    parser.add_argument("--input", type=Path, default=Path("/run/gamebird-retroarch-input.cfg"))
    parser.add_argument("--measured", type=Path, default=Path("/tmp/gb64-measured"))
    parser.add_argument("--plugins", type=Path, default=Path("/usr/lib/arm-linux-gnueabihf/mupen64plus"))
    parser.add_argument("--data", type=Path, default=Path("/usr/share/games/mupen64plus"))
    args = parser.parse_args()
    if args.check_video:
        if args.host or args.save_check or args.profile:
            parser.error("--check-video requires separate Pi boots of stock and Fast")
        args.modes = ["baseline", "fast"]
        args.repeats = 1
    for name, value in vars(args).items():
        if isinstance(value, Path):
            setattr(args, name, value.resolve())
    for name in ("ra", "m64"):
        if "/" in vars(args)[name]:
            setattr(args, name, str(Path(vars(args)[name]).resolve()))
    if min(args.start, args.count, args.repeats, args.timeout) < 1:
        parser.error("positive start, count, repeats and timeout required")
    info = identify(args.rom)
    modes = {args.save_check} if args.save_check else set(args.modes)
    if args.extreme_race or args.fast_audio_ms is not None:
        if info["sha256"] != EXTREME or args.save_check or "standalone" in modes or args.host:
            parser.error("Extreme-G options require the tested US image and Pi libretro runs")
    if args.fast_audio_ms is not None and "fast" not in modes:
        parser.error("--fast-audio-ms requires the fast mode")
    if args.warm_from and (args.save_check or args.spi or "fast" not in modes):
        parser.error("--warm-from requires the Fast core")
    if args.spi and (args.host or "fast" not in modes or info["sha256"] != SMASH
                     or not args.spi.is_file() or args.spi.suffix != ".so"
                     or any(c.isspace() or c == ":" for c in str(args.spi))):
        parser.error("--spi requires Fast mode on the Pi with the tested Smash US image and a single .so path")
    if args.spi:
        if digest(args.lr) != PIN:
            parser.error("--spi requires the pinned Game Bird core")
        args.fast_core = args.lr
    if "fast" in modes and not args.fast_core.is_file():
        parser.error("supply --fast-core from the patched Game Bird build")
    if args.profile and (args.save_check or modes & {"fast", "standalone"}):
        parser.error("--profile cannot be combined with --save-check, fast or standalone")
    if args.prewarm and not args.profile:
        parser.error("--prewarm requires --profile (fast mode shares keys automatically)")
    if not args.host and not args.profile and modes - {"standalone", "fast"} and digest(args.lr) != PIN:
        parser.error("VI hook only verified for the pinned Game Bird lr-mupen64plus")
    args.out.mkdir(mode=0o700)
    if args.warm_from:
        name = info["sha256"] + ".keys"
        shutil.copyfile(args.warm_from / name, args.out / name)
    if args.save_check:
        check_saves(args)
        return
    with tempfile.TemporaryDirectory(prefix="gb64-probe-") as tmp:
        probe = Path(tmp) / "probe.so"
        flags = ["-DGB_CHECK_VIDEO", "-lGLESv2", "-lz"] if args.check_video else []
        if args.extreme_race:
            flags.append("-DGB_EXTREME_RACE")
        if args.spi and args.check_video:
            flags.append("-DGB_CHECK_DAMAGE")
        subprocess.run(["cc", "-shared", "-O2", "-fPIC", "-Wall", "-Wextra",
                        HERE / "probe.c", "-ldl", *flags, "-o", probe], check=True)
        for r in range(args.repeats):
            shift = r % len(args.modes)
            for mode in args.modes[shift:] + args.modes[:shift]:
                frames = run(args, mode, info, args.out / f"{r+1}-{mode}", probe)
                if args.check_video:
                    if mode == "baseline":
                        reference = frames
                    elif frames != reference:
                        raise ValueError("Pre-swap frame checksums or VI sequence differ")
                    else:
                        print("All frame checksums and VI indices match")


if __name__ == "__main__":
    main()
