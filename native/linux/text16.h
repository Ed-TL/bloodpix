// The editor hands paths and texts over in UTF-16, as Windows takes them. Linux has them in UTF-8.
#pragma once
#include <stddef.h>
#include <stdint.h>

// Writes `from`, which ends at a zero, as UTF-8 with a zero after it. Returns its length, or 0 if it's empty, too long or broken.
static inline size_t to_utf8(const uint16_t *from, char *to, size_t room) {
    size_t n = 0;
    while (*from) {
        uint32_t c = *from++;
        if (c >= 0xD800 && c < 0xE000) {
            if (c >= 0xDC00 || *from < 0xDC00 || *from >= 0xE000) return 0;
            c = 0x10000 + ((c - 0xD800) << 10) + (*from++ - 0xDC00u);
        }
        size_t more = c < 0x80 ? 0 : c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
        if (n + more + 2 > room) return 0;
        static const uint8_t first[] = {0, 0xC0, 0xE0, 0xF0};
        to[n++] = (char)(first[more] | (c >> (6 * more)));
        while (more--) to[n++] = (char)(0x80 | ((c >> (6 * more)) & 0x3F));
    }
    to[n] = 0;
    return n;
}

// The same the other way. File names on Linux can be any bytes, and those that aren't UTF-8 give 0.
static inline size_t to_utf16(const char *text, uint16_t *to, size_t room) {
    const uint8_t *from = (const uint8_t *)text;
    size_t n = 0;
    while (*from) {
        uint32_t c = *from++;
        int more = c < 0x80 ? 0 : c >= 0xC2 && c < 0xE0 ? 1 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : -1;
        if (more < 0) return 0;
        if (more) c &= 0x3Fu >> more;
        for (int i = 0; i < more; i++) {
            if ((*from & 0xC0) != 0x80) return 0;
            c = c << 6 | (*from++ & 0x3F);
        }
        if ((more == 2 && c < 0x800) || (more == 3 && c < 0x10000) || (c >= 0xD800 && c < 0xE000) || c > 0x10FFFF) return 0;
        if (n + 3 > room) return 0;
        if (c >= 0x10000) {
            to[n++] = (uint16_t)(0xD800 + ((c - 0x10000) >> 10));
            to[n++] = (uint16_t)(0xDC00 + ((c - 0x10000) & 0x3FF));
        } else {
            to[n++] = (uint16_t)c;
        }
    }
    if (!room) return 0;
    to[n] = 0;
    return n;
}
