# Render resolution, widescreen and texture filtering

## Render resolution

In **Settings → Display**, Native renders at the window resolution on desktop, with a minimum render height of 448 pixels. At 2× to 4× the game renders a larger picture and scales it down for smoother edges. Higher scales use more GPU time and memory. Android and iOS use native fullscreen resolution.

## Widescreen

Resize the window or choose a fullscreen resolution to change the shape of the picture. A wide window keeps the height of the 4:3 view and shows more scenery at the sides. The HUD moves its corner elements toward the edges. Crosshairs, subtitles and menu art stay centred. Some menu backgrounds end at the edges of the original picture.

### Scopes and binoculars

The sniper scope stays round. Binoculars mask the sides of the view and hide the HUD when PC tuning is enabled.

## Anisotropic filtering

Increase **Texture filtering** to keep surfaces sharp when viewed at a shallow angle, particularly floors and roads. Off preserves the original sampler behavior. Mipmaps reduce shimmer in the distance and are enabled by default.

[Display and projection](../development/port/display.md) describes the target sizes, camera math and comparisons with the original releases.
