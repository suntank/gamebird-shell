// Test the shipped ARM core without a game or external BIOS. Run in a fresh
// scratch directory. Host emulation can verify behavior but cannot measure Pi FPS.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <libretro.h>
static unsigned frames, pictures, samples, input_polls, changes, last, limit;
static char keys[64][96], values[64][96];
static struct retro_audio_buffer_status_callback status;
static bool environment(unsigned cmd, void *p) {
    switch (cmd) {
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: return *(int*)p == RETRO_PIXEL_FORMAT_RGB565;
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY: *(const char **)p = "."; return true;
    case RETRO_ENVIRONMENT_SET_AUDIO_BUFFER_STATUS_CALLBACK:
        if (p) status = *(struct retro_audio_buffer_status_callback*)p;
        return true;
    case RETRO_ENVIRONMENT_SET_MINIMUM_AUDIO_LATENCY:
        printf("Requested minimum audio latency %u ms\n", *(unsigned*)p); return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        struct retro_variable *v = p;
        for (int i = 0; i < limit; ++i)
            if (!strcmp(keys[i],v->key)) { v->value = values[i]; return true; }
        v->value = NULL; return false;
    }
    default: return false;
    }
}
static void video(const void* pixels, unsigned w, unsigned h, size_t pitch) {
    frames++;
    if (!pixels || !w || !h || pitch < 2*w) return;
    unsigned color = *(const uint16_t*)pixels;
    if (last != color) changes++;
    last = color;
    pictures++;
}
static void poll(void) { input_polls++; }
static int16_t pad(unsigned p, unsigned d, unsigned i, unsigned key) { return 0; }
static size_t sound(const int16_t *data, size_t n) { samples += n; return n; }
int main(int argc, char **argv) {
    if (argc != 2) return 2;
    FILE *config = fopen(argv[1],"r");
    if (!config) return 2;
    char line[256];
    while (limit < 64 && fgets(line,sizeof(line),config))
        if (sscanf(line,"%95s = \"%95[^\"]\"",keys[limit],values[limit]) == 2) limit++;
    fclose(config);
    // A small original MIPS program. Set GPU mode, wait on each VBlank,
    // advance the red channel and issue a full-screen VRAM fill.
    uint32_t exe[1024] = {
        [0] = 0x582d5350, [1] = 0x45584520,
        [4] = 0x80010000, [6] = 0x80010000, [7] = 2048, [12] = 0x801fff00,
        [512] = 0x3c081f80, 0x3c090300, 0xad091814, 0x3c090800, 0x35290001,
        0xad091814, 0x3c0a0200, 0x3c0b00f0, 0x356b0140,
        0x950c1070, 0, 0x318c0001, 0x1180fffc, 0, 0xa5001070,
        0x254a0008, 0xad0a1810, 0xad001810, 0xad0b1810, 0x1000fff5, 0
    };
    FILE *f = fopen("probe.exe","wbx");
    if (!f || fwrite(exe,sizeof exe,1,f) != 1 || fclose(f)) return 2;
    retro_set_environment(environment);
    retro_set_video_refresh(video);
    retro_set_audio_sample_batch(sound);
    retro_set_input_poll(poll);
    retro_set_input_state(pad);
    retro_init();
    struct retro_game_info game = {.path="./probe.exe"};
    if (!retro_load_game(&game)) return 3;
    for (int i = 0; i < 120; ++i) {
        bool starved = i >= 70 && i < 85;
        if (status.callback) status.callback(true,starved ? 5 : 90,starved);
        retro_run();
    }
    printf("frames %u pictures %u changes %u stereo samples %u polls %u audio monitor %d\n",
           frames,pictures,changes,samples,input_polls,!!status.callback);
    retro_unload_game();
    retro_deinit();
    return !(frames >= 110 && pictures >= 80 && changes >= 40 && samples > 70000 && input_polls >= 100);
}
