#ifndef MIMOS_SIMPLE_LOG_H
#define MIMOS_SIMPLE_LOG_H

#include <stdarg.h>
#include <stddef.h>
#include "mimint.h"

// io.asm: Microsoft x64 ABI, QEMU debugcon (port 0xE9).
extern void print_char(char c);

// Integer lengths: hh = 8 bits, h = 16, default = 32, ll = 64.
// l and z follow the target's long and size_t widths, respectively.
typedef enum {
    LOG_LEN_INT, LOG_LEN_HH, LOG_LEN_H, LOG_LEN_L, LOG_LEN_LL, LOG_LEN_Z
} SimpleLogLength;

static INT64 SimpleLogReadSigned(va_list *args, SimpleLogLength length) {
    switch (length) {
        case LOG_LEN_HH: return (INT8)va_arg(*args, int);
        case LOG_LEN_H:  return (INT16)va_arg(*args, int);
        case LOG_LEN_L:  return va_arg(*args, long);
        case LOG_LEN_LL: return va_arg(*args, long long);
        case LOG_LEN_Z:  return va_arg(*args, ptrdiff_t);
        default:         return va_arg(*args, int);
    }
}

static UINT64 SimpleLogReadUnsigned(va_list *args, SimpleLogLength length) {
    // On x86-64, UINT8 and UINT16 are promoted to int in a variadic call.
    switch (length) {
        case LOG_LEN_HH: return (UINT8)va_arg(*args, int);
        case LOG_LEN_H:  return (UINT16)va_arg(*args, int);
        case LOG_LEN_L:  return va_arg(*args, unsigned long);
        case LOG_LEN_LL: return va_arg(*args, unsigned long long);
        case LOG_LEN_Z:  return va_arg(*args, size_t);
        default:         return va_arg(*args, unsigned int);
    }
}

static void SimpleLogPad(char ch, unsigned count) {
    while (count > 0) {
        print_char(ch);
        --count;
    }
}

// Width includes the prefix. Zero padding follows the sign or 0x.
static void SimpleLogField(const char *text, size_t size, const char *prefix,
                           unsigned width, int left, int zero) {
    unsigned prefix_size = 0;
    while (prefix[prefix_size]) ++prefix_size;
    unsigned padding = 0;
    if (size + prefix_size < width) {
        padding = width - (unsigned)size - prefix_size;
    }

    if (!left && !zero) SimpleLogPad(' ', padding);
    while (*prefix) print_char(*prefix++);
    if (!left && zero) SimpleLogPad('0', padding);
    for (size_t i = 0; i < size; ++i) print_char(text[i]);
    if (left) SimpleLogPad(' ', padding);
}

//二、支持的格式
//数据类型	有符号十进制	无符号十进制	十六进制
//8 bit	%hhd	%hhu	%hhX
//16 bit	%hd	%hu	%hX
//32 bit	%d	%u	%X
//64 bit	%lld	%llu	%llX


// 其他格式	功能
// %s	C 字符串
// %c	单个字符
// %p	指针，自动添加 0x，固定 16 位
// %x / %X	小写 / 大写十六进制
// %08X	宽度 8，左侧补零
// %016llX	64 位整数，宽度 16，补零
// %-12s	左对齐，宽度 12
// %#x	十六进制前缀
// %%	输出百分号


// %s, %c, %p, %d, %i, %u, %x, %X, %%
// Flags: -, 0, # (hex prefix). Literal field width is capped at 1024.
// %p takes void * and prints 0x followed by 16 uppercase hex digits.
// Pass "\r\n" explicitly. Unsupported formats leave the remaining text literal.
#if defined(__clang__) || defined(__GNUC__)
__attribute__((format(printf, 1, 2)))
#endif
static inline void SimplePrint2Log(const char *format, ...) {
    if (format == NULL) return;
    va_list args;
    va_start(args, format);

    while (*format) {
        if (*format != '%') {
            print_char(*format++);
            continue;
        }
        const char *start = format++;
        if (*format == '%') {
            print_char('%');
            ++format;
            continue;
        }

        int left = 0, zero = 0, alternate = 0;
        while (*format == '-' || *format == '0' || *format == '#') {
            if (*format == '-') left = 1;
            if (*format == '0') zero = 1;
            if (*format == '#') alternate = 1;
            ++format;
        }

        unsigned width = 0;
        while (*format >= '0' && *format <= '9') {
            width = width * 10 + (unsigned)(*format++ - '0');
            if (width > 1024) width = 1024;
        }

        SimpleLogLength length = LOG_LEN_INT;
        if (*format == 'h') {
            ++format;
            length = LOG_LEN_H;
            if (*format == 'h') {
                ++format;
                length = LOG_LEN_HH;
            }
        } else if (*format == 'l') {
            ++format;
            length = LOG_LEN_L;
            if (*format == 'l') {
                ++format;
                length = LOG_LEN_LL;
            }
        } else if (*format == 'z') {
            ++format;
            length = LOG_LEN_Z;
        }

        const char spec = *format;
        if (spec == 's' && length == LOG_LEN_INT) {
            const char *text = va_arg(args, const char *);
            if (!text) text = "(null)";
            size_t size = 0;
            while (text[size]) ++size;
            SimpleLogField(text, size, "", width, left, 0);
        } else if (spec == 'c' && length == LOG_LEN_INT) {
            const char ch = (char)va_arg(args, int);
            SimpleLogField(&ch, 1, "", width, left, 0);
        } else {
            const char *prefix = "";
            unsigned base = 10;
            unsigned min_digits = 1;
            UINT64 value;

            if (spec == 'd' || spec == 'i') {
                const INT64 number = SimpleLogReadSigned(&args, length);
                value = (UINT64)number;
                if (number < 0) {
                    prefix = "-";
                    value = 0ULL - value;  // Handles INT64_MIN without signed overflow.
                }
            } else if (spec == 'u' || spec == 'x' || spec == 'X') {
                value = SimpleLogReadUnsigned(&args, length);
                if (spec != 'u') {
                    base = 16;
                    if (alternate && value != 0) prefix = spec == 'X' ? "0X" : "0x";
                }
            } else if (spec == 'p' && length == LOG_LEN_INT) {
                value = (UINTN)va_arg(args, void *);
                prefix = "0x";
                base = 16;
                min_digits = 2 * sizeof(void *);
            } else {
                // We cannot safely guess which argument an unknown specifier uses.
                while (*start) print_char(*start++);
                break;
            }

            const char *digits = spec == 'x' ? "0123456789abcdef" : "0123456789ABCDEF";
            char buffer[20];  // UINT64_MAX has 20 decimal digits.
            unsigned pos = sizeof(buffer);
            do {
                buffer[--pos] = digits[value % base];
                value /= base;
            } while (value || sizeof(buffer) - pos < min_digits);
            SimpleLogField(buffer + pos, sizeof(buffer) - pos, prefix, width, left, zero);
        }
        ++format;
    }

    va_end(args);
}

#endif
