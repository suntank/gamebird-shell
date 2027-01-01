// PCSX-ReARMed on the built-in Game Bird display, one core per process.
// RetroArch 1.20 resolves libretro setters dynamically on the armhf kit.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stddef.h>
#include <string.h>

typedef void (*video_cb)(const void *, unsigned, unsigned, size_t);
static void (*set_video)(video_cb);
static video_cb present;
static unsigned repeats;

static void refresh(const void *data, unsigned width, unsigned height, size_t pitch)
{
    // A queued repeat can occupy the threaded presenter's only pending slot
    // when the next picture arrives. Still allow redraws during long pauses.
    if (!data && ++repeats < 12) return;
    repeats = 0;
    present(data, width, height, pitch);
}

static void register_video(video_cb cb)
{
    present = cb;
    repeats = 0;
    set_video(cb ? refresh : NULL);
}

void *dlsym(void *handle, const char *name)
{
    void *(*resolve)(void *, const char *) = dlvsym(RTLD_NEXT, "dlsym", "GLIBC_2.34");
    void *symbol = resolve ? resolve(handle, name) : NULL;
    if (symbol && !strcmp(name, "retro_set_video_refresh")) {
        set_video = symbol;
        return register_video;
    }
    return symbol;
}
