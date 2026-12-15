#ifndef OPENBLOOD_INCLUDE_ENGINE_SYSTEM_PS2_MMI_H
#define OPENBLOOD_INCLUDE_ENGINE_SYSTEM_PS2_MMI_H

#include "openblood/engine_types.h"

typedef __uint128_t uint128;

inline uint128 ZPor(uint128 a, uint128 b) {
    uint128 res;
    __asm__("por %0, %1, %2" : "=r"(res) : "r"(a), "r"(b));
    return res;
}

inline uint128 ZPxor(uint128 a, uint128 b) {
    uint128 res;
    __asm__("pxor %0, %1, %2" : "=r"(res) : "r"(a), "r"(b));
    return res;
}

inline uint128 ZPceqh(uint128 a, uint128 b) {
    uint128 res;
    __asm__("pceqh %0, %1, %2" : "=r"(res) : "r"(a), "r"(b));
    return res;
}

inline uint128 ZPpacb(uint128 a, uint128 b) {
    uint128 res;
    __asm__("ppacb %0, %1, %2" : "=r"(res) : "r"(a), "r"(b));
    return res;
}

inline uint64 ZPcpyud(uint128 a) {
    uint64 res;
    __asm__("pcpyud %0, %1, $0" : "=r"(res) : "r"(a));
    return res;
}

inline uint128 ZPcpyld(uint64 a, uint64 b) {
    uint128 res;
    __asm__("pcpyld %0, %1, %2" : "=r"(res) : "r"(a), "r"(b));
    return res;
}

inline void ZMovz(int64 &dst, int64 value, uint64 tst) {
    __asm__("movz %0, %1, %2" : "+r"(dst) : "r"(value), "r"(tst));
}

inline void ZMovz(uint64 &dst, uint64 value, uint64 tst) {
    __asm__("movz %0, %1, %2" : "+r"(dst) : "r"(value), "r"(tst));
}

inline void ZPrefetchPointer(const void *ptr) {
    __asm__ __volatile__("pref 0, 0(%0)" : : "r"(ptr));
}

#endif
