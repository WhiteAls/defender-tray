#include <intrin.h>
#include <stddef.h>
#include <string.h>

/* Compiled without /GL because MSVC forbids LTCG on CRT helper intrinsics. */
#pragma function(memset, memcpy)

void *memset(void *dst, int val, size_t n) {
    __stosb((unsigned char *)dst, (unsigned char)val, n);
    return dst;
}

void *memcpy(void *dst, const void *src, size_t n) {
    __movsb((unsigned char *)dst, (const unsigned char *)src, n);
    return dst;
}
