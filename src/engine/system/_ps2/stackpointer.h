#ifndef OPENBLOOD_INCLUDE_ENGINE_SYSTEM_PS2_STACKPOINTER_H
#define OPENBLOOD_INCLUDE_ENGINE_SYSTEM_PS2_STACKPOINTER_H

inline void ZSetStackPointer(void *pStackTop) {
    __asm__ __volatile__("move $sp, %0" : : "r"(pStackTop));
}

#endif
