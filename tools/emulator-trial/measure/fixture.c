// Original synthetic libretro core and a frontend with controlled ALSA and KMS results.
// Build twice, linking the fake drivers directly and looking up core entrypoints dynamically.
#define _GNU_SOURCE
#include <assert.h>
#include <dlfcn.h>
#include <errno.h>
#include <libretro.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

struct mode {
    uint32_t clock;
    uint16_t w, start, end, total, skew, h, vs, ve, vt, scan;
    uint32_t hz;
};

#ifdef FIXTURE_DSO
static retro_environment_t env;
static retro_video_refresh_t refresh;
static retro_audio_sample_batch_t batch;
static retro_audio_sample_t sample;
static unsigned tick;
static bool motion;

void test_motion(void) { motion = true; }

void retro_set_environment(retro_environment_t f) { env = f; }
void retro_set_video_refresh(retro_video_refresh_t f) { refresh = f; }
void retro_set_audio_sample_batch(retro_audio_sample_batch_t f) { batch = f; }
void retro_set_audio_sample(retro_audio_sample_t f) { sample = f; }
void retro_unload_game(void) { assert(tick); }
void retro_get_system_av_info(struct retro_system_av_info *info)
{ info->timing.fps = 60; info->timing.sample_rate = 32000; }
static void status(bool active, unsigned occupancy, bool low)
{ assert(active && occupancy == 25 && (low == (tick == 3))); }

void retro_run(void)
{
    if (++tick == 1) {
        struct retro_audio_buffer_status_callback cb = {status};
        unsigned latency = 128;
        assert(env(RETRO_ENVIRONMENT_SET_AUDIO_BUFFER_STATUS_CALLBACK, &cb));
        assert(env(RETRO_ENVIRONMENT_SET_MINIMUM_AUDIO_LATENCY, &latency));
    }
    if (tick == 61) {
        struct retro_system_av_info av = {.timing = {50, 44100}};
        assert(env(RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO, &av));
    }
    int16_t pcm[16] = {0};
    bool fresh = motion ? ((tick <= 120 && tick % 2) || tick == 144) : tick % 4 != 0;
    refresh(fresh ? pcm : NULL, 256, 224, 512);
    assert(batch(pcm, 8) == 7);
    sample(1, 2);
}

unsigned eglSwapInterval(void *d, int i) { return i == 1; }
unsigned eglSwapBuffers(void *d, void *s) { return s != NULL; }
int drmModeSetCrtc(int fd, unsigned crtc, unsigned fb, unsigned x, unsigned y,
                  unsigned *connectors, int count, const struct mode *m) { return 0; }
int drmModePageFlip(int fd, unsigned c, unsigned fb, unsigned flags, void *data)
{ errno = EBUSY; return fb == 8 ? -1 : 0; }
int drmHandleEvent(int fd, void *ctx) { return fd == 4 ? -1 : 0; }
int snd_pcm_hw_params_get_buffer_size(const void *p, unsigned long *n) { *n = 4096; return 0; }
int snd_pcm_hw_params_set_rate_near(void *pcm, void *p, unsigned *n, int *dir) { *n = 48000; return 0; }
long snd_pcm_writei(void *pcm, const void *p, unsigned long n) { return pcm ? (long)n : -EPIPE; }
int snd_pcm_wait(void *pcm, int timeout) { return pcm ? 1 : -EPIPE; }
long snd_pcm_avail(void *pcm) { return pcm ? 1024 : -EPIPE; }
int snd_pcm_recover(void *pcm, int err, int silent) { return pcm ? 0 : -EIO; }
#else
extern unsigned eglSwapInterval(void *, int);
extern unsigned eglSwapBuffers(void *, void *);
extern int drmModeSetCrtc(int, unsigned, unsigned, unsigned, unsigned, unsigned *, int, const struct mode *);
extern int drmModePageFlip(int, unsigned, unsigned, unsigned, void *);
extern int drmHandleEvent(int, void *);
extern int snd_pcm_hw_params_get_buffer_size(const void *, unsigned long *);
extern int snd_pcm_hw_params_set_rate_near(void *, void *, unsigned *, int *);
extern long snd_pcm_writei(void *, const void *, unsigned long);
extern int snd_pcm_wait(void *, int);
extern long snd_pcm_avail(void *);
extern int snd_pcm_recover(void *, int, int);
static unsigned iterations = 120;
static unsigned submitted, pictures;
static retro_audio_buffer_status_callback_t on_status;

static bool environment(unsigned cmd, void *data)
{
    if (cmd == RETRO_ENVIRONMENT_SET_AUDIO_BUFFER_STATUS_CALLBACK)
        on_status = ((struct retro_audio_buffer_status_callback*)data)->callback;
    return true;
}
static void video(const void *p, unsigned w, unsigned h, size_t pitch)
{
    assert(w == 256 && h == 224 && pitch == 512);
    submitted++;
    pictures += p != NULL;
}
static size_t batch(const int16_t *p, size_t n)
{ assert(n == 8 && p); return n - 1; }
static void sample(int16_t a, int16_t b) { assert(a == 1 && b == 2); }
static void *display(void *unused)
{
    for (unsigned i = 0; i < iterations; ++i) {
        assert(eglSwapBuffers(NULL, i == 2 ? NULL : &i) == (i != 2));
        assert(drmModePageFlip(0, 0, i, 0, NULL) == (i == 8 ? -1 : 0));
        assert(errno == EBUSY);
        assert(drmHandleEvent(i, NULL) == (i == 4 ? -1 : 0));
        if (iterations == 120) usleep(4000);
    }
    return NULL;
}
static uint64_t stamp(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * (uint64_t)1000000 + ts.tv_nsec / 1000;
}

int main(int argc, char **argv)
{
    if (argc > 1) iterations = (unsigned)atoi(argv[1]);
    void *d = dlopen("./fixture.so", RTLD_NOW);
    assert(d);
    bool motion = argc == 3;
    bool prefer = motion && atoi(argv[2]) != 0;
    if (motion) {
        void (*test_motion)(void) = dlsym(d, "test_motion");
        assert(test_motion && iterations == 144);
        test_motion();
    }
#define GET(func) __typeof__(&func) func = dlsym(d, #func); assert(func)
    GET(retro_set_environment);
    GET(retro_set_audio_sample);
    GET(retro_set_audio_sample_batch);
    GET(retro_set_video_refresh);
    GET(retro_get_system_av_info);
    GET(retro_run);
    GET(retro_unload_game);
    retro_set_environment(environment);
    retro_set_audio_sample_batch(batch);
    retro_set_audio_sample(sample);
    retro_set_video_refresh(video);
    struct retro_system_av_info info = {0};
    retro_get_system_av_info(&info);
    struct mode m = {.w = 240, .h = 240, .hz = 60};
    unsigned hz = 0;
    unsigned long n = 0;
    assert(eglSwapInterval(NULL, 1) == 1);
    assert(!drmModeSetCrtc(0, 0, 0, 0, 0, NULL, 1, &m));
    assert(!snd_pcm_hw_params_get_buffer_size(NULL, &n) && n == 4096);
    assert(!snd_pcm_hw_params_set_rate_near(NULL, NULL, &hz, NULL) && hz == 48000);
    pthread_t thread;
    uint64_t begin = stamp();
    for (unsigned i = 1; i <= iterations; ++i) {
        retro_run();
        if (motion) {
            // Sixty alternating fresh/repeat pairs, 23 extra repeats, then motion.
            unsigned fresh = i <= 120 ? (i + 1) / 2 : 60 + (i == 144);
            unsigned repeats = (i >= 131) + (i >= 143);
            assert(pictures == fresh);
            assert(submitted == (prefer ? fresh + repeats : i));
        }
        if (i == 1) assert(!pthread_create(&thread, NULL, display, NULL));
        on_status(true, 25, i == 3);
        assert(snd_pcm_writei(&i, NULL, 10) == 10);
        if (i == 3) {
            assert(snd_pcm_avail(NULL) == -EPIPE);
            assert(snd_pcm_wait(NULL, -1) == -EPIPE);
            assert(!snd_pcm_recover(&i, -EPIPE, 1));
            assert(snd_pcm_writei(NULL, NULL, 10) == -EPIPE);
            assert(snd_pcm_recover(NULL, -EPIPE, 1) == -EIO);
            assert(!snd_pcm_recover(&i, -EAGAIN, 1));
        }
        if (iterations == 120) usleep(i == 60 ? 80000 : 10000);
    }
    assert(!pthread_join(thread, NULL));
    printf("Fixture ran %u cycles in %llu us\n", iterations, (unsigned long long)(stamp() - begin));
    if (argc < 2) retro_unload_game(); // Exercise destructor fallback on stress run.
    dlclose(d);
    return 0;
}
#endif
