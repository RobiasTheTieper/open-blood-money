#ifndef OPENBLOOD_MOVIEFRAMING_H
#define OPENBLOOD_MOVIEFRAMING_H

#include <SDL3/SDL.h>

// Many of the original 4:3 Bink and 16:9 Xbox files contain a wider
// picture with black bars encoded into the frame. Measure symmetric bars
// on a visible frame, then keep the crop fixed through fades and cuts.
inline int MovieMatte(const Uint8 *pixels, int width, int height)
{
    auto visible = [&](int row) {
        const Uint8 *line = pixels + static_cast<size_t>(row) * width * 4;
        int bright = 0;
        for (int x = 0; x < width; x += SDL_max(1, width / 96)) {
            const Uint8 *p = line + x * 4;
            if ((p[0] > 20 || p[1] > 20 || p[2] > 20) && ++bright >= 3)
                return true;
        }
        return false;
    };
    const int limit = height / 4;
    int top = 0, bottom = 0;
    while (top < limit && !visible(top))
        ++top;
    while (bottom < limit && !visible(height - 1 - bottom))
        ++bottom;
    if (top == limit || bottom == limit || SDL_abs(top - bottom) > SDL_max(3, height / 100))
        return -1;
    return SDL_min(top, bottom);
}

// Crop the source, preserving the pixel aspect of the original file.
inline void MovieFillRect(SDL_GPUBlitRegion &source, float aspect, int matte, Uint32 width, Uint32 height)
{
    if (!width || !height || !source.w || !source.h)
        return;
    const float ratio = static_cast<float>(width) / height / aspect;
    const Uint32 h = source.h - 2 * SDL_clamp(matte, 0, static_cast<int>(source.h / 4));
    const Uint32 cropH = SDL_clamp(static_cast<Uint32>(source.h / ratio + 0.5f), 1u, h);
    const Uint32 cropW = SDL_clamp(static_cast<Uint32>(source.w * (static_cast<float>(h) / source.h) * ratio + 0.5f), 1u, source.w);
    source.x = (source.w - cropW) / 2;
    source.y = (source.h - cropH) / 2;
    source.w = cropW;
    source.h = cropH;
}

#endif
