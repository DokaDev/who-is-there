/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef KERNEL_PRINT_H
#define KERNEL_PRINT_H

/* Knows %c %s %.*s %d %u %x with l, ll, a width and a leading 0. Everything else is a panic. */
[[gnu::format(printf, 1, 2)]] void print(const char *format, ...);

/* Prints the line and ends the machine as failed. */
[[noreturn, gnu::format(printf, 1, 2)]] void panic(const char *format, ...);

/* Ends QEMU through its debug port: status 33 for success, 35 for failure. */
[[noreturn]] void leave(bool success);

#endif
