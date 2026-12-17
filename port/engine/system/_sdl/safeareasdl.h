#pragma once

#include <SDL3/SDL.h>

// SDL reports the safe area in window coordinates. Keep it in points for
// ImGui and touch, and intersect it with the picture after removing any bars.
inline SDL_FRect SafeContentRect(SDL_FRect bounds, SDL_FRect safe, bool centered = false)
{
    if (safe.w <= 0 || safe.h <= 0)
        return bounds;
    float left = SDL_max(0.0f, safe.x - bounds.x);
    float top = SDL_max(0.0f, safe.y - bounds.y);
    float right = SDL_max(0.0f, (bounds.x + bounds.w) - (safe.x + safe.w));
    float bottom = SDL_max(0.0f, (bounds.y + bounds.h) - (safe.y + safe.h));
    // HUD reticles and the game's menu cameras must stay on the optical axis.
    if (centered) {
        left = right = SDL_max(left, right);
        top = bottom = SDL_max(top, bottom);
    }
    if (left + right >= bounds.w || top + bottom >= bounds.h)
        return bounds;
    return { bounds.x + left, bounds.y + top, bounds.w - left - right, bounds.h - top - bottom };
}

inline SDL_FRect WindowSafeArea(SDL_Window *window)
{
    SDL_Rect safe;
    if (!window || !SDL_GetWindowSafeArea(window, &safe))
        return {};
    return { static_cast<float>(safe.x), static_cast<float>(safe.y), static_cast<float>(safe.w), static_cast<float>(safe.h) };
}
