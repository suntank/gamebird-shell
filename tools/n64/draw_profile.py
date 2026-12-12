"""Measure nested GLideN64 costs per display list on the pinned GLES2 core."""
import argparse
import json
from pathlib import Path
import re

SRC = Path("GLideN64/src")
HOOKS = {
    SRC / "OpenGL.cpp": ["OGLRender::_updateStates", "OGLRender::_updateTextures",
                         "OGLRender::drawTriangles", "OGLRender::drawTexturedRect"],
    SRC / "Textures.cpp": ["TextureCache::update", "TextureCache::_load", "TextureCache::activateTexture"],
    Path("custom/glsm/glsm.cpp"): ["rglDrawArrays", "rglDrawElements", "rglTexImage2D", "rglUseProgram"],
    SRC / "gSP.cpp": ["gSPVertex"],
}
NAMES = [name for group in HOOKS.values() for name in group]

# Aggregate inside a display list to avoid writing thousands of entries per frame.
TIMER = """
#include <time.h>
struct Meter { unsigned calls, ns; };
extern Meter meters[12];
static inline unsigned stamp(int clk = CLOCK_MONOTONIC) {
    timespec ts;
    clock_gettime(clk, &ts);
    return unsigned(ts.tv_sec) * 1000000000u + ts.tv_nsec;
}
struct Scope {
    Meter& m;
    unsigned start;
    explicit Scope(int i) : m(meters[i]), start(stamp()) {}
    ~Scope() { m.ns += stamp() - start; m.calls++; }
};
"""

WRAPPER = r"""
    memset(meters, 0, sizeof(meters));
    unsigned cpu = stamp(CLOCK_THREAD_CPUTIME_ID);
    api().ProcessDList();
    cpu = stamp(CLOCK_THREAD_CPUTIME_ID) - cpu;
    char line[768];
    int sz = snprintf(line, sizeof(line), "GB_DETAIL %u", cpu);
    for (auto m : meters)
        sz += snprintf(line+sz, sizeof(line)-sz, " %u %u", m.calls, m.ns);
    line[sz++] = '\n';
    if (write(2, line, sz) != sz) _exit(74);
"""


def instrument():
    # Called inside the builder's fresh source directory, after adding D/d markers.
    api = SRC / "CommonPluginAPI.cpp"
    code = api.read_text()
    if code.count("gb_event('D'); api().ProcessDList();") != 1 or len(NAMES) != 12:
        raise ValueError("Expected a fresh Game Bird profile build")
    include = '#include "../../gb_timer.h"\n'
    for path, group in HOOKS.items():
        text = path.read_text()
        for name in group:
            pattern = r"void " + re.escape(name) + r"\([^)]*\)[^{;]*\{"
            text, hits = re.subn(pattern, lambda m: m[0] + f" Scope scope({NAMES.index(name)});", text)
            if hits != 1:
                raise ValueError(f"Missing or ambiguous probe location for {name}")
        path.write_text(include + text)
    Path("gb_timer.h").write_text(TIMER)
    api.write_text(include + "#include <cstring>\nMeter meters[12];\n" +
                   code.replace("api().ProcessDList();", WRAPPER))


def report(run, start, count):
    meta = json.loads((run / "result.json").read_text())
    events = [(k, int(t)) for k, t in (line.split() for line in (run / "events.txt").read_text().splitlines())]
    vis = [t for k, t in events if k == "V"]
    start = meta["start"] if start is None else start
    count = meta["count"] if count is None else count
    if not (0 < start < start + count <= len(vis)):
        raise ValueError("VI window outside trace")
    lo, hi = vis[start - 1], vis[start + count - 1]
    begins = [t for k, t in events if k == "D"]
    ends = [t for k, t in events if k == "d"]
    log = (run / "emulator.log").read_text(errors="replace")
    details = [list(map(int, line.split())) for line in re.findall(r"GB_DETAIL ([0-9 ]+)\n", log)]
    if len(begins) != len(ends) or len(ends) != len(details) or any(len(d) != 25 for d in details):
        raise ValueError("Incomplete draw profile")
    rows = [(b-a, d) for a, b, d in zip(begins, ends, details) if lo < a <= b <= hi]
    if not rows:
        raise ValueError("No complete display lists")
    wall = 100 / (hi - lo)
    print(f"{len(rows)} lists, {sum(t for t, _ in rows)*wall:.2f}% wall, "
          f"{sum(d[0] for _, d in rows)*wall:.2f}% thread CPU")
    for i, name in enumerate(NAMES):
        calls = sum(d[2*i+1] for _, d in rows)
        ns = sum(d[2*i+2] for _, d in rows)
        print(f"{name:30} {calls/len(rows):7.1f} calls/list {ns*wall:6.2f}% wall")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run", type=Path, nargs="?")
    parser.add_argument("--start", type=int)
    parser.add_argument("--count", type=int)
    parser.add_argument("--instrument", action="store_true", help=argparse.SUPPRESS)
    args = parser.parse_args()
    if args.instrument:
        instrument()
    elif args.run:
        report(args.run, args.start, args.count)
    else:
        parser.error("specify one run directory containing result.json and events.txt")
