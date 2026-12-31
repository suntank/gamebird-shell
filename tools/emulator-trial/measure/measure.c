// Single-core RetroArch trial on the Game Bird armhf image (glibc >= 2.34).
// Only the diagnostic child is preloaded. No frame, sample, game path or input data is saved.
#define _GNU_SOURCE
#define _FILE_OFFSET_BITS 64
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <libretro.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static void *lookup(void *handle, const char *name)
{
    void *(*resolve)(void *, const char *) = dlvsym(RTLD_NEXT, "dlsym", "GLIBC_2.34");
    return resolve ? resolve(handle, name) : NULL;
}

// Hash the DSO that supplies retro_run, regardless of the filename in the launcher.
// OpenSSL 3 is on the kit. A missing digest is an incomplete trial, never a game failure.
static bool identity(void *run, char out[65])
{
    Dl_info d;
    if (!dladdr(run, &d) || !d.dli_fname) return false;
    int fd = open(d.dli_fname, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) return false;
    struct stat st;
    bool valid = !fstat(fd, &st) && S_ISREG(st.st_mode) &&
                 st.st_size > 0 && st.st_size <= 128 * 1024 * 1024;
    void *p = valid ? mmap(NULL, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0) : MAP_FAILED;
    close(fd);
    if (p == MAP_FAILED) return false;
    void *lib = dlopen("libcrypto.so.3", RTLD_NOW | RTLD_LOCAL);
    unsigned char *(*sha)(const void *, size_t, unsigned char *) =
        lib ? lookup(lib, "SHA256") : NULL;
    unsigned char digest[32];
    valid = sha && sha(p, st.st_size, digest);
    if (lib) dlclose(lib);
    munmap(p, st.st_size);
    if (valid)
        for (unsigned i = 0; i < sizeof digest; ++i)
            snprintf(out + 2*i, 3, "%02x", digest[i]);
    return valid;
}

static uint64_t now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}

static bool read_token(const char *path, char word[32])
{
    FILE *f = fopen(path, "re");
    if (!f) return false;
    bool ok = fscanf(f, "%31s", word) == 1;
    fclose(f);
    return ok;
}

static int number(const char *path)
{
    char word[32];
    if (!read_token(path, word)) return -1;
    char *end;
    long n = strtol(word, &end, 10);
    return !*end && n >= 0 && n <= 10000000 ? (int)n : -1;
}

static const char *governor(void)
{
    static const char *names[] = {"ondemand", "powersave", "performance", "conservative",
                                  "schedutil", "userspace", NULL};
    char word[32];
    if (read_token("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor", word))
        for (int i = 0; names[i]; ++i)
            if (!strcmp(names[i], word)) return names[i];
    return "unknown";
}

static int hdmi_connected(void)
{
    int result = -1;
    for (unsigned card = 0; card < 3; ++card)
        for (unsigned port = 1; port <= 2; ++port) {
            char path[80], word[32];
            snprintf(path, sizeof path, "/sys/class/drm/card%u-HDMI-A-%u/status", card, port);
            if (read_token(path, word)) {
                if (!strcmp(word, "connected")) return 1;
                if (!strcmp(word, "disconnected")) result = 0;
            }
        }
    return result;
}

static int throttled(void)
{
    // Raspberry Pi firmware GET_THROTTLED, query only. Zero mask leaves sticky flags intact.
    int fd = open("/dev/vcio", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    _Alignas(16) uint32_t data[] = {7 * sizeof(uint32_t), 0, 0x00030046, 4, 0, 0, 0};
    int result = ioctl(fd, _IOWR(100, 0, char *), data);
    close(fd);
    return !result && data[1] == 0x80000000 && data[4] == 0x80000004 ? (int)data[5] : -1;
}

enum channel { RUN, PICTURE, SWAP, FLIP, PCM, CHANNELS };
static const char *names[] = {"run", "picture", "swap", "flip", "pcm"};
// Half-millisecond ceilings. Large outliers retain their exact maximum.
enum { BINS = 401 };
struct gaps { unsigned count, n, slow, hist[BINS]; uint64_t max_us; };
#define COUNTERS(F) F(dupes) F(swap_failed) F(flip_failed) F(drm_events) F(drm_failed) \
    F(sample_frames) F(short_frames) F(alsa_frames) F(write_epipe) F(wait_epipe) \
    F(avail_epipe) F(recover_epipe) F(recover_failed) F(buffer_reports) F(low_buffer)
#define FIELD(x) unsigned x;
struct stats { uint64_t emu_ns; COUNTERS(FIELD) struct gaps gaps[CHANNELS]; };
struct state {
    unsigned fps_milli, source_hz, width, height, mode_w, mode_h, mode_hz;
    unsigned min_latency_ms, alsa_buffer_frames, alsa_hz;
    int swap_interval;
};
static struct state current = {.swap_interval = -1};
static struct stats window;
static uint64_t last[CHANNELS], start_us, end_us;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static pthread_t writer;
static atomic_bool running;
static atomic_uint singles;
static FILE *logfile;
static pid_t owner;
static bool started, stopped, sensors;

static void event(enum channel c)
{
    struct gaps *g = &window.gaps[c];
    uint64_t now = now_us();
    ++g->count;
    if (last[c]) {
        uint64_t gap = now - last[c], bin = (gap + 499) / 500;
        ++g->hist[bin < BINS ? bin : BINS - 1];
        ++g->n;
        if (gap > 50000) ++g->slow;
        if (gap > g->max_us) g->max_us = gap;
    }
    last[c] = now;
}

static void add(struct stats *all, const struct stats *s)
{
#define ADD(x) all->x += s->x;
    COUNTERS(ADD)
    all->emu_ns += s->emu_ns;
    for (unsigned i = 0; i < CHANNELS; ++i) {
        struct gaps *a = &all->gaps[i];
        const struct gaps *b = &s->gaps[i];
        a->count += b->count;
        a->n += b->n;
        a->slow += b->slow;
        if (b->max_us > a->max_us) a->max_us = b->max_us;
        for (unsigned j = 0; j < BINS; ++j) a->hist[j] += b->hist[j];
    }
}

static int p95(const struct gaps *g)
{
    if (!g->n) return -1;
    unsigned target = g->n - g->n / 20;
    for (int i = 0; i < BINS-1; ++i) {
        if (target <= g->hist[i]) return i * 500;
        target -= g->hist[i];
    }
    return 200000; // clipped at 200 ms
}

static void report(const char *type, uint64_t elapsed, uint64_t span,
                   const struct stats *s, const struct state *v)
{
    fprintf(logfile, "{\"type\":\"%s\",\"elapsed_us\":%llu,\"wall_us\":%llu,\"emu_us\":%llu",
            type, (unsigned long long)elapsed, (unsigned long long)span,
            (unsigned long long)((s->emu_ns + 500) / 1000));
#define PRINT(x) fprintf(logfile, ",\"" #x "\":%u", s->x);
    COUNTERS(PRINT)
    for (int i = 0; i < CHANNELS; ++i) {
        const struct gaps *g = &s->gaps[i];
        const char *k = names[i];
        fprintf(logfile, ",\"%s\":%u,\"%s_p95_us\":%d,\"%s_max_us\":%llu,\"%s_gt50ms\":%u",
                k, g->count, k, p95(g), k, (unsigned long long)g->max_us, k, g->slow);
    }
    fprintf(logfile, ",\"fps_milli\":%u,\"source_hz\":%u,\"width\":%u,\"height\":%u,"
            "\"mode_w\":%u,\"mode_h\":%u,\"mode_hz\":%u,\"swap_interval\":%d,"
            "\"min_latency_ms\":%u,\"alsa_buffer_frames\":%u,\"alsa_hz\":%u,"
            "\"governor\":\"%s\",\"cpu_khz\":%d,\"temp_mc\":%d,\"throttled\":%d,\"hdmi\":%d}\n",
            v->fps_milli, v->source_hz, v->width, v->height, v->mode_w, v->mode_h, v->mode_hz,
            v->swap_interval, v->min_latency_ms, v->alsa_buffer_frames, v->alsa_hz,
            sensors ? governor() : "unknown",
            sensors ? number("/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq") : -1,
            sensors ? number("/sys/class/thermal/thermal_zone0/temp") : -1,
            sensors ? throttled() : -1, sensors ? hdmi_connected() : -1);
    fflush(logfile);
}

static void *sample(void *unused)
{
    (void)unused;
    struct stats total = {0};
    uint64_t before = start_us;
    for (;;) {
        uint64_t until = before + 1000000;
        struct timespec deadline = {until / 1000000, (long)(until % 1000000) * 1000};
        pthread_mutex_lock(&lock);
        while (!stopped && !pthread_cond_clockwait(&changed, &lock, CLOCK_MONOTONIC, &deadline)) {}
        bool final = stopped;
        uint64_t now = final ? end_us : now_us();
        struct stats s = window;
        struct state state = current;
        s.sample_frames += atomic_exchange(&singles, 0);
        memset(&window, 0, sizeof window);
        pthread_mutex_unlock(&lock);
        add(&total, &s);
        report("window", now - start_us, now - before, &s, &state);
        if (final) {
            report("total", now - start_us, now - start_us, &total, &state);
            return NULL;
        }
        before = now;
    }
}

static void begin(void *run)
{
    started = true;
    const char *path = getenv("GB_MEASURE_LOG");
    if (!path || *path != '/') return;
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return;
    logfile = fdopen(fd, "w");
    if (!logfile) { close(fd); return; }
    owner = getpid();
    sensors = !getenv("GB_MEASURE_OFFLINE");
    char sha[65] = "";
    identity(run, sha);
    fprintf(logfile, "{\"type\":\"start\",\"version\":1,\"core_sha256\":\"%s\",\"sensors\":%d}\n", sha, sensors);
    fflush(logfile);
    pthread_attr_t attrs;
    pthread_attr_init(&attrs);
    pthread_attr_setstacksize(&attrs, 256 * 1024);
    start_us = now_us();
    if (!pthread_create(&writer, &attrs, sample, NULL)) running = true;
    pthread_attr_destroy(&attrs);
}

__attribute__((destructor)) static void finish(void)
{
    if (!logfile || getpid() != owner) return;
    if (atomic_exchange(&running, false)) {
        pthread_mutex_lock(&lock);
        stopped = true;
        end_us = now_us();
        pthread_cond_signal(&changed);
        pthread_mutex_unlock(&lock);
        pthread_join(writer, NULL);
    }
    fclose(logfile);
    logfile = NULL;
}

// The frontend registers its callbacks serially before entering retro_run.
static __typeof__(&retro_run) real_run;
static __typeof__(&retro_unload_game) real_unload;
static __typeof__(&retro_get_system_av_info) real_av;
static __typeof__(&retro_set_video_refresh) set_video;
static __typeof__(&retro_set_audio_sample) set_single;
static __typeof__(&retro_set_audio_sample_batch) set_batch;
static __typeof__(&retro_set_environment) set_env;
static retro_video_refresh_t video;
static retro_audio_sample_t single;
static retro_audio_sample_batch_t batch;
static retro_environment_t env;
static retro_audio_buffer_status_callback_t status;
static uint64_t frame_ns;

static void run(void)
{
    if (!started) begin(real_run);
    real_run();
    if (!running) return;
    pthread_mutex_lock(&lock);
    window.emu_ns += frame_ns;
    event(RUN);
    pthread_mutex_unlock(&lock);
}

static void unload(void)
{
    finish();
    real_unload();
}

static void timing(const struct retro_system_av_info *info)
{
    if (!info) return;
    double fps = info->timing.fps, hz = info->timing.sample_rate;
    pthread_mutex_lock(&lock);
    current.fps_milli = fps > 0 && fps < 1000 ? (unsigned)(fps * 1000 + 0.5) : 0;
    frame_ns = current.fps_milli ? (uint64_t)(1e9 / fps + 0.5) : 0;
    current.source_hz = hz > 0 && hz < 1000000 ? (unsigned)(hz + 0.5) : 0;
    pthread_mutex_unlock(&lock);
}

static void get_av(struct retro_system_av_info *info)
{
    real_av(info);
    timing(info);
}

static void observe_status(bool active, unsigned occupancy, bool low)
{
    if (running && active) {
        pthread_mutex_lock(&lock);
        ++window.buffer_reports;
        if (low) ++window.low_buffer;
        pthread_mutex_unlock(&lock);
    }
    status(active, occupancy, low);
}

static bool environment(unsigned command, void *info)
{
    if (command == RETRO_ENVIRONMENT_SET_AUDIO_BUFFER_STATUS_CALLBACK && info) {
        struct retro_audio_buffer_status_callback observer = {observe_status};
        retro_audio_buffer_status_callback_t fn =
            ((struct retro_audio_buffer_status_callback *)info)->callback;
        if (fn) {
            status = fn;
            return env(command, &observer);
        }
    }
    bool ok = env(command, info);
    if (ok && command == RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO) timing(info);
    if (ok && command == RETRO_ENVIRONMENT_SET_MINIMUM_AUDIO_LATENCY) {
        pthread_mutex_lock(&lock);
        current.min_latency_ms = info ? *(unsigned *)info : 0;
        pthread_mutex_unlock(&lock);
    }
    return ok;
}

static void refresh(const void *data, unsigned w, unsigned h, size_t pitch)
{
    if (running) {
        pthread_mutex_lock(&lock);
        current.width = w;
        current.height = h;
        if (data) event(PICTURE);
        else ++window.dupes;
        pthread_mutex_unlock(&lock);
    }
#ifdef GB_PSX_PREFER_NEW_PICTURES
    // Keep repeats out of the threaded presenter's pending slot during motion.
    // Still refresh the overlay occasionally when the core sends a long still.
    static unsigned still;
    if (!data && ++still < 12) return;
    still = 0;
#endif
    video(data, w, h, pitch);
}

static size_t samples(const int16_t *data, size_t n)
{
    size_t accepted = batch(data, n);
    if (running) {
        pthread_mutex_lock(&lock);
        window.sample_frames += n;
        if (accepted < n) window.short_frames += n - accepted;
        pthread_mutex_unlock(&lock);
    }
    return accepted;
}

static void one_sample(int16_t left, int16_t right)
{
    single(left, right);
    if (running) atomic_fetch_add_explicit(&singles, 1, memory_order_relaxed);
}

static void register_env(retro_environment_t cb)
{ env = cb; set_env(cb ? environment : NULL); }
static void register_video(retro_video_refresh_t cb)
{ video = cb; set_video(cb ? refresh : NULL); }
static void register_single(retro_audio_sample_t cb)
{ single = cb; set_single(cb ? one_sample : NULL); }
static void register_batch(retro_audio_sample_batch_t cb)
{ batch = cb; set_batch(cb ? samples : NULL); }

void *dlsym(void *handle, const char *name)
{
    void *symbol = lookup(handle, name);
    if (!symbol) return NULL;
#define HOOK(api, fn, wrapper) if (!strcmp(name, #api)) { fn = symbol; return wrapper; }
    HOOK(retro_run, real_run, run)
    HOOK(retro_unload_game, real_unload, unload)
    HOOK(retro_get_system_av_info, real_av, get_av)
    HOOK(retro_set_environment, set_env, register_env)
    HOOK(retro_set_video_refresh, set_video, register_video)
    HOOK(retro_set_audio_sample_batch, set_batch, register_batch)
    HOOK(retro_set_audio_sample, set_single, register_single)
    return symbol;
}

// RetroArch 1.20 armhf directly links these EGL, libdrm and ALSA entry points.
// Preserve the original result and errno even while measuring asynchronous threads.
#define CALL(fn, ...) \
    static _Atomic(__typeof__(&fn)) next; \
    __typeof__(&fn) real = atomic_load_explicit(&next, memory_order_relaxed); \
    if (!real) { real = lookup(RTLD_NEXT, #fn); atomic_store(&next, real); } \
    __auto_type result = real(__VA_ARGS__); \
    int saved_errno = errno
#define RECORD(body) do { pthread_mutex_lock(&lock); body; pthread_mutex_unlock(&lock); } while (0)
#define RETURN do { errno = saved_errno; return result; } while (0)

unsigned eglSwapBuffers(void *display, void *surface)
{
    CALL(eglSwapBuffers, display, surface);
    if (running) RECORD(if (result) event(SWAP); else ++window.swap_failed);
    RETURN;
}

unsigned eglSwapInterval(void *display, int interval)
{
    CALL(eglSwapInterval, display, interval);
    if (result) RECORD(current.swap_interval = interval);
    RETURN;
}

// Public drmModeModeInfo layout, through vrefresh. No connector strings or EDID.
struct mode {
    uint32_t clock;
    uint16_t w, hsync_start, hsync_end, htotal, hskew;
    uint16_t h, vsync_start, vsync_end, vtotal, vscan;
    uint32_t vrefresh;
};
int drmModeSetCrtc(int fd, uint32_t crtc, uint32_t fb, uint32_t x, uint32_t y,
                   uint32_t *connectors, int count, const struct mode *mode)
{
    CALL(drmModeSetCrtc, fd, crtc, fb, x, y, connectors, count, mode);
    if (!result && mode && count > 0)
        RECORD(current.mode_w = mode->w; current.mode_h = mode->h; current.mode_hz = mode->vrefresh);
    RETURN;
}

int drmModePageFlip(int fd, uint32_t crtc, uint32_t fb, uint32_t flags, void *data)
{
    CALL(drmModePageFlip, fd, crtc, fb, flags, data);
    if (running) RECORD(if (!result) event(FLIP); else ++window.flip_failed);
    RETURN;
}

int drmHandleEvent(int fd, void *context)
{
    CALL(drmHandleEvent, fd, context);
    if (running) RECORD(if (!result) ++window.drm_events; else ++window.drm_failed);
    RETURN;
}

int snd_pcm_hw_params_get_buffer_size(const void *params, unsigned long *frames)
{
    CALL(snd_pcm_hw_params_get_buffer_size, params, frames);
    if (!result && frames) RECORD(current.alsa_buffer_frames = *frames);
    RETURN;
}

int snd_pcm_hw_params_set_rate_near(void *pcm, void *params, unsigned *rate, int *dir)
{
    CALL(snd_pcm_hw_params_set_rate_near, pcm, params, rate, dir);
    if (!result && rate) RECORD(current.alsa_hz = *rate);
    RETURN;
}

long snd_pcm_writei(void *pcm, const void *data, unsigned long frames)
{
    CALL(snd_pcm_writei, pcm, data, frames);
    if (running) RECORD(
        if (result > 0) { event(PCM); window.alsa_frames += result; }
        if (result == -EPIPE) ++window.write_epipe
    );
    RETURN;
}

int snd_pcm_wait(void *pcm, int timeout)
{
    CALL(snd_pcm_wait, pcm, timeout);
    if (running && result == -EPIPE) RECORD(++window.wait_epipe);
    RETURN;
}

long snd_pcm_avail(void *pcm)
{
    CALL(snd_pcm_avail, pcm);
    if (running && result == -EPIPE) RECORD(++window.avail_epipe);
    RETURN;
}

int snd_pcm_recover(void *pcm, int err, int silent)
{
    CALL(snd_pcm_recover, pcm, err, silent);
    if (running && err == -EPIPE) RECORD(
        ++window.recover_epipe;
        if (result < 0) ++window.recover_failed
    );
    RETURN;
}
