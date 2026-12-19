#ifndef OPENBLOOD_FRAME_CLOCK_H
#define OPENBLOOD_FRAME_CLOCK_H

// Scheduled scripts run at the start of each original gameplay frame,
// before any actor updates. Counters advance at its end.
bool ScriptFrameTick();
bool PS2FrameTick();
void BeginGameplayScene();
unsigned GameplaySceneFrame();
void HoldTimeScaleUntilBoundary(float scale);
void TimeScalePulse(float multiplier, float pulse, float retention);
float TimeScaleActiveSeconds();
// Signed adjustment to FrameTime.secs for the current 30 Hz interval.
int GameplayBoundaryTicks();
// Start of the current render step, corrected for any time already
// attributed to the next interval by the previous frame.
int GameplayStepStartTick();
// Start of the whole gameplay interval, including earlier render steps.
int GameplayIntervalStartTick();
// Time beyond the classic ThrowItem hold threshold on the bound device.
// Used once as the pad timer starts and again as the throw action starts.
float InputThrowLead(float gate);

// Suspicion and recovery share a countdown. Each inspection applies the
// duration of the gameplay step that expired it, as in the 30 Hz game.
inline float AdvanceDisguiseInspection(float &remaining, int elapsedTicks)
{
    if (elapsedTicks <= 0)
        return 0.0f;
    const float seconds = elapsedTicks / 1024.0f;
    remaining -= seconds;
    if (remaining > 0.0f)
        return 0.0f;
    remaining = 0.1f;
    return seconds / 0.1f;
}

// A newly activated body has no debt from earlier animation updates.
// Keep the exact scaled timestamp of its last solve so grabbing or
// releasing a body consumes the remainder of an interval exactly once.
struct RagdollClock {
    int tick;
    bool stepped;
    RagdollClock() : tick(-1), stepped(false) {}

    float Advance(int now, bool due)
    {
        stepped = false;
        if (!due)
            return 0.0f;
        const int previous = tick;
        tick = now;
        if (now <= previous)
            return 0.0f;
        stepped = true;
        const float dt = (now - previous) / 1024.0f;
        return dt < 0.1f ? dt : 0.1f;
    }
};

// Drawing and holstering cross two updates before playback starts. Subtract
// the actual queue time from the original lead-in. Restored actions have
// no pending timestamp and a busy queue may already have used all of it.
inline float WeaponQueueDelay(int startTick, int currentTick)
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

// The pick animation only works the lock during odd-numbered seconds.
// Count original attempts crossed by the gameplay clock, including the
// first at 1 s. Several short steps must share a roll, not average new ones.
inline int LockpickAttempts(int ticks)
{
    if (ticks < 1024)
        return 0;
    const int active = ticks % 2048 - 1024;
    // Round each deadline down to a clock tick (1/30 s starts at
    // tick 34, not 35), just as FrameTime does at the reference rate.
    const int completed = (ticks / 2048) * 30;
    return active < 0 ? completed : completed + 1 + (active * 30 + 29) / 1024;
}

// A one-shot showed its last pose for one 30 Hz update. Count that time
// in game ticks, crediting any part of the step beyond the end marker.
inline unsigned char FinalPoseTicks(float overshootSeconds)
{
    const int duration = 1024 / 30;
    if (overshootSeconds <= 0.0f)
        return duration;
    if (overshootSeconds >= duration / 1024.0f)
        return 0;
    return static_cast<unsigned char>(duration - static_cast<int>(overshootSeconds * 1024.0f + 0.5f));
}

inline bool HoldFinalPose(unsigned char &remaining, float dt)
{
    if (dt > 0.0f) {
        const int ticks = static_cast<int>(dt * 1024.0f + 0.5f);
        remaining = ticks >= remaining ? 0 : static_cast<unsigned char>(remaining - ticks);
    }
    return remaining != 0;
}

// Steering, collision and the actor following the path must use the
// same step. Keep partial time on the individual so a change in visibility
// neither drops a step nor counts time that the actor already used.
struct PathClock {
    float pending;
    float step;
    bool grounded;
    bool initialPath;
    bool queued;
    bool passingGroup;
    float steeringLead;
    float stopDistance;
    unsigned crowdFrame;

    PathClock() : pending(0.0f), step(0.0f), grounded(false), initialPath(false), passingGroup(false), crowdFrame(0) { LeaveQueue(); }

    // The crowd checks contact at the end of each gameplay interval.
    // Keep that decision across the renders up to the next check.
    bool InCrowd(unsigned frame) const
    {
        return crowdFrame != 0 && frame - crowdFrame <= 1;
    }

    void LeaveQueue(bool keepLead = false)
    {
        queued = false;
        if (!keepLead)
            steeringLead = 0.0f;
        stopDistance = -1.0f;
    }

    void ChangeTarget(bool running = false)
    {
        // Taking control can republish the path immediately after grounding.
        // A runner can also switch legs midway through a planned stop.
        // Never charge the navigation point twice for that time.
        LeaveQueue(initialPath || running);
    }

    // Measure the time between steering deadlines. At the end of an
    // interval Advance has already put any excess in pending.
    float SteeringStep(int boundaryTicks)
    {
        const float lead = boundaryTicks / 1024.0f;
        const float elapsed = step + lead - steeringLead;
        steeringLead = lead;
        return elapsed;
    }

    void Advance(float dt, bool visible, bool tick, bool initializeInactive = false, float overrun = 0.0f)
    {
        // A render frame can straddle the end of an off-screen update.
        // Save the part beyond the boundary for the next movement step.
        // The boundary is in whole ticks and can round past the step.
        const float carry = tick && overrun > 0.0f ? (overrun < dt ? overrun : dt) : 0.0f;
        // An inactive NPC still needs a first step to ground the tracker.
        // If a script then assigns a path, don't steer a second time in the
        // same interval. Even a camera change during startup must not
        // clear the actor's initial speed before its first path update.
        if (grounded) {
            step = 0.0f;
            pending = carry;
            grounded = !tick;
            return;
        }
        grounded = initializeInactive && !tick;
        pending += dt;
        step = 0.0f;
        if (visible || initializeInactive || tick) {
            step = pending - carry;
            pending = carry;
        }
    }
};

#endif
