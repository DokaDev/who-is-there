/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "print.h"

#include <stdarg.h>
#include <stdint.h>

#include "cpu.h"
#include "serial.h"

static void put(char c) {
    if (c == '\n')
        serial_send('\r');
    serial_send(c);
}

static void put_number(uint64_t value, unsigned base, int width, bool zeros, bool negative) {
    char digits[24];
    int count = 0;
    do {
        digits[count++] = "0123456789abcdef"[value % base];
        value /= base;
    } while (value);
    int used = count + (negative ? 1 : 0);
    if (!zeros)
        for (; used < width; used++)
            put(' ');
    if (negative)
        put('-');
    for (; used < width; used++)
        put('0');
    while (count)
        put(digits[--count]);
}

static void put_text(const char *text, int width, int most) {
    int count = 0;
    for (; (most < 0 || count < most) && text[count]; count++)
        put(text[count]);
    for (; count < width; count++)
        put(' ');
}

static void print_list(const char *format, va_list list) {
    for (; *format; format++) {
        if (*format != '%') {
            put(*format);
            continue;
        }
        format++;
        bool zeros = *format == '0';
        int width = 0, most = -1, longs = 0;
        for (; *format >= '0' && *format <= '9'; format++)
            width = width * 10 + (*format - '0');
        if (format[0] == '.' && format[1] == '*') {
            most = va_arg(list, int);
            format += 2;
        }
        for (; *format == 'l'; format++)
            longs++;
        switch (*format) {
        case 'd': {
            int64_t value = longs ? va_arg(list, long) : va_arg(list, int);
            put_number(value < 0 ? -(uint64_t)value : (uint64_t)value, 10, width, zeros, value < 0);
            break;
        }
        case 'u':
        case 'x': {
            uint64_t value = longs ? va_arg(list, unsigned long) : va_arg(list, unsigned);
            put_number(value, *format == 'u' ? 10 : 16, width, zeros, false);
            break;
        }
        case 'c':
            put((char)va_arg(list, int));
            break;
        case 's':
            put_text(va_arg(list, const char *), width, most);
            break;
        case '%':
            put('%');
            break;
        default:
            panic("print does not know this format");
        }
    }
}

void print(const char *format, ...) {
    va_list list;
    va_start(list, format);
    print_list(format, list);
    va_end(list);
}

void panic(const char *format, ...) {
    static bool stopping;
    if (stopping) /* a second failure while the first one is reported */
        leave(false);
    stopping = true;
    print("\nPANIC "); /* the line before may not be finished */
    va_list list;
    va_start(list, format);
    print_list(format, list);
    va_end(list);
    print("\n");
    leave(false);
}

void leave(bool success) {
    out32(0xf4, success ? 0x10 : 0x11);
    /* Only reached on a machine without the port. */
    for (;;)
        __asm__ volatile("cli; hlt");
}
