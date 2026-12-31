"""N64 launch and timing regressions using a scratch catalog and synthetic traces."""
from contextlib import redirect_stdout
import io
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/n64"))
import bench
import compare
import draw_profile

helper = Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory(prefix="n64-") as temp:
    cores = Path(temp)
    root = cores / "N64 test"
    root.mkdir()
    db = root / "catalog.db"
    subprocess.run([helper, "--db", db, "--validate-all"], check=True)
    rom = root / "Mock Game.z64"
    header = bytearray(4096)
    header[:4] = bytes.fromhex("80371240")
    header[62:64] = b"P\x01"
    for swap in (0, 1, 3):
        rom.write_bytes(bytes(header[i ^ swap] for i in range(len(header))))
        info = bench.identify(rom)
        assert info["hz"] == 50 and info["revision"] == 1
    core = cores / "mupen64plus_libretro.so"
    other = cores / "mupen64plus_next_libretro.so"
    fast = cores / "mupen64plus_gbfast_libretro.so"
    presenter = cores / "gamebird_n64_spi.so"
    base = root / "retroarch-n64.cfg"
    pad = root / "retroarch-input.cfg"
    for path in (core, other, base, pad):
        path.write_text(path.name)
    emulator = root / "retroarch"
    emulator.write_text('''#!/usr/bin/env python3
import os, sys, re
from pathlib import Path
assert os.environ.get("LD_PRELOAD", "") == os.environ["EXPECT_SPI"]
assert sys.argv[sys.argv.index("-L")+1] == os.environ["EXPECTED_CORE"]
cfg = sys.argv[sys.argv.index("--appendconfig")+1].split("|")
assert sys.argv.count("--appendconfig") == 1
expected = ["retroarch-n64.cfg", "retroarch-input.cfg"]
if os.environ["FAST"] == "1":
    if os.environ["EXPECT_SPI"]:
        assert "GAMEBIRD_N64_SHADER_KEYS" not in os.environ
    else:
        keys = Path(os.environ["GAMEBIRD_N64_SHADER_KEYS"])
        assert keys.parent.is_dir() and keys.name == "combiner.keys"
        keys.write_text("scratch")
assert [Path(x).name for x in cfg[:-1]] == expected, cfg
session = Path(cfg[-1]).read_text()
latency = [line for line in session.splitlines() if line.startswith("audio_latency")]
assert latency == (['audio_latency = "144"'] if os.environ["EXPECT_BUFFER"] else [])
if os.environ["FAST"] == "1":
    sram = Path(re.search('savefile_directory = "(.*)"', session)[1])
    assert sram.name == "sram" and sram.is_dir()
    if not os.environ["EXPECT_SPI"]: assert sram.parent == keys.parent
    if os.environ["RESUME"] == "1": assert (sram / "mock.srm").read_text() == "test"
    (sram / "mock.srm").write_text("test")
else:
    assert "savefile_directory" not in session
    assert "GAMEBIRD_N64_SHADER_KEYS" not in os.environ
state = Path(re.search('savestate_directory = "(.*)"', session)[1]) / "Mock Game.state.auto"
if os.environ["RESUME"] == "1": assert state.read_text() == "scratch"
state.write_text("scratch")
''')
    emulator.chmod(0o700)
    template = f'"{emulator}" --appendconfig "{base}|{pad}" -L "{core}" "{{rom_path}}"'
    con = sqlite3.connect(db)
    con.execute("INSERT INTO systems VALUES (?,?,?,?,?)", ("n64", "N64", ".z64", "retroarch", template))
    con.execute("INSERT INTO games (system_id,path,filename,title,sort_title,size_bytes,mtime) "
                "VALUES (?,?,?,?,?,?,?)", ("n64", str(rom), rom.name, "Mock", "Mock", 4096, 0))
    con.commit()

    sibling = fast
    def check(*flags, fast=False, selected="", patched="", spi="", use_spi=False,
              audio="", expect_buffer=False, stock=core):
        env = dict(os.environ, EXPECT_SPI=str(spi or presenter) if use_spi else "",
                   EXPECTED_CORE=str(stock if use_spi or not fast else patched or sibling),
                   EXPECT_BUFFER="1" if expect_buffer else "",
                   FAST=str(int(fast)), RESUME=str(int("--resume" in flags)))
        env.pop("LD_PRELOAD", None)
        for key, value in (("FAST_ROM", selected), ("FAST_CORE", patched), ("SPI", spi),
                           ("FAST_AUDIO_MS", audio)):
            name = "GAMEBIRD_N64_" + key
            env.pop(name, None)
            if value:
                env[name] = str(value)
        subprocess.run([helper, "--db", db, "--game-id", "1", *flags], env=env, check=True)

    check("--n64-fast")  # missing profile
    fast.write_text("mock fast core")
    check()
    check(selected="a different ROM")
    check("--n64-fast", fast=True)
    check("--n64-fast", "--resume", fast=True)
    def override(scope, path):
        con.execute("INSERT OR REPLACE INTO launch_overrides VALUES (?,?,?,?,?,?)",
                    (scope, str(rom) if scope == "game" else "n64", str(path), 0, 0, 0))
        con.commit()

    def clear_overrides():
        con.execute("DELETE FROM launch_overrides")
        con.commit()

    override("system", fast)
    check("--resume", fast=True)
    override("game", core)
    check("--n64-fast")
    override("game", other)
    count = len(list((root / "continue").glob("*/current.auto")))
    check(stock=other)
    assert len(list((root / "continue").glob("*/current.auto"))) == count + 1
    override("system", other)
    override("game", fast)
    check("--resume", fast=True)
    fast.rename(cores / "offline.so")
    check()
    (cores / "offline.so").rename(fast)
    clear_overrides()

    check("--resume")  # stock Continue still works
    check(fast=True, selected=str(rom))
    check("--n64-fast", patched=root / "missing.so")
    alias = root / "alias.so"
    alias.symlink_to(core)
    check("--n64-fast", patched=alias)
    patched = root / "custom.so"
    patched.write_text("mock")
    check("--n64-fast", fast=True, patched=patched)
    check("--resume", selected=str(rom), fast=True, patched=patched)
    # Stock, sibling Fast, alternate core and custom test core each have a slot.
    assert len(list((root / "continue").glob("*/current.auto"))) == 4
    with tempfile.TemporaryDirectory() as tmp:
        library = Path(tmp) / "test.so"
        subprocess.run(["cc", "-shared", "-fPIC", "-x", "c", "-", "-o", library],
                       input=b"int test_library;\n", check=True)
        check("--n64-fast", spi=library)  # different cartridge
        header[16:24] = bytes.fromhex("916b8b5b780b85a4")
        header[62:64] = b"E\0"
        rom.write_bytes(header)
        check()  # No presenter installed. Never use the Extreme-G core here.
        count = len(list((root / "continue").glob("*/current.auto")))
        check(fast=True, spi=library, use_spi=True)
        check("--n64-fast")  # never fall through to the mismatched Extreme-G core
        check("--n64-fast", fast=True, spi=library, use_spi=True)
        assert len(list((root / "continue").glob("*/current.auto"))) == count + 1
        check("--resume", selected=str(rom), fast=True, spi=library, use_spi=True)
        check("--resume")  # stock Continue remains independent
        presenter.write_bytes(library.read_bytes())
        override("system", fast)
        check("--resume", fast=True, use_spi=True)  # retain the compatible Smash profile
        clear_overrides()
        check("--resume", fast=True, use_spi=True)  # automatic SPI profile
        check(selected="a different ROM")
        check("--n64-fast", spi=root / "missing.so")
        header[16:24] = bytes.fromhex("862c06578dfd896d")
        rom.write_bytes(header)
        check(fast=True, use_spi=True)
        check("--resume", fast=True, use_spi=True)
        check(spi=root / "missing.so")
        override("game", core)
        check()  # Standard remains available after the automatic display fix.
        clear_overrides()
        header[16:24] = bytes(8)
        rom.write_bytes(header)
        check()
        override("system", fast)
        check(fast=True, use_spi=True)
        override("game", core)
        check()
        clear_overrides()
        header[16:24] = bytes.fromhex("916b8b5b780b85a4")
        header[63] = 1
        rom.write_bytes(header)
        check()  # untested revision
        check("--n64-fast", spi=library)
    header[16:24] = bytes.fromhex("fda245d2a74a3d47")
    rom.write_bytes(header)
    check()  # untested revision
    check("--n64-fast", fast=True)  # wrong revision
    header[63] = 0
    rom.write_bytes(header)
    check(fast=True)  # automatic GLES2 profile, default audio
    check("--resume", fast=True)
    check(selected="a different ROM")
    check(patched=root / "missing.so")
    check(patched=alias)
    result = subprocess.run([helper, "--db", db, "--validate-all"], check=True,
                            capture_output=True, text=True)
    assert fast.name in result.stdout + result.stderr
    assert "errors=0 warnings=0" in result.stdout + result.stderr
    check("--n64-fast", patched=root / "missing.so")
    check("--n64-fast", fast=True, audio="")
    check("--n64-fast", fast=True, audio="1440")
    check("--n64-fast", fast=True, audio="144", expect_buffer=True)
    check("--resume", selected=str(rom), fast=True, audio="144", expect_buffer=True)
    con.execute("INSERT INTO launch_overrides VALUES (?,?,?,?,?,?)",
                ("game", str(rom), str(core), 0, 0, 0))
    con.commit()
    check()  # an explicit stock core pins normal play even when Fast Mode is installed
    con.execute("DELETE FROM launch_overrides")
    con.execute("INSERT INTO launch_overrides VALUES (?,?,?,?,?,?)",
                ("game", str(rom), str(other), 0, 0, 0))
    con.commit()
    check(stock=other)
    check("--n64-fast", stock=other)
    con.close()

    # Check the isolation config comes last even with a performance override.
    bench.RA = root
    (root / "retroarch.cfg").write_text('video_vsync = "true"\nsavefile_directory = "/personal"\n')
    (root / "retroarch-gamebird.cfg").touch()
    options = root / "retroarch-mupen64plus-options.cfg"
    options.write_text('mupen64plus-aspect = "4:3"\n')
    args = SimpleNamespace(host=False, config=root, input=pad, lr=core, fast_core=fast, ra="retroarch",
                           fast_audio_ms=None)
    work = root / "scratch"
    work.mkdir()
    cmd, _ = bench.retroarch(args, work, rom, "vsync-off")
    assert cmd[-2] == core and "/personal" not in (work / "base.cfg").read_text()
    chain = cmd[cmd.index("--appendconfig")+1].split("|")
    assert [Path(x).name for x in chain[-3:]] == [pad.name, "vsync-off.cfg", "scratch.cfg"]
    guard = Path(chain[-1]).read_text()
    for key in ("savefile_directory", "savestate_directory", "system_directory"):
        assert f'{key} = "{work}"' in guard
    assert (work / "core-options.cfg").read_text() == options.read_text()
    assert str(options) not in guard
    cmd, _ = bench.retroarch(args, work, rom, "fast")
    assert cmd[-2] == fast and "vsync-off.cfg" not in cmd[cmd.index("--appendconfig")+1]
    assert "audio_latency" not in (work / "scratch.cfg").read_text()
    args.fast_audio_ms = 128
    bench.retroarch(args, work, rom, "fast")
    assert 'audio_latency = "128"' in (work / "scratch.cfg").read_text()
    bench.retroarch(args, work, rom, "baseline")
    assert "audio_latency" not in (work / "scratch.cfg").read_text()
    for opt in (["--extreme-race"], ["--fast-audio-ms", "144"]):
        dest = work / "wrong-cartridge"
        result = subprocess.run([sys.executable, bench.__file__, rom, dest,
                                 "--modes", "fast", "--fast-core", fast, *opt],
                                capture_output=True, text=True)
        assert result.returncode == 2 and "tested US image" in result.stderr and not dest.exists()

    log = root / "video.log"
    log.write_text("startup\nGB_PIXEL 11 12345678\nGB_PIXEL 13 9abcdef0\n")
    assert bench.frame_checksums(log, 10, 3) == [(11, "12345678"), (13, "9abcdef0")]
    for content in ("", "GB_PIXEL 11 12345678\nGB_PIXEL 13 12345678\n",
                    "GB_PIXEL 11 12345678\nGB_PIXEL 13 corrupt\n",
                    "GB_PIXEL 13 12345678\nGB_PIXEL 11 9abcdef0\n",
                    "GB_PIXEL 10 12345678\nGB_PIXEL 12 9abcdef0\n"):
        log.write_text(content)
        try:
            bench.frame_checksums(log, 10, 3)
            raise AssertionError("accepted missing, static or misaligned frame data")
        except ValueError:
            pass

    # Count complete display lists only. A missing detail row must fail the run.
    (root / "result.json").write_text(json.dumps(dict(start=1, count=1)))
    (root / "events.txt").write_text("D 1\nd 2\nV 5\nD 7\nd 12\nV 15\n")
    log = root / "emulator.log"
    detail = "GB_DETAIL 4" + " 3 2" * len(draw_profile.NAMES) + "\n"
    log.write_text(detail * 2)
    output = io.StringIO()
    with redirect_stdout(output):
        draw_profile.report(root, None, None)
    assert "1 lists, 50.00% wall, 40.00% thread CPU" in output.getvalue()
    assert "3.0 calls/list  20.00% wall" in output.getvalue()
    log.write_text(detail)
    try:
        draw_profile.report(root, None, None)
        raise AssertionError("accepted incomplete draw profile")
    except ValueError:
        pass

# 50 emulated VIs/s, 25 submitted frames/s, one audio underrun.
events = []
for i in range(51):
    t = i * 20_000_000
    if i % 2 == 0:
        events.extend([f"F {t-1000}", f"R {t-500}"])
    if i == 5:
        events.extend([f"A {t}", f"X {t}", f"M {t}", f"U {t}"])
    events.append(f"V {t}")
m = bench.summarize(events, 1, 50, 50, True, False)
assert m["speed_pct"] == m["slowest_second_pct"] == 100
assert m["vi_ms"]["p95"] == 20 and m["submission_ms"]["p95"] == 40
assert m["alsa_epipe"] == m["sdl_starved_callbacks"] == 1
assert m["flip_requests"] is None and m["drm_events"] is None
flips = events[:-1] + ["K 999999991", "k 999999992", "Q 999999993", "H 999999994",
                       "K 999999995", "! 999999996", events[-1]]
display = bench.summarize(flips, 1, 50, 50, False, False)
assert display["submitted_frames"] == 25
assert display["flip_requests"] == display["atomic_commits"] == display["drm_events"] == 1
assert display["drm_errors"] == 1
enabled = "Game Bird SPI damage enabled"
complete = dict(display, flip_requests=25, atomic_commits=25, drm_events=24, drm_errors=0)
bench.verify_spi(complete, enabled)
for fields in [dict(flip_requests=10), dict(atomic_commits=None), dict(drm_events=2), dict(drm_errors=1)]:
    try:
        bench.verify_spi(dict(complete, **fields), enabled)
        raise AssertionError("accepted incomplete KMS presentation")
    except ValueError:
        pass
assert bench.summarize(events, 6, 45, 50, False, False)["alsa_epipe"] is None
static = [line for line in events if line.startswith("V ")]
assert bench.summarize(static, 1, 50, 50, False, False, allow_static=True)["submission_ms"] is None
try:
    bench.summarize(static, 1, 50, 50, False, False)
    raise AssertionError("accepted a full run without frame submissions")
except ValueError:
    pass
try:
    bench.summarize(events[:-1], 1, 50, 50, False, False)
    raise AssertionError("accepted a short run")
except ValueError:
    pass

# Split on a shared VI, including an audio error exactly at the boundary once.
with tempfile.TemporaryDirectory() as temp:
    batch = Path(temp)
    trace = events[:-1] + ["A 1000000000", "X 1000000000", events[-1]]
    for i in range(1, 51):
        t = 1_000_000_000 + i * 25_000_000
        trace.extend([f"F {t-1}", f"A {t}", f"V {t}"])
    meta = dict(rom=dict(title="Test", sha256="a", hz=50), start=1, count=100,
                mode="baseline", host_smoke=False, metrics=bench.summarize(trace, 1, 100, 50, False, False))
    first = batch / "1-baseline"
    first.mkdir()
    (first / "events.txt").write_text("\n".join(trace))
    (first / "result.json").write_text(json.dumps(meta))
    blocks = list(compare.rows(batch, 1))
    assert [r["speed_pct"] for r in blocks] == [100, 80]
    assert [r["alsa_epipe"] for r in blocks] == [2, 0]
    assert sum(r["submissions"] for r in blocks) == meta["metrics"]["submitted_frames"]
    second = batch / "1-fast"
    second.mkdir()
    (second / "result.json").write_text(json.dumps(dict(meta, replay="extreme-g-atomic-novice-v1")))
    try:
        list(compare.rows(batch))
        raise AssertionError("accepted a race paired with a demo")
    except ValueError as exc:
        assert "mismatch" in str(exc)
    meta["rom"]["sha256"] = "b"
    (second / "result.json").write_text(json.dumps(meta))
    try:
        list(compare.rows(batch))
        raise AssertionError("accepted a different cartridge")
    except ValueError as exc:
        assert "mismatch" in str(exc)
