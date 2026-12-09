//
// Created by wenshen on 2026/12/2.
//

#ifndef MIMOS_MINSTRING_H
#define MIMOS_MINSTRING_H
#include "mimint.h"


// Function
extern void print_char(char c);

extern void print_string_c(char *string_c);

extern void print_string(char *string, unsigned long len);

extern void *memcpy(void *dest, const void *src, unsigned long long n) {
    unsigned char *d = dest;
    const unsigned char *s = src;
    while (n--) *d++ = *s++;
    return dest;
}

extern void *memset(void *dest, int value, UINTN count) {
    unsigned char *p = dest;
    unsigned char byte = (unsigned char) value;
    while (count > 0) {
        *p++ = byte;
        --count;
    }
    return dest;
}

static UINTN append_ascii(
    CHAR16 *dst,
    UINTN pos,
    const char *src
) {
    while (*src) {
        dst[pos++] = (UINT8) *src++;
    }
    return pos;
}


static UINTN append_ascii2string(
    char *dst,
    UINTN pos,
    const char *src
) {
    while (*src) {
        dst[pos++] = *src++;
    }
    return pos;
}

// static UINTN u64_to_hex(CHAR16 *buffer, UINT64 value) {
//     static const CHAR16 digits[] = {
//         '0', '1', '2', '3',
//         '4', '5', '6', '7',
//         '8', '9', 'A', 'B',
//         'C', 'D', 'E', 'F'
//     };
//     buffer[0] = '0';
//     buffer[1] = 'x';
//
//     for (UINTN i = 0; i < 16; i++) {
//         const UINTN shift = (15 - i) * 4;
//         const UINTN index = (value >> shift) & 0xF;
//         buffer[i + 2] = digits[index];
//     }
//     buffer[18] = 0;
//     return 18;
// }

static UINTN append_hex642string(
    char *dst,
    UINTN pos,
    UINT64 value
) {
    static const char digits[] = {
        '0', '1', '2', '3',
        '4', '5', '6', '7',
        '8', '9', 'A', 'B',
        'C', 'D', 'E', 'F'
    };
    dst[pos++] = '0';
    dst[pos++] = 'x';
    for (INT32 shift = 60; shift >= 0; shift -= 4) {
        dst[pos++] = digits[(value >> shift) & 0xF];
    }
    return pos;
}


static UINTN append_hex64(
    CHAR16 *dst,
    UINTN pos,
    UINT64 value
) {
    static const CHAR16 digits[] = {
        '0', '1', '2', '3',
        '4', '5', '6', '7',
        '8', '9', 'A', 'B',
        'C', 'D', 'E', 'F'
    };

    dst[pos++] = '0';
    dst[pos++] = 'x';

    for (INT32 shift = 60; shift >= 0; shift -= 4) {
        dst[pos++] = digits[(value >> shift) & 0xF];
    }

    return pos;
}


static void print_hex64_string(const UINT64 value) {
    char message[65];
    UINTN pos = 0;
    pos = append_hex642string(message, pos, value);
    message[pos] = 0;
    print_string_c(message);
}


#endif //MIMOS_MINSTRING_H
