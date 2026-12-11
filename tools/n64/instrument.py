"""Build measuring copies of standalone Mupen64Plus and Audio-SDL, never install."""
import argparse
from pathlib import Path
import shutil
import subprocess


def inject(source, needle, event):
    text = source.read_text()
    if text.count(needle) != 1:
        raise ValueError(f"Unsupported source layout in {source}: {needle}")
    shutil.copyfile(Path(__file__).with_name("trace.h"), source.parent / "gb_trace.h")
    source.write_text('#include "gb_trace.h"\n' +
                      text.replace(needle, f"gb_event('{event}');\n    " + needle))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("core", type=Path)
    parser.add_argument("audio_sdl", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--gles", action="store_true", help="Pi GLES2/NEON build")
    args = parser.parse_args()
    dest = args.output.resolve()
    dest.mkdir(mode=0o700)
    core, audio = dest / "core", dest / "audio"
    for src, target in [(args.core, core), (args.audio_sdl, audio)]:
        shutil.copytree(src, target, ignore=shutil.ignore_patterns(".git", "_obj", "*.o", "*.so*"))
    inject(core / "src/device/rcp/vi/vi_controller.c", "new_vi();", "V")
    inject(core / "src/api/vidext.c", "SDL_GL_SwapBuffers();", "F")
    # f82b37bf omits the osal_file_open prototype. GCC 14 rejects it on ARM.
    arm = core / "src/device/r4300/new_dynarec/arm/arm_cpu_features.c"
    arm.write_text(arm.read_text().replace('#include "arm_cpu_features.h"',
                                          '#include "arm_cpu_features.h"\n#include "osal/files.h"'))
    backend = audio / "src/sdl_backend.c"
    inject(backend, "++sdl_backend->underrun_count;", "U")
    inject(backend, "consumed = ResampleAndMix", "M")
    inject(backend, "SDL_PauseAudio(1); }", "P")
    flags = ["USE_GLES=1", "NEON=1"] if args.gles else []
    subprocess.run(["make", "all", "-j2", "OSD=0", "OPTFLAGS=-O3", *flags],
                   cwd=core / "projects/unix", check=True)
    subprocess.run(["make", "all", "-j2", "NO_OSS=1", f"APIDIR={core}/src/api"],
                   cwd=audio / "projects/unix", check=True)
    shutil.copyfile(core / "projects/unix/libmupen64plus.so.2.0.0", dest / "core.so")
    shutil.copyfile(audio / "projects/unix/mupen64plus-audio-sdl.so", dest / "audio.so")


if __name__ == "__main__":
    main()
