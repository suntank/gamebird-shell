// Optional RetroArch KMS presenter for the Game Bird SPI panel. The frontend
// owns the GBM buffers and waits for a real page-flip event before recycling
// them. Keep that contract and send a single damage clip with each flip.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <gbm.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

enum { SIDE = 240 };
struct frame {
    int fd;
    uint32_t crtc, fb;
    void *user;
    struct gbm_bo *bo;
};

static struct {
    uint32_t id, fb, damage;
} plane;
static int (*legacy)(int, uint32_t, uint32_t, uint32_t, void *);
static struct gbm_bo *front;
static int probed, enabled;
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static pthread_t thread;
static struct frame job;
static int running, stopping;

static void *next(const char *name)
{
    // Call glibc directly even under the libretro benchmark's dlsym wrapper.
    void *(*resolve)(void *, const char *) = dlvsym(RTLD_NEXT, "dlsym", "GLIBC_2.34");
    return resolve(RTLD_NEXT, name);
}

static int detect(int fd, uint32_t crtc)
{
    struct stat st;
    char path[128], driver[256];
    if (fstat(fd, &st) || !S_ISCHR(st.st_mode)) return 0;
    snprintf(path, sizeof path, "/sys/dev/char/%u:%u/device/driver",
             major(st.st_rdev), minor(st.st_rdev));
    ssize_t n = readlink(path, driver, sizeof driver - 1);
    if (n <= 0) return 0;
    driver[n] = 0;
    if (!strrchr(driver, '/') || strcmp(strrchr(driver, '/') + 1, "panel-mipi-dbi-spi"))
        return 0;
    if (drmSetClientCap(fd, DRM_CLIENT_CAP_ATOMIC, 1)) return 0;
    drmModePlaneRes *planes = drmModeGetPlaneResources(fd);
    if (!planes) return 0;
    for (uint32_t i = 0; i < planes->count_planes; ++i) {
        uint32_t id = planes->planes[i];
        drmModeObjectProperties *props = drmModeObjectGetProperties(fd, id, DRM_MODE_OBJECT_PLANE);
        if (!props) continue;
        int primary = 0, active = 0;
        uint32_t fb = 0, damage = 0;
        for (uint32_t j = 0; j < props->count_props; ++j) {
            drmModePropertyRes *p = drmModeGetProperty(fd, props->props[j]);
            if (!p) continue;
            if (!strcmp(p->name, "type")) primary = props->prop_values[j] == DRM_PLANE_TYPE_PRIMARY;
            if (!strcmp(p->name, "CRTC_ID")) active = props->prop_values[j] == crtc;
            if (!strcmp(p->name, "FB_ID")) fb = p->prop_id;
            if (!strcmp(p->name, "FB_DAMAGE_CLIPS")) damage = p->prop_id;
            drmModeFreeProperty(p);
        }
        drmModeFreeObjectProperties(props);
        if (primary && active && fb && damage) {
            plane.id = id;
            plane.fb = fb;
            plane.damage = damage;
            break;
        }
    }
    drmModeFreePlaneResources(planes);
    return plane.id != 0;
}

// Compare every XRGB pixel, including borders and the battery overlay.
// Coordinates are exclusive at the right and bottom edges.
typedef uint32_t image[SIDE][SIDE];
static struct drm_mode_rect bounds(const image old, const image now)
{
    struct drm_mode_rect r = {SIDE, SIDE, 0, 0};
    for (int y = 0; y < SIDE; ++y) {
        if (!memcmp(old[y], now[y], sizeof now[y])) continue;
        if (r.y1 > y) r.y1 = y;
        r.y2 = y + 1;
        for (int x = 0; x < r.x1; ++x)
            if (old[y][x] != now[y][x]) r.x1 = x;
        for (int x = SIDE - 1; x >= r.x2; --x)
            if (old[y][x] != now[y][x]) r.x2 = x + 1;
    }
    // Even an identical frame gets a real flip and completion event.
    if (!r.y2) return (struct drm_mode_rect){0, 0, 1, 1};
    return r;
}

static int present(struct frame f)
{
    static image pictures[2];
    static unsigned current;
    static int first = 1;
    uint32_t stride;
    void *map = NULL;
    const uint8_t *src = gbm_bo_map(f.bo, 0, 0, SIDE, SIDE, GBM_BO_TRANSFER_READ, &stride, &map);
    if (!src) {
        perror("Game Bird SPI map");
        return -1;
    }
    const size_t row = sizeof pictures[0][0];
    if (stride == row) memcpy(pictures[current], src, sizeof(image));
    else if (stride > row)
        for (int y = 0; y < SIDE; ++y) memcpy(pictures[current][y], src + y * stride, row);
    gbm_bo_unmap(f.bo, map);
    if (stride < row) return -1;
    struct drm_mode_rect r = first ? (struct drm_mode_rect){0, 0, SIDE, SIDE}
                                   : bounds(pictures[current ^ 1], pictures[current]);
    uint32_t blob;
    if (drmModeCreatePropertyBlob(f.fd, &r, sizeof r, &blob)) return -1;
    drmModeAtomicReq *req = drmModeAtomicAlloc();
    int rc = -1;
    if (req) {
        if (drmModeAtomicAddProperty(req, plane.id, plane.fb, f.fb) > 0 &&
            drmModeAtomicAddProperty(req, plane.id, plane.damage, blob) > 0)
            rc = drmModeAtomicCommit(f.fd, req, DRM_MODE_ATOMIC_NONBLOCK | DRM_MODE_PAGE_FLIP_EVENT, f.user);
        drmModeAtomicFree(req);
    }
    drmModeDestroyPropertyBlob(f.fd, blob);
    first = 0;
    current ^= 1;
    return rc;
}

// Exactly one job. Never overwrite a pending frame. The KMS event still
// supplies backpressure while the core starts work on the following VI.
static void *worker(void *unused)
{
    (void)unused;
    pthread_mutex_lock(&mutex);
    for (;;) {
        while (!job.bo && !stopping) pthread_cond_wait(&changed, &mutex);
        if (!job.bo) break;
        if (present(job)) {
            enabled = 0;
            fprintf(stderr, "Game Bird SPI disabled, reverting to full flips\n");
            if (legacy(job.fd, job.crtc, job.fb, DRM_MODE_PAGE_FLIP_EVENT, job.user))
                perror("Game Bird SPI full flip failed");
        }
        job.bo = NULL;
        pthread_cond_broadcast(&changed);
    }
    pthread_mutex_unlock(&mutex);
    return NULL;
}

struct gbm_bo *gbm_surface_lock_front_buffer(struct gbm_surface *surface)
{
    static struct gbm_bo *(*lock)(struct gbm_surface *);
    if (!lock) lock = next("gbm_surface_lock_front_buffer");
    front = lock(surface);
    return front;
}

int drmModePageFlip(int fd, uint32_t crtc, uint32_t fb, uint32_t flags, void *user)
{
    if (!legacy) legacy = next("drmModePageFlip");
    struct frame f = {fd, crtc, fb, user, front};
    front = NULL;
    pthread_mutex_lock(&mutex);
    while (job.bo) pthread_cond_wait(&changed, &mutex);
    int compatible = f.bo && flags == DRM_MODE_PAGE_FLIP_EVENT &&
        gbm_bo_get_width(f.bo) == SIDE && gbm_bo_get_height(f.bo) == SIDE &&
        gbm_bo_get_format(f.bo) == GBM_FORMAT_XRGB8888;
    if (!probed) {
        probed = 1;
        enabled = compatible && detect(fd, crtc);
        // Keep all GBM mapping on the same thread, including the first frame.
        running = enabled = enabled && !pthread_create(&thread, NULL, worker, NULL);
        if (enabled) fprintf(stderr, "Game Bird SPI damage enabled\n");
    }
    if (!compatible || (job.crtc && (job.crtc != crtc || job.fd != fd))) enabled = 0;
    if (!enabled) {
        pthread_mutex_unlock(&mutex);
        return legacy(fd, crtc, fb, flags, user);
    }
    job = f;
    pthread_cond_signal(&changed);
    pthread_mutex_unlock(&mutex);
    return 0;
}

// Drain the worker before the frontend can destroy the surface or exit.
__attribute__((destructor)) static void finish(void)
{
    if (!running) return;
    pthread_mutex_lock(&mutex);
    stopping = 1;
    enabled = 0;
    pthread_cond_signal(&changed);
    pthread_mutex_unlock(&mutex);
    pthread_join(thread, NULL);
    running = 0;
}

void gbm_surface_destroy(struct gbm_surface *surface)
{
    void (*destroy)(struct gbm_surface *) = next("gbm_surface_destroy");
    finish();
    destroy(surface);
}

void gbm_surface_release_buffer(struct gbm_surface *surface, struct gbm_bo *bo)
{
    static void (*release)(struct gbm_surface *, struct gbm_bo *);
    if (!release) release = next("gbm_surface_release_buffer");
    pthread_mutex_lock(&mutex);
    while (job.bo == bo && bo) pthread_cond_wait(&changed, &mutex);
    pthread_mutex_unlock(&mutex);
    release(surface, bo);
}
