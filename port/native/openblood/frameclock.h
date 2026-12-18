#ifndef OPENBLOOD_FRAME_CLOCK_H
#define OPENBLOOD_FRAME_CLOCK_H

// Scheduled scripts run at the start of each original gameplay frame,
// before any actor updates. Counters advance at its end.
bool ScriptFrameTick();
bool PS2FrameTick();
// Signed adjustment to FrameTime.secs for the current 30 Hz interval.
int GameplayBoundaryTicks();

// A weapon draw crosses two updates before its animation starts. Subtract
// the actual queue time from the original lead-in. Restored actions have
// no pending timestamp and a busy queue may already have used all of it.
inline float WeaponRevealDelay(int startTick, int currentTick)
{
    const int lead = 2 * 1024 / 30;
    if (startTick < 0 || currentTick < startTick || currentTick - startTick >= lead)
        return 0.0f;
    return (lead - (currentTick - startTick)) / 1024.0f;
}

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
    bool grounded;

    PathClock() : pending(0.0f), step(0.0f), grounded(false) {}

    void Advance(float dt, bool visible, bool tick, bool initializeInactive = false)
    {
        // An inactive NPC still needs a first step to ground the tracker.
        // If a script then assigns a path, don't steer a second time in the
        // same interval. Coming on screen resumes per-render movement.
        if (grounded && !visible) {
            step = 0.0f;
            grounded = !tick;
            return;
        }
        grounded = initializeInactive && !tick;
        pending += dt;
        step = 0.0f;
        if (visible || initializeInactive || tick) {
            step = pending;
            pending = 0.0f;
        }
    }
};

#endif
