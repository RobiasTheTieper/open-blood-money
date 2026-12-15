#ifndef OPENBLOOD_LAYOUT_H
#define OPENBLOOD_LAYOUT_H

// EE GCC 3.2 predates static_assert. Keep each check in the scope that
// has access to the recovered type, including its private members.
#define OBM_LAYOUT_CHECK(name, condition) typedef char name[(condition) ? 1 : -1]

#endif
