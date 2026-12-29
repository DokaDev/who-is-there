/* SPDX-License-Identifier: GPL-2.0-or-later */
/* FADT, DSDT, FACS. */

#include "check.h"

#include <string.h>

static struct everything all;
static struct fake fake;

enum { DSDT_AT = 0x10000, OTHER_DSDT_AT = 0x20000, FACS_AT = 0x30000 };

/* A machine with a FADT of this version and length. It names a DSDT and a FACS that are there; with 148 bytes
   or more by the long addresses too. The caller changes it and calls look(). */
static uint8_t *start(uint8_t version, uint32_t length) {
    uint8_t rsdp[20] = "RSD PTR ", rsdt[4], facs[64] = "FACS", body[240] = {0};
    fake_end(&fake);
    fake_start(&fake);
    put32(rsdp + 16, 0x2000);
    set_sum(rsdp, 20, 8);
    fake_add(&fake, 0x1000, rsdp, 20);
    put32(rsdt, 0x3000);
    fake_table(&fake, 0x2000, "RSDT", 1, rsdt, 4);
    fake_table(&fake, DSDT_AT, "DSDT", 2, "one", 3);
    fake_table(&fake, OTHER_DSDT_AT, "DSDT", 2, "other", 5);
    put32(facs + 4, 64);
    facs[32] = 2;
    fake_add(&fake, FACS_AT, facs, 64);
    uint8_t *fadt = fake_table(&fake, 0x3000, "FACP", version, body, length - 36);
    if (length < 116)
        return fadt;
    put32(fadt + 36, FACS_AT);
    put32(fadt + 40, DSDT_AT);
    put32(fadt + 64, 0x604);
    fadt[89] = 2;
    if (length >= 148) {
        put64(fadt + 132, FACS_AT);
        put64(fadt + 140, DSDT_AT);
    }
    return fadt;
}

static void look(void) {
    struct piece *fadt = fake_piece(&fake, 0x3000);
    set_sum(fadt->bytes, fadt->size, 9);
    read_everything(&fake.memory, 0x1000, &all);
}

static void put_register(uint8_t *at, uint8_t space, uint8_t width, uint64_t address) {
    at[0] = space;
    at[1] = width;
    put64(at + 4, address);
}

static bool in_ports(const struct acpi_register *found, uint64_t address, uint8_t width) {
    return found->space == ACPI_IN_PORTS && found->address == address && found->width == width;
}

static void versions(void) {
    /* Version 1: nothing after the flags. What the flags say about a reset register that is not there is
       wrong. */
    uint8_t *fadt = start(1, 116);
    look();
    CHECK(all.have_fadt && all.have_dsdt && all.have_facs && !all.fadt.can_reset);
    CHECK(in_ports(&all.fadt.pm1a_control, 0x604, 16) && all.fadt.pm1b_control.address == 0);
    CHECK(all.fadt.reset.address == 0 && all.fadt.sleep_control.address == 0);
    CHECK(all.dsdt.address == DSDT_AT && all.facs.address == FACS_AT && all.facs.version == 2);
    NO_REMARKS(&all);
    put32(fadt + 112, 1 << 10);
    look();
    CHECK(!all.fadt.can_reset);
    REMARKS(&all, ACPI_NO_ADDRESS);

    start(1, 115);
    look();
    CHECK(!all.have_fadt && !all.have_dsdt && !all.have_facs);
    REMARKS(&all, ACPI_SHORT);

    /* Shorter than the version has to be: what is there is read. */
    static const struct {
        uint8_t version;
        uint32_t length;
    } whole[] = {{2, 116}, {3, 244}, {4, 244}, {5, 268}, {6, 276}, {7, 276}};
    for (size_t i = 0; i < sizeof whole / sizeof *whole; i++) {
        start(whole[i].version, whole[i].length);
        look();
        CHECK(all.have_fadt && all.have_dsdt);
        NO_REMARKS(&all);
        if (whole[i].length == 116)
            continue;
        start(whole[i].version, whole[i].length - 1);
        look();
        CHECK(all.have_fadt && all.have_dsdt);
        REMARKS(&all, ACPI_SHORT);
    }

    /* The end in the middle of the long address of the DSDT: the short one. */
    fadt = start(3, 147);
    put32(fadt + 140, 0x7777);
    look();
    CHECK(all.have_dsdt && all.fadt.dsdt[0] == DSDT_AT && all.fadt.dsdt[1] == 0);
    REMARKS(&all, ACPI_SHORT);
}

static void short_and_long(void) {
    /* Only one of the two, either way. */
    uint8_t *fadt = start(3, 244);
    put32(fadt + 40, 0);
    look();
    CHECK(all.have_dsdt && all.fadt.dsdt[0] == DSDT_AT && all.fadt.dsdt[1] == 0);
    NO_REMARKS(&all);
    put32(fadt + 40, DSDT_AT);
    put64(fadt + 140, 0);
    look();
    CHECK(all.have_dsdt && all.fadt.dsdt[0] == DSDT_AT && all.fadt.dsdt[1] == 0);
    NO_REMARKS(&all);
    /* Two different ones: the long one, and if there is nothing the short one. */
    put64(fadt + 140, OTHER_DSDT_AT);
    look();
    CHECK(all.have_dsdt && all.dsdt.address == OTHER_DSDT_AT);
    REMARKS(&all, ACPI_DIFFERENT);
    put64(fadt + 140, 0x100000000 + DSDT_AT);
    look();
    CHECK(all.have_dsdt && all.dsdt.address == DSDT_AT);
    REMARKS(&all, ACPI_DIFFERENT, ACPI_UNREADABLE);
    /* The FADT itself, and none. */
    put64(fadt + 140, 0x3000);
    put32(fadt + 40, 0x3000);
    look();
    CHECK(all.have_fadt && !all.have_dsdt);
    REMARKS(&all, ACPI_SIGNATURE);
    put64(fadt + 140, 0);
    put32(fadt + 40, 0);
    look();
    CHECK(!all.have_dsdt);
    REMARKS(&all, ACPI_NO_ADDRESS);
    CHECK(all.remark_list[0].address == 0x3000 && all.remark_list[0].offset == 40);

    /* Registers. */
    fadt = start(3, 244);
    put_register(fadt + 172, ACPI_IN_PORTS, 16, 0x604);
    look();
    CHECK(in_ports(&all.fadt.pm1a_control, 0x604, 16));
    NO_REMARKS(&all);
    put_register(fadt + 172, ACPI_IN_PORTS, 32, 0x604);
    look();
    CHECK(in_ports(&all.fadt.pm1a_control, 0x604, 32));
    REMARKS(&all, ACPI_DIFFERENT);
    put_register(fadt + 172, ACPI_IN_PORTS, 16, 0x804);
    look();
    CHECK(in_ports(&all.fadt.pm1a_control, 0x804, 16));
    REMARKS(&all, ACPI_DIFFERENT);
    put_register(fadt + 172, ACPI_IN_PORTS, 16, 0x10604);
    put32(fadt + 64, 0);
    look();
    REMARKS(&all, ACPI_BAD_ADDRESS);
    put_register(fadt + 172, 3, 16, 0x604);
    look();
    REMARKS(&all, ACPI_VALUE);
    put_register(fadt + 172, 3, 99, 0);
    look();
    CHECK(all.fadt.pm1a_control.space == 0 && all.fadt.pm1a_control.width == 0);
    REMARKS(&all, ACPI_NO_ADDRESS);
    put32(fadt + 64, 0x10604);
    put32(fadt + 48, 0x100b2);
    look();
    REMARKS(&all, ACPI_BAD_ADDRESS, ACPI_BAD_ADDRESS);
    /* More bytes than the width in bits can say. */
    put32(fadt + 48, 0);
    put32(fadt + 64, 0x604);
    fadt[89] = 32;
    look();
    CHECK(in_ports(&all.fadt.pm1a_control, 0x604, 255));
}

static void off_and_reset(void) {
    uint8_t *fadt = start(5, 268);
    put32(fadt + 48, 0xb2);
    fadt[52] = 2;
    fadt[53] = 3;
    put32(fadt + 112, 1 << 10);
    put_register(fadt + 116, ACPI_IN_PORTS, 8, 0xcf9);
    fadt[128] = 15;
    look();
    CHECK(all.fadt.can_reset && in_ports(&all.fadt.reset, 0xcf9, 8) && all.fadt.reset_value == 15);
    CHECK(all.fadt.smi_command == 0xb2 && all.fadt.acpi_enable == 2 && all.fadt.acpi_disable == 3);
    NO_REMARKS(&all);
    put_register(fadt + 116, ACPI_IN_PORTS, 16, 0xcf9);
    look();
    CHECK(all.fadt.can_reset);
    REMARKS(&all, ACPI_VALUE);
    /* A port that is called memory, as two real machines have it. */
    put_register(fadt + 116, ACPI_IN_MEMORY, 0, 0xcf9);
    look();
    REMARKS(&all, ACPI_BAD_ADDRESS, ACPI_VALUE);
    /* The register is there and the flag says that it is not to be used. */
    put_register(fadt + 116, ACPI_IN_PORTS, 8, 0xcf9);
    put32(fadt + 112, 0);
    look();
    CHECK(!all.fadt.can_reset && all.fadt.reset.address == 0xcf9);
    NO_REMARKS(&all);
    put32(fadt + 112, 1 << 24);
    look();
    REMARKS(&all, ACPI_RESERVED);

    /* Hardware reduced: other registers, and no FACS is needed. */
    put32(fadt + 112, 1 << 20);
    put32(fadt + 64, 0);
    put32(fadt + 36, 0);
    put64(fadt + 132, 0);
    look();
    CHECK(all.fadt.hardware_reduced && !all.have_facs);
    REMARKS(&all, ACPI_NO_ADDRESS);
    CHECK(all.remark_list[0].offset == 244);
    put_register(fadt + 244, ACPI_IN_MEMORY, 8, 0xfed00000);
    put_register(fadt + 256, ACPI_IN_MEMORY, 8, 0xfed00001);
    look();
    CHECK(all.fadt.sleep_control.address == 0xfed00000 && all.fadt.sleep_status.address == 0xfed00001);
    NO_REMARKS(&all);
    /* Before version 5 there is no such flag. */
    fadt = start(4, 244);
    put32(fadt + 112, 1 << 20);
    look();
    CHECK(!all.fadt.hardware_reduced && all.fadt.pm1a_control.address == 0x604);
    REMARKS(&all, ACPI_RESERVED);
}

static void facs(void) {
    uint8_t *fadt = start(1, 116);
    uint8_t *bytes = fake_piece(&fake, FACS_AT)->bytes;
    put32(bytes + 4, 63);
    look();
    CHECK(!all.have_facs);
    REMARKS(&all, ACPI_SHORT);
    put32(bytes + 4, 64);
    bytes[3] = 'P';
    look();
    CHECK(!all.have_facs);
    REMARKS(&all, ACPI_SIGNATURE);
    put32(fadt + 36, FACS_AT + 1);
    look();
    CHECK(!all.have_facs);
    REMARKS(&all, ACPI_UNREADABLE);
    put32(fadt + 36, 0);
    look();
    CHECK(!all.have_facs);
    REMARKS(&all, ACPI_NO_ADDRESS);
    /* Not on a line of 64 bytes. */
    bytes[3] = 'S';
    fake_add(&fake, 0x40010, bytes, 64);
    put32(fadt + 36, 0x40010);
    look();
    CHECK(all.have_facs && all.facs.address == 0x40010);
    REMARKS(&all, ACPI_BAD_ADDRESS);
    /* Two addresses, and a FACS only at one of them. */
    fadt = start(3, 244);
    put32(fadt + 36, 0x50000);
    look();
    CHECK(all.have_facs && all.facs.address == FACS_AT);
    put32(fadt + 36, FACS_AT);
    put64(fadt + 132, 0x50000);
    look();
    CHECK(all.have_facs && all.facs.address == FACS_AT);
}

void test_fadt(void) {
    versions();
    short_and_long();
    off_and_reset();
    facs();
    fake_end(&fake);
}
