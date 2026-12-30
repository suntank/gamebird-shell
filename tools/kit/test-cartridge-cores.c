// Synthetic spin loops only. Compile for ARM with the supplied libretro.h.
// Link to one core per process. No commercial software or BIOS is required.
#include <libretro.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <assert.h>

static unsigned frames, samples, polls, reads, width, height;
static bool env(unsigned cmd, void *p) {
    switch (cmd) {
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
    case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
    case RETRO_ENVIRONMENT_SET_VARIABLES:
    case RETRO_ENVIRONMENT_SET_GEOMETRY:
        return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        struct retro_variable *opt = p;
        opt->value = NULL;
        if (!strcmp(opt->key, "mgba_use_bios") || !strcmp(opt->key, "mgba_sgb_borders")) opt->value = "OFF";
        if (!strcmp(opt->key, "quicknes_use_overscan_v") || !strcmp(opt->key, "quicknes_use_overscan_h")) opt->value = "enabled";
        return opt->value != NULL;
    }
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
        *(const char **)p = ".";
        return true;
    default:
        return false;
    }
}
static void video(const void *data, unsigned w, unsigned h, size_t pitch) {
    if (data && w && h && pitch) { frames++; width = w; height = h; }
}
static size_t audio(const int16_t *p, size_t n) { if (p) samples += n; return n; }
static void sample(int16_t l, int16_t r) { (void)l; (void)r; samples++; }
static void poll(void) { polls++; }
static int16_t input(unsigned port, unsigned device, unsigned index, unsigned id) {
    (void)index;
    if (!port && device == RETRO_DEVICE_JOYPAD) reads++;
    return id == RETRO_DEVICE_ID_JOYPAD_A && polls == 3;
}
int main(int argc, char **argv) {
    assert(argc == 2);
    struct retro_system_info sys = {0};
    struct retro_system_av_info av = {0};
    static unsigned char data[65536];
    const char *ext = argv[1];
    char path[32];
    snprintf(path, sizeof path, "test.%s", ext);
    struct retro_game_info game = {path, data, sizeof data, NULL};
    if (!strcmp(ext, "gb") || !strcmp(ext, "gbc")) {
        game.size = 32768;
        data[0x100] = 0x18; data[0x101] = 0xfe;
        memcpy(data+0x104, "\xce\xed\x66\x66", 4);
        data[0x143] = !strcmp(ext,"gbc") ? 0xc0 : 0;
    } else if (!strcmp(ext, "gba")) {
        memcpy(data, "\xfe\xff\xff\xea", 4);
        data[0xb2] = 0x96;
    } else if (!strcmp(ext, "nes")) {
        game.size = 16 + 16384 + 8192;
        memcpy(data, "NES\x1a\x01\x01", 6);
        memcpy(data+16, "\x4c\x00\x80", 3);
        data[16+0x3ffd] = 0x80;
    } else {
        assert(!strcmp(ext, "md"));
        memcpy(data, "\x00\xff\xff\x00\0\0\x02\0", 8);
        memcpy(data+0x100, "SEGA GENESIS    ", 16);
        data[0x1f0] = 'U';
        memcpy(data+0x200, "\x60\xfe", 2);
    }
    retro_set_environment(env);
    retro_set_video_refresh(video);
    retro_set_audio_sample(sample);
    retro_set_audio_sample_batch(audio);
    retro_set_input_poll(poll);
    retro_set_input_state(input);
    retro_get_system_info(&sys);
    assert(strstr(sys.valid_extensions, ext));
    retro_init();
    assert(retro_load_game(&game));
    retro_get_system_av_info(&av);
    retro_set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
    for (unsigned i=0; i<10; ++i) retro_run();
    size_t n = retro_serialize_size();
    void *state = calloc(1, n);
    assert(n && state && retro_serialize(state,n));
    retro_run();
    assert(retro_unserialize(state,n));
    free(state);
    printf("%s %s %ux%u aspect %.3f frames %u samples %u polls %u input reads %u state %zu\n",
           ext, sys.library_name, width, height, av.geometry.aspect_ratio, frames, samples, polls, reads, n);
    fflush(stdout);
    assert(frames && samples && polls);
    if (ext[0]=='g') assert(width == (ext[2]=='a' ? 240 : 160) && height == (ext[2]=='a' ? 160 : 144));
    retro_unload_game();
    retro_deinit();
}
