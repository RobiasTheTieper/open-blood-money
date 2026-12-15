#ifndef OPENBLOOD_REPLACEABLE_H
#define OPENBLOOD_REPLACEABLE_H

// The linker selects strong port definitions over the matching game bodies.
#define OBM_FN __attribute__((weak))
#define OBM_VAR __attribute__((weak))
#define OBM_STATIC

#endif
