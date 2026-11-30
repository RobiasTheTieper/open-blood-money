# Frame rate

The port starts at **Match display**. Choose a fixed limit (30, 60, 120, 144, or 240 fps) on the Display tab.

Higher limits make camera movement smoother and use more CPU and GPU time. The port adjusts input, animation and physics for elapsed time. Ragdolls and cloth can update less often than the picture. Full mission playthroughs at high frame rates have limited test coverage.

## Presentation

With vertical sync on, the display's refresh caps the rate: 144 fps on a 60 Hz display runs at 60, and a late frame waits a whole refresh. `Match display` paces to the refresh rate, which keeps the limiter and the display in step. Turning vertical sync off lets a rate above the refresh rate run, with tearing. Ragdolls and cloth are simulated in steps (up to 40 a second each, 50 for cloth with PC physics), so above those rates their motion is shown in steps.

[Frame timing](../development/port/frame-timing.md) explains the simulation steps and the measurements at 30 and 144 fps.
