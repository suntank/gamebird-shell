// Benchmark child only. RetroArch looks up libretro entry points with dlsym.
// ALSA may be linked directly (RetroArch) or loaded dynamically (SDL2).
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <string.h>
#include "trace.h"

typedef void (*video_fn)(const void *, unsigned, unsigned, size_t);
static void (*run_core)(void);
static void (*set_video)(video_fn);
static video_fn video;

#ifdef GB_CHECK_VIDEO
#include <GLES2/gl2.h>
#include <zlib.h>
static unsigned vi;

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
#ifdef GB_CHECK_VIDEO
    ++vi;
#endif
    run_core();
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
