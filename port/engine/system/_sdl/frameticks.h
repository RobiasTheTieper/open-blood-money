#ifndef OPENBLOOD_PORT_FRAME_TICKS_H
#define OPENBLOOD_PORT_FRAME_TICKS_H

#include <math.h>

// TIMETYPE stores whole 1/1024 s ticks. Converting each delta separately
// drops 0.533 ticks per frame at 120 Hz, or one second every 16 seconds.
class FrameTicks {
public:
    FrameTicks() : m_remainder(0.0) {}

    int Advance(float seconds)
    {
        const double ticks = m_remainder + static_cast<double>(seconds) * 1024.0;
        const int whole = static_cast<int>(ticks);
        m_remainder = ticks - whole;
        // A series of float deltas can land just below a whole tick,
        // e.g. 43 steps of 1/43 s. Match Offset's 100 ns tolerance so
        // the next timer starts at the boundary the scheduler observed.
        if (m_remainder >= 1.0 - 0.0001) {
            m_remainder = 0.0;
            return whole + 1;
        }
        return whole;
    }

    // Measure from the same fractional tick as Advance, without consuming it.
    // Floor negative offsets too. The tolerance is about 100 ns in clock ticks.
    int Offset(double seconds) const
    {
        if (seconds == 0.0)
            return 0;
        return static_cast<int>(floor(m_remainder + seconds * 1024.0 + 0.0001));
    }

private:
    double m_remainder;
};

// Group render frames into the original 30 Hz gameplay intervals. Scripts
// run on the first frame in a group and counters on the last. At 30 Hz
// both run every frame, even when the frame arrives a little early.
class GameplayCadence {
public:
    GameplayCadence() : startsFrame(true), endsFrame(true), sceneFrame(1), m_elapsed(0.0f), m_sceneStarted(false) {}

    // The original scene counter starts at one and stays there during
    // camera setup. Subsequent draws must not advance gameplay timers.
    void BeginScene() { m_sceneStarted = true; }

    void Advance(float seconds, bool originalRate)
    {
        AdvanceInterval(seconds, originalRate);
        if (m_sceneStarted && endsFrame)
            ++sceneFrame;
    }

    // The scheduler runs at the start of an interval, vision at its end.
    // Both need the timestamp of the same 30 Hz update. A render frame can
    // straddle the boundary, in which case we have already passed it.
    double BoundaryOffset() const
    {
        return endsFrame ? -m_elapsed : 1.0 / 30.0 - m_elapsed;
    }

    bool startsFrame;
    bool endsFrame;
    unsigned sceneFrame;

private:
    void AdvanceInterval(float seconds, bool originalRate)
    {
        startsFrame = endsFrame || originalRate;
        if (originalRate) {
            endsFrame = true;
            m_elapsed = 0.0f;
            return;
        }
        // A whole second at e.g. 44 or 144 Hz can sum to just under 30
        // intervals. Snap float input roundoff at shared boundaries so the
        // last update isn't delayed until the following render frame.
        const double interval = 1.0 / 30.0;
        const double tolerance = 1e-7;
        m_elapsed += seconds;
        endsFrame = m_elapsed >= interval - tolerance;
        if (endsFrame) {
            m_elapsed -= interval;
            // Do not catch up missed updates in a burst after a stall.
            if (m_elapsed < tolerance || m_elapsed >= interval - tolerance)
                m_elapsed = 0.0f;
        }
    }

    double m_elapsed;
    bool m_sceneStarted;
};

#endif
