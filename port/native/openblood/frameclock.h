#ifndef OPENBLOOD_FRAME_CLOCK_H
#define OPENBLOOD_FRAME_CLOCK_H

// Scheduled scripts run at the start of each original gameplay frame,
// before any actor updates. Counters advance at its end.
bool ScriptFrameTick();
bool PS2FrameTick();

// FrameTime has 1/1024 s precision. A 100 ms aim can span 102 or 103
// ticks depending on when it starts. Allow the fractional tick at the end,
// but never complete a positive interval on the frame that started it.
inline bool FrameDeadlineReached(float elapsed, float duration)
{
    return elapsed >= duration || (elapsed > 0.0f && duration - elapsed < 1.0f / 1024.0f);
}

// Steering, collision and the actor following the path must use the
// same step. Keep partial time on the individual so a change in visibility
// neither drops a step nor counts time that the actor already used.
struct PathClock {
    float pending;
    float step;

    PathClock() : pending(0.0f), step(0.0f) {}

    void Advance(float dt, bool visible, bool tick)
    {
        pending += dt;
        step = 0.0f;
        if (visible || tick) {
            step = pending;
            pending = 0.0f;
        }
    }
};

#endif
