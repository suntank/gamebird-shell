// Benchmark child only. RetroArch looks up libretro entry points with dlsym.
// ALSA may be linked directly (RetroArch) or loaded dynamically (SDL2).
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <stdint.h>
#include <string.h>
#include "trace.h"

typedef void (*video_fn)(const void *, unsigned, unsigned, size_t);
static void (*run_core)(void);
static void (*set_video)(video_fn);
static video_fn video;

#if defined(GB_CHECK_VIDEO) || defined(GB_EXTREME_RACE)
static unsigned vi;
#endif

#ifdef GB_EXTREME_RACE
// Pinned lr-mupen64plus maps libretro B to N64 A. Override only the core's
// input callback, never inject OS events or change the frontend's hotkeys.
typedef int16_t (*state_fn)(unsigned, unsigned, unsigned, unsigned);
static void (*set_input)(state_fn);
static unsigned queries;
static int16_t race_input(unsigned port, unsigned device, unsigned index, unsigned id)
{
    if (port || device != 1 || index) return 0;
    if (id == 0) ++queries;
    // Pulse Start, choose the defaults with A, then hold Z to accelerate.
    if (vi >= 180 && vi <= 840) return id == 3 && vi % 60 < 10;
    if (vi >= 900 && vi < 1680) return id == 0 && vi % 90 < 12;
    return vi < 1990 ? id == 0 : id == 12;
}

static void register_input(state_fn cb)
{
    (void)cb;
    set_input(race_input);
}
#endif

#ifdef GB_CHECK_VIDEO
#include <GLES2/gl2.h>
#include <zlib.h>

// Separate verification boots only. Read back the 240x240 KMS back buffer
// before swap. Synchronous readback perturbs timing, so never score this run.
static void check_video(void)
{
    static unsigned char rgba[240 * 240 * 4];
    if (vi <= strtoul(getenv("GB_START_VI"), NULL, 10)) return;
    glGetError(); // clear a pre-existing error before checking this read
    glReadPixels(0, 0, 240, 240, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    if (glGetError() != GL_NO_ERROR) _exit(86);
    fprintf(stderr, "GB_PIXEL %u %08lx\n", vi, (unsigned long)crc32(0, rgba, sizeof rgba));
}
#endif

static void run(void)
{
#if defined(GB_CHECK_VIDEO) || defined(GB_EXTREME_RACE)
    ++vi;
#endif
    run_core();
#ifdef GB_EXTREME_RACE
    if (vi == 900 && !queries) _exit(91);
#endif
    // Pinned lr-mupen64plus yields from new_vi(), including duplicate VIs.
    gb_event('V');
}

static void refresh(const void *data, unsigned w, unsigned h, size_t pitch)
{
    if (data) gb_event('F');
    video(data, w, h, pitch);
    if (data) gb_event('R');
}

static void register_video(video_fn cb)
{
    video = cb;
    set_video(refresh);
}

static void *lookup(void *handle, const char *name)
{
    // Raspbian 13 and desktop glibc >= 2.34.
    void *(*resolve)(void *, const char *) = dlvsym(RTLD_NEXT, "dlsym", "GLIBC_2.34");
    if (!resolve) _exit(78);
    return resolve(handle, name);
}

#if defined(GB_CHECK_VIDEO) && defined(GB_EXTREME_RACE)
// GLideN64 seeds its noise textures with wall time. Give both image checks
// the same seed without disabling noise or changing any timed/play session.
void srand(unsigned seed)
{
    void (*real_seed)(unsigned) = lookup(RTLD_NEXT, "srand");
    Dl_info caller, core;
    if (run_core && dladdr(__builtin_return_address(0), &caller) &&
        dladdr(run_core, &core) && caller.dli_fbase == core.dli_fbase) {
        seed = 64;
        fprintf(stderr, "GB_RENDER_SEED %u\n", seed);
    }
    real_seed(seed);
}
#endif

static long (*pcm_write)(void *, const void *, unsigned long);
static int (*pcm_wait)(void *, int);

// Measure time spent inside EGL separately from VI and core submissions.
unsigned eglSwapBuffers(void *display, void *surface)
{
    static unsigned (*swap)(void *, void *);
    if (!swap) swap = lookup(RTLD_NEXT, "eglSwapBuffers");
#ifdef GB_CHECK_VIDEO
    check_video();
#endif
    gb_event('B');
    unsigned result = swap(display, surface);
    gb_event('E');
    return result;
}

long snd_pcm_writei(void *pcm, const void *data, unsigned long frames)
{
    if (!pcm_write) pcm_write = lookup(RTLD_NEXT, "snd_pcm_writei");
    long n = pcm_write(pcm, data, frames);
    if (n > 0) gb_event('A');
    if (n == -EPIPE) gb_event('X');
    return n;
}

int snd_pcm_wait(void *pcm, int timeout)
{
    if (!pcm_wait) pcm_wait = lookup(RTLD_NEXT, "snd_pcm_wait");
    int rc = pcm_wait(pcm, timeout);
    if (rc == -EPIPE) gb_event('X');
    return rc;
}

void *dlsym(void *handle, const char *name)
{
    void *symbol = lookup(handle, name);
    if (!symbol) return NULL;
#ifdef GB_EXTREME_RACE
    if (!strcmp(name, "retro_set_input_state")) {
        set_input = symbol;
        return register_input;
    }
#endif
    if (!strcmp(name, "retro_run")) {
        run_core = symbol;
        return run;
    }
    if (!strcmp(name, "retro_set_video_refresh")) {
        set_video = symbol;
        return register_video;
    }
    if (!strcmp(name, "snd_pcm_writei") && symbol != snd_pcm_writei) {
        pcm_write = symbol;
        return snd_pcm_writei;
    }
    if (!strcmp(name, "snd_pcm_wait") && symbol != snd_pcm_wait) {
        pcm_wait = symbol;
        return snd_pcm_wait;
    }
    return symbol;
}

#ifdef GB_CHECK_DAMAGE
#include <gbm.h>
#include <stdatomic.h>
static _Atomic int pending;
static _Thread_local int got_mapping;
static uint32_t mapped[240][240], reconstructed[240][240];

// Independent of the presenter's comparison algorithm. Rebuild the panel
// image using only the bytes in the actual KMS damage rectangles.
void *gbm_bo_map(struct gbm_bo *bo, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                 uint32_t flags, uint32_t *stride, void **handle)
{
    static __typeof__(&gbm_bo_map) map;
    if (!map) map = lookup(RTLD_NEXT, "gbm_bo_map");
    uint8_t *src = map(bo, x, y, w, h, flags, stride, handle);
    if (pending && src && !x && !y && w == 240 && h == 240 && *stride >= sizeof mapped[0]) {
        for (unsigned i = 0; i < h; ++i)
            memcpy(mapped[i], src + i * *stride, sizeof mapped[i]);
        got_mapping = 1;
    }
    return src;
}

int drmModeCreatePropertyBlob(int fd, const void *data, size_t size, uint32_t *id)
{
    static __typeof__(&drmModeCreatePropertyBlob) create;
    if (!create) create = lookup(RTLD_NEXT, "drmModeCreatePropertyBlob");
    if (pending && size == 4 * sizeof(int32_t)) {
        if (!got_mapping) _exit(90);
        got_mapping = 0;
        int32_t clip[4];
        memcpy(clip, data, size);
        if (clip[0] < 0 || clip[1] < 0 || clip[2] > 240 || clip[3] > 240 ||
            clip[0] >= clip[2] || clip[1] >= clip[3]) _exit(87);
        for (int y = clip[1]; y < clip[3]; ++y)
            memcpy(reconstructed[y] + clip[0], mapped[y] + clip[0],
                   (clip[2] - clip[0]) * sizeof(uint32_t));
        if (memcmp(reconstructed, mapped, sizeof mapped)) _exit(88);
        gb_event('J');
    }
    return create(fd, data, size, id);
}
#endif

// Count accepted frontend requests independently of core callbacks.
int drmModePageFlip(int fd, unsigned crtc, unsigned fb, unsigned flags, void *data)
{
    static int (*flip)(int, unsigned, unsigned, unsigned, void *);
    if (!flip) flip = lookup(RTLD_NEXT, "drmModePageFlip");
    gb_event('K');
#ifdef GB_CHECK_DAMAGE
    pending = getenv("GB_VERIFY_CLIPS") != NULL;
#endif
    int result = flip(fd, crtc, fb, flags, data);
    int saved = errno;
#ifdef GB_CHECK_DAMAGE
    // Drain even the final asynchronous submission before the VI probe exits.
    for (int i = 0; pending && i < 2000; ++i) usleep(1000);
    if (pending) _exit(89);
#endif
    gb_event(result == 0 ? 'k' : '!');
    errno = saved;
    return result;
}

// A successful callback above can mean the SPI worker accepted a job.
// Observe actual atomic submissions and DRM events independently.
int drmModeAtomicCommit(int fd, void *req, unsigned flags, void *data)
{
    static int (*commit)(int, void *, unsigned, void *);
    if (!commit) commit = lookup(RTLD_NEXT, "drmModeAtomicCommit");
    int result = commit(fd, req, flags, data);
    int saved = errno;
    gb_event(result == 0 ? 'Q' : '!');
#ifdef GB_CHECK_DAMAGE
    pending = 0;
#endif
    errno = saved;
    return result;
}

int drmHandleEvent(int fd, void *context)
{
    static int (*handle)(int, void *);
    if (!handle) handle = lookup(RTLD_NEXT, "drmHandleEvent");
    int result = handle(fd, context);
    int saved = errno;
    gb_event(result == 0 ? 'H' : '!');
    errno = saved;
    return result;
}
