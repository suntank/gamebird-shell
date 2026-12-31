/* ARM libretro functional probe for the original make-probe.py test programs. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "libretro.h"

static unsigned videos, polls, changes, frames, nonzero, format, width, height;
static unsigned frame, current, previous, baseline, pressed, available;
static char keys[96][96], values[96][96];
static unsigned count;

static bool environment(unsigned cmd, void *data) {
    struct retro_variable *v = data;
    switch (cmd) {
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
        *(const char **)data = ".";
        return true;
    case RETRO_ENVIRONMENT_GET_CAN_DUPE:
        *(bool *)data = true;
        return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
        format = *(enum retro_pixel_format *)data;
        return true;
    case RETRO_ENVIRONMENT_SET_VARIABLES:
        for (; v->key; v++) {
            const char *p = strstr(v->value, "; ");
            assert(p && count < 96);
            p += 2;
            snprintf(keys[count], sizeof(keys[count]), "%s", v->key);
            snprintf(values[count], sizeof(values[count]), "%.*s", (int)strcspn(p, "|"), p);
            count++;
        }
        return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE:
        for (unsigned i = 0; i < count; i++) {
            if (!strcmp(v->key, keys[i])) {
                v->value = values[i];
                return true;
            }
        }
        return false;
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
        *(bool *)data = false;
        return true;
    default:
        return false;
    }
}

static void video(const void *ptr, unsigned w, unsigned h, size_t pitch) {
    if (!ptr) return;
    const unsigned char *row = (const unsigned char *)ptr + pitch * (h / 2);
    if (format == RETRO_PIXEL_FORMAT_XRGB8888) {
        current = ((const uint32_t *)row)[w / 2] & 0xffffff;
        available = current & 255;
    } else {
        current = ((const uint16_t *)row)[w / 2] & 65535;
        available = current & 31;
    }
    if (frame == 6) baseline = available;
    if (frame == 18) pressed = available;
    changes += current != previous;
    previous = current;
    videos++;
    width = w;
    height = h;
}

static void sample(int16_t l, int16_t r) {
    nonzero += (l && r);
    frames++;
}
static size_t batch(const int16_t *samples, size_t n) {
    for (size_t i = 0; i < n; i++) sample(samples[i*2], samples[i*2+1]);
    return n;
}
static void poll(void) { polls++; }
static int16_t input(unsigned port, unsigned dev, unsigned index, unsigned id) {
    return port == 0 && dev == RETRO_DEVICE_JOYPAD && index == 0 &&
           id == RETRO_DEVICE_ID_JOYPAD_B && frame >= 10 && frame < 22;
}

int main(int argc, char **argv) {
    assert(argc == 3);
    FILE *fp = fopen(argv[1], "rb");
    assert(fp);
    fseek(fp, 0, SEEK_END);
    long len = ftell(fp);
    assert(len > 0 && len <= 1048576);
    rewind(fp);
    void *buf = malloc(len);
    assert(buf && fread(buf, 1, len, fp) == (size_t)len);
    fclose(fp);
    struct retro_game_info game = {argv[1], buf, len, NULL};
    struct retro_system_info sys = {0};
    struct retro_system_av_info av = {0};
    retro_set_environment(environment);
    retro_set_video_refresh(video);
    retro_set_audio_sample(sample);
    retro_set_audio_sample_batch(batch);
    retro_set_input_poll(poll);
    retro_set_input_state(input);
    retro_get_system_info(&sys);
    assert(!sys.block_extract && !sys.need_fullpath);
    fp = fopen(argv[2], "r");
    assert(fp);
    char line[256], key[96], value[96];
    while (fgets(line, sizeof(line), fp)) {
        if (sscanf(line, " %95s = \"%95[^\"]", key, value) == 2) {
            unsigned i = 0;
            for (; i < count && strcmp(keys[i], key); i++);
            assert(i < count);
            strcpy(values[i], value);
        }
    }
    fclose(fp);
    retro_init();
    if (!retro_load_game(&game)) return 4;
    retro_get_system_av_info(&av);
    size_t size = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    unsigned char *save = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
    if (size && save) memset(save, 0, size);
    for (frame = 0; frame < 32; frame++) retro_run();
    int basic = strstr(argv[1], "plain") || strstr(argv[1], "pal");
    int sram = size == 8192 && save && save[0] == 0x6e && save[1] >= 28 && (save[2] & 0x80);
    int controller = baseline == 0 && pressed > 0 && available == 0;
    int pass = videos >= 30 && polls >= 30 && changes >= 25 && width >= 256 &&
        height >= 224 && frames > 13000 && nonzero > 10000 && controller && (!basic || sram);
    size_t state_size = retro_serialize_size();
    void *state = calloc(1, state_size);
    assert(state && state_size);
    int roundtrip = retro_serialize(state, state_size) && retro_unserialize(state, state_size);
    free(state);
    pass = pass && roundtrip;
    printf("%s %s %s %.2fHz %ux%u frames=%u changes=%u polls=%u B=%u/%u/%u audio=%u/%u stereo_nonzero=%u SRAM=%zu checked=%s state=%s %s\n",
        sys.library_name, sys.library_version, argv[1], av.timing.fps, width, height,
        videos, changes, polls, baseline, pressed, available, frames,
        (unsigned)av.timing.sample_rate, nonzero, size, basic ? (sram ? "yes" : "failed") : "n/a",
        roundtrip ? "ok" : "failed", pass ? "PASS" : "FAIL");
    retro_unload_game();
    retro_deinit();
    free(buf);
    return pass ? 0 : 1;
}
