/* soundcheck.c - the C side of soundcheck.js: frames of 129 numbers in (dt, then the sound), the bands out. */
#include <stdio.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
#include "../../src/native/scene.h"

static Scene s;
int main(void)
{
    float f[129];
    int n, side;
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    s.hears = 1;
    while (fread(f, sizeof f, 1, stdin) == 1) {
        scene_sound(&s, f + 1);
        sound_step(&s, f[0]);
        for (n = 64; n >= 16; n /= 2)
            for (side = 0; side < 2; side++)
                fwrite(sound_bands(&s, side, n), 4, (size_t)n, stdout);
    }
    return 0;
}
