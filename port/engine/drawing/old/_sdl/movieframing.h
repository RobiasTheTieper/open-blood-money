#ifndef OPENBLOOD_MOVIEFRAMING_H
#define OPENBLOOD_MOVIEFRAMING_H

#include <SDL3/SDL.h>

struct SMovieBorders {
    int top, bottom;
};

// Original 720p streams in the Xbox disc image. Some start with a fade
// or have asymmetric borders, so measuring the first bright frame is late.
inline SMovieBorders XboxMovieBorders(const char *name)
{
    if (!SDL_strcasecmp(name, "Outro.wmv"))
        return { 86, 115 };
    if (!SDL_strcasecmp(name, "Trailer.wmv"))
        return { 113, 114 };
    if (!SDL_strcasecmp(name, "Intro_bi.wmv"))
        return { 40, 40 };
    if (SDL_tolower(name[0]) == 'm' && SDL_isdigit(name[1]) && SDL_isdigit(name[2]) && name[3] == '_')
        return { 88, 88 };
    return {};
}

// The PC version's Bink files, measured over each whole movie.
inline SMovieBorders PcMovieBorders(const char *name)
{
    if (!SDL_strcasecmp(name, "Outro.bik"))
        return { 129, 147 };
    if (!SDL_strcasecmp(name, "Trailer.bik"))
        return { 101, 101 };
    if (!SDL_strcasecmp(name, "Intro_bi.bik"))
        return { 108, 108 };
    const char *extension = SDL_strrchr(name, '.');
    if (SDL_tolower(name[0]) == 'm' && SDL_isdigit(name[1]) && SDL_isdigit(name[2]) && name[3] == '_' && extension && !SDL_strcasecmp(extension, ".bik"))
        return { 129, 130 };
    return {};
}

// The bars of a file as the games shipped it. A replacement has another size,
// and its bars are measured (MovieMatte).
inline SMovieBorders ShippedMovieBorders(const char *name, bool xbox, int width, int height)
{
    if (xbox)
        return width == 1280 && height == 720 ? XboxMovieBorders(name) : SMovieBorders{};
    int shippedWidth = 800, shippedHeight = 600;
    if (!SDL_strcasecmp(name, "Trailer.bik")) {
        shippedWidth = 720;
        shippedHeight = 480;
    } else if (!SDL_strcasecmp(name, "Intro_bi.bik")) {
        shippedWidth = 768;
        shippedHeight = 576;
    }
    return width == shippedWidth && height == shippedHeight ? PcMovieBorders(name) : SMovieBorders{};
}

// Many of the original 4:3 Bink and 16:9 Xbox files contain a wider
// picture with black bars encoded into the frame. Measure symmetric bars
// on a visible frame, then keep the crop fixed through fades and cuts. The
// games' own files are listed above: a movie that fades in would show its bars
// until that frame.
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
inline void MovieFillRect(SDL_GPUBlitRegion &source, float aspect, SMovieBorders borders, Uint32 width, Uint32 height)
{
    if (!width || !height || !source.w || !source.h)
        return;
    const float ratio = static_cast<float>(width) / height / aspect;
    const int limit = static_cast<int>(source.h / 4);
    const Uint32 top = SDL_clamp(borders.top, 0, limit);
    const Uint32 h = source.h - top - SDL_clamp(borders.bottom, 0, limit);
    const Uint32 cropH = SDL_clamp(static_cast<Uint32>(source.h / ratio + 0.5f), 1u, h);
    const Uint32 cropW = SDL_clamp(static_cast<Uint32>(source.w * (static_cast<float>(h) / source.h) * ratio + 0.5f), 1u, source.w);
    source.x = (source.w - cropW) / 2;
    source.y = top + (h - cropH) / 2;
    source.w = cropW;
    source.h = cropH;
}

#endif
