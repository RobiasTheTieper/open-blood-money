#ifndef OPENBLOOD_SHADERS_CLIPDISTANCE_HLSLI
#define OPENBLOOD_SHADERS_CLIPDISTANCE_HLSLI

// A reflected view's clip plane (ClipPlane) as a hardware clip distance.
// tools/port/build_shaders.py compiles each program that writes one a second
// time with NO_CLIP_DISTANCE, as SPIR-V for Vulkan devices without
// shaderClipDistance (most Mali and many PowerVR phones): those clip the
// view with an oblique near plane instead (DrawListAddUniforms).
#ifdef NO_CLIP_DISTANCE
#define CLIP_DISTANCE_OUTPUT
#define WRITE_CLIP_DISTANCE(Output, Value)
#else
#define CLIP_DISTANCE_OUTPUT float Clip : SV_ClipDistance0;
#define WRITE_CLIP_DISTANCE(Output, Value) Output.Clip = (Value)
#endif

#endif
