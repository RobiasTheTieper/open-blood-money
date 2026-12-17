// Stand in for the game's global operators. A single call during the texture
// worker's lifetime is a failure, even if an allocation and a free balance.
#include "astcwrap/astcwrap.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

static unsigned gameHeapCalls;

void *operator new(size_t size) {
    ++gameHeapCalls;
    if (void *memory = std::malloc(size ? size : 1))
        return memory;
    throw std::bad_alloc();
}

void *operator new[](size_t size) { return ::operator new(size); }

void operator delete(void *memory) noexcept {
    ++gameHeapCalls;
    std::free(memory);
}

void operator delete[](void *memory) noexcept { ::operator delete(memory); }

int main() {
    uint8_t input[4 * 4 * 4], block[16], output[sizeof(input)];
    std::memset(input, 0xff, sizeof(input));
    gameHeapCalls = 0;
    SAstcCoder *encoder = AstcCoderCreate(0);
    SAstcCoder *decoder = AstcCoderCreate(1);
    const bool encoded = encoder && AstcCompress(encoder, input, 4, 4, block, sizeof(block));
    const bool decoded = encoded && decoder && AstcDecompress(decoder, block, sizeof(block), 4, 4, output);
    const bool ok = decoded && !std::memcmp(input, output, sizeof(input));
    AstcCancel(encoder);
    AstcCoderFree(encoder);
    AstcCoderFree(decoder);
    if (gameHeapCalls || !ok) {
        std::fprintf(stderr, "ASTC round trip %s, %u calls to game new/delete\n", ok ? "passed" : "failed", gameHeapCalls);
        return 1;
    }
    return 0;
}
