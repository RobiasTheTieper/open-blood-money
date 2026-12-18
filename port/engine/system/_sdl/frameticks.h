#ifndef OPENBLOOD_PORT_FRAME_TICKS_H
#define OPENBLOOD_PORT_FRAME_TICKS_H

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
        return whole;
    }

private:
    double m_remainder;
};

// Group render frames into the original 30 Hz gameplay intervals. Scripts
// run on the first frame in a group and counters on the last. At 30 Hz
// both run every frame, even when the frame arrives a little early.
class GameplayCadence {
public:
    GameplayCadence() : startsFrame(true), endsFrame(true), m_elapsed(0.0f) {}

    void Advance(float seconds, bool originalRate)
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

    bool startsFrame;
    bool endsFrame;

private:
    double m_elapsed;
};

#endif
