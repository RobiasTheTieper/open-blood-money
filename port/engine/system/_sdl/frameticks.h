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

#endif
