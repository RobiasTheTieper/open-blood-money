#include "engine/drawing/old/_sdl/movieframing.h"

int main() {
    Uint8 frame[60][80][4] = {};
    if (MovieMatte(&frame[0][0][0], 80, 60) != -1)
        return 1;
    for (int i = 12; i < 48; ++i)
        SDL_memset(frame[i], 255, sizeof(frame[i]));
    if (MovieMatte(&frame[0][0][0], 80, 60) != 12)
        return 2;
    SDL_memset(frame[0], 255, sizeof(frame[0]));
    if (MovieMatte(&frame[0][0][0], 80, 60) != -1)
        return 3;

    // 4:3 movie containing a wide picture, and full-frame 16:9 video.
    SDL_GPUBlitRegion r = {};
    r.w = 800;
    r.h = 600;
    MovieFillRect(r, 4.0f / 3, { 129, 129 }, 1920, 1080);
    if (r.x != 96 || r.y != 129 || r.w != 608 || r.h != 342)
        return 4;
    r.w = 1280;
    r.h = 720;
    MovieFillRect(r, 16.0f / 9, { -1, -1 }, 1024, 768);
    if (r.x != 160 || r.y != 0 || r.w != 960 || r.h != 720)
        return 5;
    r.w = 1280;
    r.h = 720;
    MovieFillRect(r, 16.0f / 9, {}, 2560, 1080);
    if (r.x != 0 || r.y != 90 || r.w != 1280 || r.h != 540)
        return 6;
    r.w = 1280;
    r.h = 720;
    MovieFillRect(r, 16.0f / 9, XboxMovieBorders("M00_Star.wmv"), 1920, 1080);
    if (r.x != 156 || r.y != 88 || r.w != 967 || r.h != 544)
        return 7;
    r.w = 1280;
    r.h = 720;
    MovieFillRect(r, 16.0f / 9, XboxMovieBorders("outro.wmv"), 1920, 1080);
    if (r.y != 86 || r.h != 519 || r.w != 923)
        return 8;
    if (XboxMovieBorders("Trailer.wmv").top != 113 || XboxMovieBorders("Intro_bi.wmv").top != 40 || XboxMovieBorders("unknown.wmv").top != 0)
        return 9;
    return 0;
}
