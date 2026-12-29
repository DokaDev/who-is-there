/* SPDX-License-Identifier: GPL-2.0-or-later */
/* COM1, 115200 8N1, asked again and again instead of interrupts. A PC without the port reads 0xff
   everywhere, which would look like input that is always ready, so it is used only after a test. */
#include "serial.h"

#include "cpu.h"

enum : uint16_t {
    DATA = 0x3f8,             /* low byte of the divisor while DLAB is set */
    INTERRUPT_ENABLE = 0x3f9, /* high byte of the divisor while DLAB is set */
    FIFO_CONTROL = 0x3fa,
    LINE_CONTROL = 0x3fb,
    MODEM_CONTROL = 0x3fc,
    LINE_STATUS = 0x3fd,
    SCRATCH = 0x3ff,
};

enum : uint8_t { INPUT_READY = 1 << 0, CAN_SEND = 1 << 5, ALL_SENT = 1 << 6 };

static bool present;

/* A full FIFO of 16 bytes takes 1.4 ms and reading a port about 1 us: a port that works never comes near. */
static bool wait_for(uint8_t bit) {
    for (int i = 0; i < 200000; i++) {
        if (in8(LINE_STATUS) & bit)
            return true;
        pause();
    }
    return false;
}

void serial_init(void) {
    present = false;
    static const uint8_t patterns[] = {0x55, 0xaa};
    for (unsigned i = 0; i < sizeof patterns; i++) {
        out8(SCRATCH, patterns[i]);
        if (in8(SCRATCH) != patterns[i])
            return;
    }
    wait_for(ALL_SENT); /* the last text of the firmware may still be on its way */
    out8(INTERRUPT_ENABLE, 0);
    out8(LINE_CONTROL, 0x80); /* DLAB */
    out8(DATA, 1);            /* 115200 baud */
    out8(INTERRUPT_ENABLE, 0);
    out8(LINE_CONTROL, 0x03);  /* 8N1 */
    out8(FIFO_CONTROL, 0x07);  /* on, and empty */
    out8(MODEM_CONTROL, 0x03); /* DTR and RTS */
    present = true;
}

void serial_send(char byte) {
    if (!present)
        return;
    if (!wait_for(CAN_SEND)) {
        present = false;
        return;
    }
    out8(DATA, (uint8_t)byte);
}

bool serial_receive(char *byte) {
    if (!present || !(in8(LINE_STATUS) & INPUT_READY))
        return false;
    *byte = (char)in8(DATA);
    return true;
}
