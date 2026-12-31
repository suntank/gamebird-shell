#!/usr/bin/python3
"""Run a private Browse Games session on a spare RC6. No installation on rootfs."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import sqlite3
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
SHELL = HERE.parents[1]
HOME = SHELL.parent
SYSTEMS = {"A": ("snes", "psx", "n64"), "B": ("snes", "psx", "n64"), "C": ("snes", "psx")}
FRONTEND = Path("/usr/bin/retroarch")
BSNES = Path("/usr/lib/arm-linux-gnueabihf/libretro/bsnes_mercury_performance_libretro.so")
SUPA = "mednafen_supafaust_libretro.so"
FACTORY = "/home/gamebird/gamebird-shell"
INPUT = "/run/gamebird-retroarch-input.cfg"


def sha(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def replace_once(text, old, new):
    if text.count(old) != 1:
        raise ValueError("Unrecognized RC6 configuration")
    return text.replace(old, str(new))


def prepare(mode, run):
    cfg = run / "config"
    data = run / "data"
    systems = cfg / "systems.d"
    user = run / "home"
    ra = user / ".config/retroarch"
    for path in [systems, data, user / ".cache", user / ".local/share",
                 ra / "system", ra / "config", ra / "info", ra / "cores", ra / "saves", ra / "screenshots", ra / "states"]:
        path.mkdir(parents=True)
    # Match the boot service's Linux joystick and TV controller fallback mappings.
    shutil.copytree(HERE / "rc6/retroarch-autoconfig", ra / "autoconfig")
    # Snapshot the controller preferences locally. Never run setup or save them back.
    shutil.copyfile(SHELL / "config/user_settings.json", cfg / "user_settings.json")
    for file in ("defaults.pi.json", "retroarch-tv-input.cfg"):
        shutil.copyfile(HERE / "rc6" / file, cfg / file)
    common = (HERE / "rc6/retroarch-gamebird.cfg").read_text()
    common = replace_once(common, "/tmp/gamebird-battery-overlay.cfg", run / "battery.cfg")
    common = common.replace("~/.config/retroarch/", str(ra) + "/")
    (cfg / "retroarch-gamebird.cfg").write_text(common)
    (ra / "retroarch.cfg").write_text(
        'config_save_on_exit = "false"\nhistory_list_enable = "false"\n'
        'savefiles_in_content_dir = "false"\nsavestates_in_content_dir = "false"\n'
        + "".join(f'{key}_directory = "{ra / folder}"\n' for key, folder in
                  (("savefile", "saves"), ("savestate", "states"),
                   ("screenshot", "screenshots"), ("system", "system"))))
    for system in SYSTEMS[mode]:
        name = f"retroarch-{system}.cfg"
        config = (HERE / "rc6" / name).read_text()
        options = {"psx": "pcsx-rearmed", "snes": "bsnes", "n64": "mupen64plus"}[system]
        filename = f"retroarch-{options}-options.cfg"
        opts = (HERE / "rc6" / filename).read_text()
        if system == "psx" and mode == "C":
            opts = replace_once(opts, 'pcsx_rearmed_frameskip_type = "auto"',
                                'pcsx_rearmed_frameskip_type = "disabled"')
        if system == "snes" and mode == "B":
            opts = (HERE / "supafaust.cfg").read_text()
            filename = "retroarch-supafaust-options.cfg"
        config = replace_once(config, f"{FACTORY}/config/retroarch-{options}-options.cfg",
                              cfg / filename)
        (cfg / filename).write_text(opts)
        (cfg / name).write_text(config.replace(FACTORY + "/", str(SHELL) + "/"))
        definition = json.loads((HERE / "rc6/systems.d" / (system + ".json")).read_text())
        command = replace_once(definition["launch_template"], "retroarch ", str(HERE / "run-core") + " ")
        command = command.replace(FACTORY + "/config/", str(cfg) + "/")
        command = replace_once(command, INPUT, run / "input.cfg")
        if system == "snes":
            core = {"A": BSNES, "B": HERE / SUPA, "C": HERE / BSNES.name}[mode]
            command = replace_once(command, str(BSNES), core)
        else:
            command = replace_once(command, "/home/gamebird/.config/", str(HOME / ".config") + "/")
        definition["launch_template"] = command
        (systems / (system + ".json")).write_text(json.dumps(definition))
    env = dict(os.environ, HOME=str(user), XDG_CONFIG_HOME=str(user / ".config"),
               XDG_DATA_HOME=str(user / ".local/share"), XDG_CACHE_HOME=str(user / ".cache"),
               GB_TRIAL_MODE=mode, GB_TRIAL_RUN=str(run), GB_TRIAL_INPUT=str(run / "input.cfg"),
               GB_TRIAL_OVERLAY=str(run / "battery.cfg"), PYTHONDONTWRITEBYTECODE="1")
    env.pop("GAMEBIRD_PSX_DIGITAL", None)
    env.pop("LD_PRELOAD", None)
    # Normal single-pass gblibd scan with only the test systems as roots.
    args = ["--db", data / "catalog.db", "--defaults", cfg / "defaults.pi.json",
            "--systems-dir", systems]
    roots = [item for key in SYSTEMS[mode] for item in ("--root", SHELL / "roms" / key)]
    subprocess.run([SHELL / "build/gblibd", "--scan-once", *args, *roots],
                   cwd=SHELL, env=env, check=True, stdout=subprocess.DEVNULL,
                   stderr=subprocess.DEVNULL)
    if mode == "B" and "n64" in SYSTEMS[mode]:
        # Only this throwaway catalog requests Fast Mode for unlisted games.
        core = HOME / ".config/retroarch/cores/mupen64plus_gbfast_libretro.so"
        with sqlite3.connect((data / "catalog.db").as_uri() + "?mode=rw", uri=True) as db:
            db.execute("INSERT INTO launch_overrides(scope_type,scope_id,core_path) "
                       "VALUES ('system','n64',?)", (str(core),))
        db.close()
    executable = HERE / ("baseline" if mode == "A" else "candidate")
    helper = SHELL / "build/gblaunch" if mode == "A" else HERE / "gblaunch"
    return [HERE / "display", executable, *args, "--settings", cfg / "user_settings.json",
            "--gblaunch", helper], env


def main(mode):
    os.umask(0o077)
    if mode not in SYSTEMS or os.getuid() == 0 or SHELL != Path(FACTORY):
        raise SystemExit("Spare RC6 only")
    results = HERE / "results"
    results.mkdir(exist_ok=True)
    run = Path(tempfile.mkdtemp(prefix=mode + "-", dir=results))
    stage = "identity"
    try:
        for filename, expected in json.loads((HERE / "requires.json").read_text()).items():
            if sha(Path(filename)) != expected:
                raise ValueError("Unexpected RC6 binary")
        stage = "scan"
        args, env = prepare(mode, run)
        stage = "display"
        os.chdir(SHELL)
        os.execve(args[0], args, env)
    except Exception as error:
        (run / "error.txt").write_text(f"{stage} {type(error).__name__}\n")
        return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
