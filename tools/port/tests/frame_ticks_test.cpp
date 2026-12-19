#include "engine/system/_sdl/frameticks.h"
#include "openblood/elevatortiming.h"
#include "openblood/frameclock.h"
#include "openblood/framedelta.h"
#include <stdio.h>
#include <stdlib.h>

static bool CheckCoefficients(const float *seconds, int count, float frames)
{
    float velocity = 1.0f;
    float amplitude = 0.0f;
    float pulse = 1.0f;
    float integral = 0.0f;
    unsigned turns = 0;
    unsigned short phase = 0;
    for (int i = 0; i < count; ++i) {
        const float step = seconds[i] * 30.0f;
        velocity *= FrameDecay(0.99f, step);
        amplitude += (1.0f - amplitude) * FrameBlend(0.1f, step);
        integral += pulse * step * FrameDecayMean(0.9f, step);
        pulse *= FrameDecay(0.9f, step);
        turns += AdvanceFramePhase(phase, step);
    }
    return fabsf(velocity - powf(0.99f, frames)) < 2e-5f
        && fabsf(amplitude - (1.0f - powf(0.9f, frames))) < 2e-5f
        && fabsf(integral - (1.0f - powf(0.9f, frames)) / 0.1f) < 5e-5f
        && fabsf(turns + phase / 65536.0f - frames) <= count / 131072.0f;
}

static bool CheckElevatorRide(int rate)
{
    // A 673-unit trip at speed 2, with a 40-unit approach and a moving
    // hatch climb starting at one second. Integrate quantized game time.
    int previous = 0;
    int paused = 0;
    float position = 0.0f;
    for (int frame = 1; frame <= 5 * rate; ++frame) {
        const int now = frame * 1024 / rate;
        const int ticks = now - previous;
        if (previous >= 1024 && !ElevatorHatchReady(1024, previous)) {
            paused += ticks;
            previous = now;
            continue;
        }
        const ElevatorStep step = AdvanceElevator(673 - position, 40, 2, ticks / 1024.0f);
        position += step.distance;
        const float time = (now - paused) / 1024.0f;
        const float expected = time <= 3.165f ? 200 * time : 633 + 60 * (time - 3.165f);
        if (step.arrived)
            return position == 673 && 673 - expected < 60.0f / 1024 && expected - 673 <= 60 * ticks / 1024.0f
                && paused >= 68 && paused < 68 + (1024 + rate - 1) / rate;
        if (fabsf(position - expected) > 0.001f)
            return false;
        previous = now;
    }
    return false;
}

static bool CheckTimeScale(const float *seconds, int count)
{
    TimeScaleStep scale;
    scale.heldScale = 1.0f;
    scale.remaining = 1.0f / 30;
    float boost = 0.1f;
    float elapsed = 0.0f;
    float boundaryScale;
    for (int i = 0; i < count; ++i) {
        scale.pulseScale = 0.2f + boost;
        scale.pulse = boost;
        scale.retention = 0.9f;
        elapsed += scale.Advance(seconds[i], scale.pulseScale, 0.5f, boundaryScale);
        boost *= FrameDecay(0.9f, scale.activeSeconds * 30);
    }
    // One normal frame, then two slow frames, all at half mod speed.
    const float expected = (1.0f + 0.3f + 0.29f) * 0.5f / 30;
    if (fabsf(elapsed - expected) > 1e-6f || fabsf(boost - 0.081f) > 1e-6f)
        return false;
    scale.pulse = boost;
    // A changed multiplier supersedes the pulse on the next step.
    return scale.Advance(0.01f, 1.0f, 1.0f, boundaryScale) == 0.01f
        && boundaryScale == 1.0f && scale.pulse == 0.0f;
}

static bool CheckDisguiseInspection(int rate)
{
    GameplayCadence cadence;
    FrameTicks clock, reference;
    int now = 0, offset = 0;
    float remaining = 0.0f, countdown30 = 0.0f;
    if (AdvanceDisguiseInspection(remaining, 0) != 0.0f || remaining != 0.0f)
        return false;
    for (int frame = 0; frame < 60 * rate; ++frame) {
        const int start = now + offset;
        cadence.Advance(1.0f / rate, rate == 30);
        now += clock.Advance(1.0f / rate);
        offset = clock.Offset(cadence.BoundaryOffset());
        if (!cadence.startsFrame)
            continue;

        // The original check consumes the whole frame that expired its
        // timer. In the 1024 Hz clock, three frames can be 102 or 103
        // ticks, so the exact sequence of inspections matters too.
        const float dt30 = reference.Advance(1.0f / 30) / 1024.0f;
        countdown30 -= dt30;
        const float expected = countdown30 > 0.0f ? 0.0f : dt30 / 0.1f;
        if (countdown30 <= 0.0f)
            countdown30 = 0.1f;
        const float applied = AdvanceDisguiseInspection(remaining, now + offset - start);
        if (applied != expected || remaining != countdown30) {
            fprintf(stderr, "Disguise inspection drift at %d Hz, frame %d\n", rate, frame);
            return false;
        }
    }
    return true;
}

int main()
{
    // At 120 Hz the old linear multiplier left 0.8^4 of the kick,
    // preventing the next shot from retriggering it at the 0.3 threshold.
    float kick = 1.0f;
    float clip = 1.0f;
    for (int i = 0; i < 4; ++i) {
        kick = AdvanceRecoil(kick, 0, 1.0f / 120);
        clip = AdvanceRecoil(clip, 6, 1.0f / 120);
    }
    if (fabsf(kick - 0.2f) > 1e-6f || AdvanceRecoil(kick, 0, 0) != kick
        || AdvanceRecoil(kick, 0, 1.0f / 30) != 0.0f
        || fabsf(clip - AdvanceRecoil(1, 6, 1.0f / 30)) > 1e-6f
        || AdvanceRecoil(clip, 6, 0.25f) != 0.0f
        || AdvanceRecoil(1, 1, 1.0f / 30) != 0.2f)
        return 1;

    // The final player pose lasts 34 game ticks even if the animation
    // ends partway through a frame. A pause must not consume the hold.
    unsigned char pose = FinalPoseTicks(-0.5f / 1024);
    if (pose != 34 || !HoldFinalPose(pose, 8.0f / 1024)
        || !HoldFinalPose(pose, 0) || pose != 26
        || !HoldFinalPose(pose, 9.0f / 1024) || HoldFinalPose(pose, 17.0f / 1024)
        || pose != 0 || FinalPoseTicks(0.1f) != 0)
        return 1;
    pose = FinalPoseTicks(13.0f / 1024);
    if (pose != 21 || HoldFinalPose(pose, 0.1f) || pose != 0)
        return 1;

    // At speed 2, spend 25 ms cruising for 5 units, then 25 ms
    // approaching for 1.5 units. A long step can cross both boundaries.
    const ElevatorStep crossing = AdvanceElevator(45, 40, 2, 0.05f);
    const ElevatorStep arrival = AdvanceElevator(45, 40, 2, 0.8f);
    if (crossing.distance != 6.5f || !crossing.slowing || crossing.arrived
        || arrival.distance != 45 || !arrival.arrived
        || !AdvanceElevator(1.017578125f, 40, 1, 34.0f / 1024).arrived
        || AdvanceElevator(1.03f, 40, 1, 34.0f / 1024).arrived
        || AdvanceElevator(4, 0, 2, 0.1f).distance != 4
        || AdvanceElevator(45, 40, 2, 0).distance != 0
        || ElevatorHatchReady(-1, 200) || ElevatorHatchReady(100, 167)
        || !ElevatorHatchReady(100, 168))
        return 1;

    // Pausing, resetting and crossing one tick on an uneven frame.
    // A long step must expire a full byte countdown without wrapping.
    if (ElevatorTimerTicks(7, 7) != 0 || ElevatorTimerTicks(17, 0) != 0
        || ElevatorTimerTicks(3, 7) != 0 || ElevatorTimerTicks(7, 9) != 1
        || ElevatorTimerTicks(9, 24) != 2 || ElevatorTimerTicks(0, 2048) != 256)
        return 1;

    // Both the input frame and dispatch frame count toward the weapon action.
    // 8 + 26 ticks leaves the same delay as 17 + 17.
    if (WeaponQueueDelay(100, 100 + 8 + 26) != 34.0f / 1024
        || WeaponQueueDelay(100, 100 + 17 + 17) != 34.0f / 1024
        || WeaponQueueDelay(100, 117) != 51.0f / 1024
        || WeaponQueueDelay(100, 168) != 0 || WeaponQueueDelay(100, 300) != 0
        || WeaponQueueDelay(-1, 0) != 0 || WeaponQueueDelay(100, 0) != 0)
        return 1;

    if (FrameDecay(0.99f, 1) != 0.99f || FrameBlend(0.1f, 1) != 0.1f
        || FrameDecay(0.99f, 0) != 1.0f || FrameBlend(0.1f, 0) != 0.0f)
        return 1;
    const float uneven[] = {1.0f / 120, 1.0f / 40, 0.0f, 1.0f / 15};
    const float crossingSteps[] = {0.01f, 0.06f, 0.03f};
    const float stall[] = {0.1f};
    if (!CheckCoefficients(uneven, 4, 3.0f) || !CheckTimeScale(uneven, 4)
        || !CheckTimeScale(crossingSteps, 3) || !CheckTimeScale(stall, 1))
        return 1;

    const int rates[] = { 30, 43, 44, 45, 50, 59, 60, 75, 90, 120, 144, 165, 240 };
    for (int rate : rates) {
        if (!CheckDisguiseInspection(rate))
            return 1;
        if (!CheckElevatorRide(rate)) {
            fprintf(stderr, "Elevator ride drifted at %d Hz\n", rate);
            return 1;
        }
        float seconds[240];
        for (int i = 0; i < rate; ++i)
            seconds[i] = 1.0f / rate;
        if (!CheckCoefficients(seconds, rate, 30.0f)) {
            fprintf(stderr, "Frame coefficients drifted at %d Hz\n", rate);
            return 1;
        }
        FrameTicks clock;
        int elapsed = 0;
        int elevator = 0;
        for (int frame = 1; frame <= 60 * rate; ++frame) {
            const int previous = elapsed;
            elapsed += clock.Advance(1.0f / rate);
            elevator += ElevatorTimerTicks(previous, elapsed);
            if (elevator != elapsed / 8) {
                fprintf(stderr, "%d Hz, frame %d: elevator countdown drifted\n", rate, frame);
                return 1;
            }
            int expected = frame * 1024 / rate;
            if (elapsed < expected - 1 || elapsed > expected + 1) {
                fprintf(stderr, "%d Hz, frame %d: got %d ticks, expected %d\n",
                    rate, frame, elapsed, expected);
                return 1;
            }
        }
    }

    // A free body gets grabbed midway through an interval, then released.
    // The first direct step consumes pending time and the next free step
    // uses only what remains. A long stall is capped once.
    RagdollClock body;
    body.tick = 2048;
    if (body.Advance(2082, false) != 0 || body.tick != 2048
        || body.Advance(2065, true) != 17.0f / 1024
        || body.Advance(2065, true) != 0
        || body.Advance(2082, true) != 17.0f / 1024
        || body.Advance(2600, true) != 0.1f
        || body.Advance(2601, true) != 1.0f / 1024)
        return 1;

    for (int rate : rates) {
        RagdollClock fall;
        fall.tick = 0;
        float simulated = 0;
        GameplayCadence cadence;
        FrameTicks clock;
        int elapsed = 0;
        int scheduled = 0;
        int ticks = 0;
        bool start = true;
        for (int frame = 0; frame < 60 * rate; ++frame) {
            cadence.Advance(1.0f / rate, rate == 30);
            elapsed += clock.Advance(1.0f / rate);
            const int boundary = elapsed + clock.Offset(cadence.BoundaryOffset());
            const float dt = fall.Advance(boundary, cadence.endsFrame);
            simulated += dt;
            if (fall.stepped != cadence.endsFrame
                || (cadence.endsFrame && (dt < 33.0f / 1024 || dt > 35.0f / 1024))
                || (!cadence.endsFrame && dt != 0)) {
                fprintf(stderr, "Ragdoll step changed at %d Hz, frame %d\n", rate, frame);
                return 1;
            }
            if (cadence.startsFrame)
                scheduled = boundary;
            ticks += cadence.endsFrame;
            if (cadence.sceneFrame != static_cast<unsigned>(ticks > 4 ? ticks - 3 : 1)) {
                fprintf(stderr, "Scene cadence changed at %d Hz, interval %d\n", rate, ticks);
                return 1;
            }
            if (ticks >= 4)
                cadence.BeginScene();
            if (cadence.endsFrame && (abs(boundary - scheduled) > 1
                    || abs(boundary - ticks * 1024 / 30) > 1)) {
                fprintf(stderr, "%d Hz, interval %d: scheduled %d, vision %d\n",
                    rate, ticks, scheduled, boundary);
                return 1;
            }
            if (cadence.startsFrame != start || ticks != (frame + 1) * 30 / rate) {
                fprintf(stderr, "Bad gameplay interval at %d Hz, frame %d\n", rate, frame);
                return 1;
            }
            start = cadence.endsFrame;
        }
        if (ticks != 1800 || fabsf(simulated - 60) > 1.0f / 1024)
            return 1;
    }
    GameplayCadence cadence;
    cadence.Advance(0.010f, false);
    cadence.Advance(0.025f, false);
    if (cadence.startsFrame || !cadence.endsFrame)
        return 1;
    cadence.Advance(0.100f, false);
    if (!cadence.startsFrame || !cadence.endsFrame)
        return 1;
    cadence.Advance(0.010f, false);
    if (!cadence.startsFrame || cadence.endsFrame)
        return 1;
    cadence.Advance(0.028f, true);
    if (!cadence.startsFrame || !cadence.endsFrame || cadence.BoundaryOffset() != 0.0)
        return 1;

    // Two uneven frames at half speed still refer to the same scaled tick.
    FrameTicks scaled;
    cadence.Advance(0.020f, false);
    int current = scaled.Advance(0.010f);
    if (current + scaled.Offset(0.5 * cadence.BoundaryOffset()) != 17)
        return 1;
    cadence.Advance(0.016f, false);
    current += scaled.Advance(0.008f);
    if (current + scaled.Offset(0.5 * cadence.BoundaryOffset()) != 17
        || scaled.Offset(0.0) != 0)
        return 1;

    // A guard can appear in the middle of a group and leave again.
    PathClock path;
    path.Advance(8, false, false);
    if (path.step != 0)
        return 1;
    path.Advance(9, true, false);
    if (path.step != 17)
        return 1;
    path.Advance(8, true, false);
    if (path.step != 8)
        return 1;
    path.Advance(9, false, true);
    if (path.step != 9 || path.pending != 0)
        return 1;
    for (int i = 1; i <= 4; ++i) {
        path.Advance(8, false, i == 4);
        if (path.step != (i == 4 ? 32 : 0))
            return 1;
    }

    // At 44 Hz, two renders can span 46 ticks of a 34-tick interval.
    // Retain the excess even if the actor comes on screen next frame.
    path.Advance(23, false, false);
    path.Advance(23, false, true, false, 12);
    if (path.step != 34 || path.pending != 12)
        return 1;
    path.Advance(23, true, false);
    if (path.step != 35 || path.pending != 0)
        return 1;
    path.Advance(8, false, true, false, 9);
    if (path.step != 0 || path.pending != 8)
        return 1;

    // The navigation point advances once, but collision and walking
    // consume all four render steps.
    PathClock queue;
    queue.queued = true;
    const int steps[] = {8, 9, 8, 9};
    int lead = 34;
    for (int i = 0; i < 4; ++i) {
        lead -= steps[i];
        queue.Advance(steps[i] / 1024.0f, true, i == 3);
        if (queue.SteeringStep(lead) * 1024 != (i == 0 ? 34 : 0) || queue.step * 1024 != steps[i])
            return 1;
    }
    queue.Advance(23.0f / 1024, true, false);
    if (queue.SteeringStep(11) * 1024 != 34)
        return 1;
    queue.Advance(23.0f / 1024, true, true, false, 12.0f / 1024);
    if (queue.SteeringStep(0) != 0 || queue.step * 1024 != 11)
        return 1;
    queue.Advance(23.0f / 1024, true, true, false, 1.0f / 1024);
    if (queue.SteeringStep(0) * 1024 != 34 || queue.step * 1024 != 34 || queue.pending * 1024 != 1)
        return 1;
    queue.Advance(23.0f / 1024, true, false);
    if (queue.SteeringStep(10) * 1024 != 34)
        return 1;
    queue.stopDistance = 62.98f;
    queue.LeaveQueue();
    if (queue.queued || queue.steeringLead != 0 || queue.stopDistance >= 0.0f)
        return 1;

    PathClock initial;
    initial.initialPath = true;
    initial.Advance(8.0f / 1024, true, false);
    if (initial.SteeringStep(26) * 1024 != 34)
        return 1;
    initial.ChangeTarget();
    initial.ChangeTarget();
    initial.Advance(26.0f / 1024, false, true);
    if (initial.SteeringStep(0) != 0 || initial.step * 1024 != 26)
        return 1;

    PathClock runner;
    if (runner.InCrowd(1))
        return 1;
    runner.crowdFrame = 12;
    if (!runner.InCrowd(12) || !runner.InCrowd(13) || runner.InCrowd(14) || runner.InCrowd(1))
        return 1;
    runner.Advance(9.0f / 1024, true, false);
    if (runner.SteeringStep(25) * 1024 != 34)
        return 1;
    runner.ChangeTarget(true);
    runner.Advance(8.0f / 1024, true, false);
    if (runner.SteeringStep(17) != 0 || runner.step * 1024 != 8)
        return 1;
    runner.Advance(17.0f / 1024, true, true);
    if (runner.SteeringStep(0) != 0 || runner.step * 1024 != 17)
        return 1;

    PathClock spawn;
    spawn.Advance(8, false, false, true);
    if (spawn.step != 8)
        return 1;
    spawn.Advance(9, false, false);
    spawn.Advance(17, false, true);
    if (spawn.step != 0)
        return 1;
    spawn.Advance(34, false, true);
    if (spawn.step != 34)
        return 1;
    spawn.Advance(8, false, false, true);
    spawn.Advance(9, true, false);
    if (spawn.step != 0 || !spawn.grounded)
        return 1;
    spawn.Advance(17, true, true);
    if (spawn.step != 0 || spawn.grounded)
        return 1;
    spawn.Advance(8, true, false);
    if (spawn.step != 8 || spawn.pending != 0)
        return 1;
    // The grounded interval is spent, but time after its end is not.
    spawn.Advance(23, false, false, true);
    spawn.Advance(23, false, true, false, 12);
    if (spawn.step != 0 || spawn.pending != 12 || spawn.grounded)
        return 1;
    spawn.Advance(23, false, true, false, 1);
    if (spawn.step != 34 || spawn.pending != 1)
        return 1;

    if (!FrameDeadlineReached(0, 0) || FrameDeadlineReached(0, 0.0005f)
        || FrameDeadlineReached(101.0f / 1024, 0.1f)
        || !FrameDeadlineReached(102.0f / 1024, 0.1f)
        || !FrameDeadlineReached(103.0f / 1024, 0.1f)
        || FrameDeadlineReached(511.0f / 1024, 0.5f))
        return 1;

    // Fractional ticks survive pauses and changes in playback speed.
    FrameTicks clock;
    if (clock.Advance(0.75f / 1024) != 0 || clock.Advance(0) != 0 ||
        clock.Advance(0.25f / 1024) != 1)
        return 1;
    clock.Advance(0.75f / 1024);
    clock = FrameTicks();
    if (clock.Advance(0.25f / 1024) != 0)
        return 1;

    if (LockpickAttempts(-1) || LockpickAttempts(1023) ||
        LockpickAttempts(1024) != 1 || LockpickAttempts(1057) != 1 ||
        LockpickAttempts(1058) != 2 || LockpickAttempts(2047) != 30 ||
        LockpickAttempts(3071) != 30 || LockpickAttempts(3072) != 31)
        return 1;

    // Large throws keep the 30 fps velocity. Small items use the measured PC impulse.
    const float throw30 = ThrowForceAdjust(1.0f / 30.0f, true);
    if (fabsf(throw30 - 1.125f) > 1e-6f)
        return 1;
    const float testRates[] = { 30.0f, 44.0f, 60.0f, 120.0f, 144.0f, 240.0f };
    for (int i = 0; i < 6; ++i) {
        const float dt = 1.0f / testRates[i];
        // The small-item multiplier is 6.5 and ReleaseItem scales by 10.
        unsigned short phase = 512;
        int steps = 0;
        const int fps = static_cast<int>(testRates[i]);
        for (int frame = 1; frame <= fps; ++frame) {
            const int ticks = frame * 1024 / fps - (frame - 1) * 1024 / fps;
            steps += SmallThrowSteps(phase, ticks);
        }
        if (phase != 512 || steps != 144 || SmallThrowSteps(phase, 0) != 0 ||
            fabsf(65.0f * SmallThrowForceAdjust() * steps - 3120.0f) > 0.001f)
            return 1;
        const float vel = ThrowForceAdjust(dt, false) / dt;
        if (fabsf(vel - 33.75f) > 1e-4f)
            return 1;
    }

    // Continuous recoil integrates to the exact 30 fps kick per 1/30 s and overall.
    if (RecoilStepScale(1.0f) != 1.0f)
        return 1;
    for (int sub = 1; sub <= 8; ++sub) {
        const float f = 1.0f / sub;
        float val = 1.0f;
        float kick = 0.0f;
        for (int k = 0; k < sub; ++k) {
            kick += val * RecoilStepScale(f);
            val *= FrameDecay(0.5f, f);
        }
        if (fabsf(kick - 1.0f) > 1e-5f || fabsf(val - 0.5f) > 1e-5f)
            return 1;
    }

    // Ragdoll water drag retains 0.9^2 per 1/30 s across rates and substep counts.
    if (RagdollWaterRetention(1.0f / 30.0f, 2, true) != 0.9f)
        return 1;
    for (int subSteps = 2; subSteps <= 4; ++subSteps) {
        for (int mult = 1; mult <= 8; ++mult) {
            const float dt = 1.0f / (30.0f * mult);
            const float r = RagdollWaterRetention(dt, subSteps, false);
            const float perInterval = powf(r, static_cast<float>(mult * subSteps));
            if (fabsf(perInterval - 0.81f) > 1e-5f)
                return 1;
        }
    }

    // ScaledPS2Frames preserves exact 30 fps literal and scales rigid-body friction
    // and stealth vision blending evenly across subframes.
    if (ScaledPS2Frames(1.0f / 29.0f, true) != 1.0f || fabsf(ScaledPS2Frames(1.0f / 120.0f, false) - 0.25f) > 1e-6f)
        return 1;
    const float dt = 1.0f / 120;
    if (ContactFriction(0.5f, 8.0f, dt, 1500) != 0.5f || ContactFriction(0.5f, 0, 0, 1500) != 0)
        return 1;
    // The same contact at 90 units/s is a slide at both rates.
    const float slide4 = powf(1.0f - ContactFriction(0.5f, 90 * dt, dt, 1500), 4.0f);
    if (fabsf(ContactFriction(0.5f, 90 * dt, dt, 1500) -
              FrameBlend(ContactFriction(0.5f, 180 * dt, 2 * dt, 1500), 0.5f)) > 1e-5f)
        return 1;
    const float stealth4 = powf(1.0f - FrameBlend(0.1f, 0.25f), 4.0f);
    if (fabsf(slide4 - 0.5f) > 1e-5f || fabsf(stealth4 - 0.9f) > 1e-5f)
        return 1;
    return 0;
}
