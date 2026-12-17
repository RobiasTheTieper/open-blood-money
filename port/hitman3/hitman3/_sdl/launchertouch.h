#pragma once

#include <SDL3/SDL.h>

namespace LauncherUI {

// Only the primary touch (SDL's touch mouse) owns a launcher list. Delay
// the press until release so starting a scroll cannot toggle or edit a row.
struct SListTouch {
    enum Gesture {
        Idle,
        Pending,
        Scroll,
        Horizontal,
    };
    SDL_FRect bounds;
    SDL_FPoint start;
    SDL_FPoint last;
    float threshold;
    float scroll;
    Gesture gesture;
    bool released;

    bool Handle(const SDL_Event &event)
    {
        if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST || event.type == SDL_EVENT_FINGER_CANCELED ||
            event.type == SDL_EVENT_WINDOW_SAFE_AREA_CHANGED || event.type == SDL_EVENT_WINDOW_RESIZED) {
            *this = {};
            return false;
        }
        const bool motion = event.type == SDL_EVENT_MOUSE_MOTION;
        const bool down = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        if (motion) {
            if (event.motion.which != SDL_TOUCH_MOUSEID)
                return false;
        } else if ((!down && event.type != SDL_EVENT_MOUSE_BUTTON_UP) || event.button.which != SDL_TOUCH_MOUSEID ||
            event.button.button != SDL_BUTTON_LEFT) {
            return false;
        }
        const SDL_FPoint point = motion ? SDL_FPoint{ event.motion.x, event.motion.y } : SDL_FPoint{ event.button.x, event.button.y };
        if (down) {
            if (!SDL_PointInRectFloat(&point, &bounds) || bounds.h <= 0.0f)
                return false;
            start = last = point;
            gesture = Pending;
            released = false;
            return true;
        }
        if (gesture == Idle || released)
            return false;
        if (gesture == Pending) {
            const float dx = SDL_fabsf(point.x - start.x);
            const float dy = SDL_fabsf(point.y - start.y);
            if (SDL_max(dx, dy) >= threshold)
                gesture = dy >= dx ? Scroll : Horizontal;
        }
        if (gesture == Scroll)
            scroll += last.y - point.y;
        if (gesture != Pending)
            last = point;
        released = !motion;
        return true;
    }

    bool Tapped() const
    {
        return released && gesture == Pending;
    }

    void EndFrame()
    {
        scroll = 0.0f;
        if (released || bounds.h <= 0.0f)
            gesture = Idle;
    }
};

} // namespace LauncherUI
