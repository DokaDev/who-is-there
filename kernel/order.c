/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "order.h"

#include <stdint.h>

#include "cpu.h"
#include "print.h"

enum : uint16_t { SELECT = 0x510, DATA = 0x511, KEY_SIGNATURE = 0x00, KEY_DIRECTORY = 0x19 };

static char order[128];

static bool same(const char *left, const char *right) {
    for (; *left == *right; left++, right++)
        if (!*left)
            return true;
    return false;
}

static uint32_t read_big(int bytes) {
    uint32_t value = 0;
    while (bytes--)
        value = value << 8 | in8(DATA);
    return value;
}

void order_read(void) {
    out16(SELECT, KEY_SIGNATURE);
    if (read_big(4) != 0x51454d55) /* QEMU */
        return;
    out16(SELECT, KEY_DIRECTORY);
    uint32_t size = 0;
    uint16_t key = 0;
    for (uint32_t files = read_big(4); files; files--) {
        uint32_t file_size = read_big(4);
        uint16_t file_key = (uint16_t)read_big(2);
        read_big(2);
        char name[57] = "";
        for (int i = 0; i < 56; i++)
            name[i] = (char)in8(DATA);
        if (same(name, "opt/hardware-discovery/order"))
            size = file_size, key = file_key;
    }
    if (size >= sizeof order)
        panic("the order is too long: %u bytes", size);
    out16(SELECT, key);
    for (uint32_t i = 0; i < size; i++)
        order[i] = (char)in8(DATA);
}

const char *order_text(void) { return order; }

bool order_has(const char *word) {
    for (const char *at = order; *at;) {
        const char *w = word;
        for (; *w && *at == *w; at++, w++)
            ;
        if (!*w && (!*at || *at == ','))
            return true;
        while (*at && *at != ',')
            at++;
        if (*at)
            at++;
    }
    return false;
}
