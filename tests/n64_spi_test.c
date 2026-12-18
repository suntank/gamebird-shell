// Pure buffer tests. Build with the same development headers as spi.c.
// No KMS device or cartridge required.
#include "../tools/n64/spi.c"
#include <assert.h>

static image now, last;

static void verify(int x1, int y1, int x2, int y2)
{
    struct drm_mode_rect clip = bounds(last, now);
    assert(clip.x1 == x1 && clip.x2 == x2 && clip.y1 == y1 && clip.y2 == y2);
    for (int y = y1; y < y2; ++y)
        memcpy(last[y] + x1, now[y] + x1, (x2 - x1) * sizeof(uint32_t));
    assert(!memcmp(last, now, sizeof last));
}

int main(void)
{
    verify(0, 0, 1, 1);
    now[239][239] = 1;
    verify(239, 239, 240, 240);
    now[0][0] = 2;
    now[239][239] = 0;
    verify(0, 0, 240, 240);
    now[180][15] = 8;
    now[31][172] = 9;
    now[58][195] = 10;
    verify(15, 31, 196, 181);
    // An overlay or previously dirty border may change outside the game.
    now[8][16] = 32;
    now[222][15] = 64;
    verify(15, 8, 17, 223);
    verify(0, 0, 1, 1);
    return 0;
}
