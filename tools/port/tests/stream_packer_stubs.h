#ifndef OPENBLOOD_TOOLS_PORT_TESTS_STREAM_PACKER_STUBS_H
#define OPENBLOOD_TOOLS_PORT_TESTS_STREAM_PACKER_STUBS_H

// What streampacker.cpp and zmath.cpp need from the rest of the engine. Only
// qpul (zmath.cpp) and DePackVector run; the other math functions zmath.cpp
// references are never called here.

#include "engine/zstdlib/zmath.h"
#include <stdio.h>
#include <stdlib.h>

unsigned char g_Scratchpad[SCRATCHPAD_SIZE];
class ZSysInterface;
ZSysInterface *g_pSysInterface;

static void Unused(const char *pszName) {
    fprintf(stderr, "unexpected call to %s\n", pszName);
    abort();
}
float vlen(const float *) {
    Unused("vlen");
    return 0;
}
float vlen2(const float *) {
    Unused("vlen2");
    return 0;
}
float fast_atanf(float) {
    Unused("fast_atanf");
    return 0;
}
void vscalar(float *, const float *, const V1) { Unused("vscalar"); }
void vneg(float *, const float *) { Unused("vneg"); }
float vnorm(float *) {
    Unused("vnorm");
    return 0;
}
float vnorm(float *, const float *) {
    Unused("vnorm");
    return 0;
}
void vcross(float *, const float *, const float *) { Unused("vcross"); }
void mcpy(float *, const float *) { Unused("mcpy"); }
void vmmul(float *, const float *, const float *) { Unused("vmmul"); }
void vmtmul(float *, const float *, const float *) { Unused("vmtmul"); }
void mmtmul(float *, const float *, const float *) { Unused("mmtmul"); }
void vmmul(float *, const float *) { Unused("vmmul"); }
void mmtmul(float *, const float *) { Unused("mmtmul"); }
void vmtmul(float *, const float *) { Unused("vmtmul"); }

#endif
