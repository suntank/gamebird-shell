"""Build menu-test in a trial CMake directory (Makefiles generator)."""
from pathlib import Path
import shlex
import subprocess
import sys

build = Path(sys.argv[1]).resolve()
source = Path(sys.argv[2]).resolve()
d = build / "CMakeFiles/gbshell.dir"
cmd = shlex.split((d / "link.txt").read_text())
flags = []
for line in (d / "flags.make").read_text().splitlines():
    if line.startswith(("CXX_DEFINES =", "CXX_INCLUDES =", "CXX_FLAGS =")):
        flags.extend(shlex.split(line.split(" = ", 1)[1]))
if "enum class PsxPad" not in (source / "src/main.cpp").read_text():
    flags.append("-DRC6_BASELINE")
subprocess.run([cmd[0], *flags, "-O0", "-w", "-c", Path(__file__).with_name("menu-test.cpp").resolve(),
                "-o", "menu-test.o"], cwd=build, check=True)
cmd[cmd.index("CMakeFiles/gbshell.dir/src/main.cpp.o")] = "menu-test.o"
cmd[cmd.index("gbshell")] = "menu-test"
subprocess.run(cmd, check=True, cwd=build)
