#ifndef AH_LZ4_H
#define AH_LZ4_H

#include <stddef.h>
#include <stdint.h>

/* Bounds-checked raw LZ4 block decompressor matching Mewgenics' save blobs. */
static inline int ah_lz4_decompress(
    const uint8_t* src, size_t src_len,
    uint8_t* dst, size_t dst_cap,
    size_t expected_size) {
    if (expected_size == 0) return 1;
    if (!src || !dst || expected_size > dst_cap) return 0;
    size_t ip = 0;
    size_t op = 0;
    while (ip < src_len) {
        uint8_t token = src[ip++];
        size_t lit_len = (size_t)(token >> 4);
        if (lit_len == 15) {
            while (ip < src_len) {
                uint8_t b = src[ip++];
                if (lit_len > SIZE_MAX - b) return 0;
                lit_len += b;
                if (b != 255) break;
            }
        }
        if (lit_len > src_len - ip || lit_len > dst_cap - op) return 0;
        for (size_t k = 0; k < lit_len; k++) dst[op++] = src[ip++];
        if (ip >= src_len) break;
        if (src_len - ip < 2) return 0;
        size_t offset = (size_t)src[ip] | ((size_t)src[ip + 1] << 8);
        ip += 2;
        if (offset == 0 || offset > op) return 0;
        size_t match_len = (size_t)(token & 0x0Fu) + 4u;
        if ((token & 0x0Fu) == 15) {
            while (ip < src_len) {
                uint8_t b = src[ip++];
                if (match_len > SIZE_MAX - b) return 0;
                match_len += b;
                if (b != 255) break;
            }
        }
        if (match_len > dst_cap - op) return 0;
        size_t pos = op - offset;
        for (size_t k = 0; k < match_len; k++) {
            dst[op++] = dst[pos++];
        }
    }
    return op == expected_size;
}

#endif
