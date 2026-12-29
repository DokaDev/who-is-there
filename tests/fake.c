/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "fake.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t least(uint32_t a, uint32_t b) { return a < b ? a : b; }

static void *must(void *allocated) {
    if (!allocated) {
        fputs("out of memory\n", stderr);
        abort();
    }
    return allocated;
}

static const uint8_t *view(void *context, uint64_t address, uint64_t size) {
    struct fake *fake = context;
    if (address == 0 || size == 0 || size - 1 > UINT64_MAX - address) {
        fputs("a view of address 0, of no bytes, or over the end of the address space\n", stderr);
        abort();
    }
    for (uint32_t i = 0; i < fake->piece_count; i++) {
        const struct piece *piece = &fake->pieces[i];
        if (address < piece->address || address - piece->address > piece->size ||
            size > piece->size - (address - piece->address))
            continue;
        if (fake->view_count == fake->view_room) {
            fake->view_room = fake->view_room * 2 + 16;
            fake->views = must(realloc(fake->views, fake->view_room * sizeof *fake->views));
        }
        uint8_t *copy = must(malloc(size));
        memcpy(copy, piece->bytes + (address - piece->address), size);
        fake->views[fake->view_count++] = copy;
        fake->viewed += size;
        return copy;
    }
    return NULL;
}

void fake_start(struct fake *fake) {
    memset(fake, 0, sizeof *fake);
    fake->memory = (struct memory){.view = view, .context = fake};
}

void fake_forget(struct fake *fake) {
    for (uint32_t i = 0; i < fake->view_count; i++)
        free(fake->views[i]);
    fake->view_count = 0;
    fake->viewed = 0;
}

void fake_end(struct fake *fake) {
    fake_forget(fake);
    free(fake->views);
    for (uint32_t i = 0; i < fake->piece_count; i++)
        free(fake->pieces[i].bytes);
    memset(fake, 0, sizeof *fake);
}

uint8_t *fake_add(struct fake *fake, uint64_t address, const void *bytes, uint32_t size) {
    if (fake->piece_count == FAKE_PIECES) {
        fputs("too many pieces of memory\n", stderr);
        abort();
    }
    struct piece *piece = &fake->pieces[fake->piece_count++];
    *piece = (struct piece){.address = address, .size = size, .bytes = must(malloc(size + 1u))};
    if (bytes)
        memcpy(piece->bytes, bytes, size);
    else
        memset(piece->bytes, 0, size);
    return piece->bytes;
}

struct piece *fake_piece(struct fake *fake, uint64_t address) {
    for (uint32_t i = 0; i < fake->piece_count; i++) {
        if (fake->pieces[i].address == address)
            return &fake->pieces[i];
    }
    fprintf(stderr, "no memory at %llx\n", (unsigned long long)address);
    abort();
}

void set_sum(uint8_t *bytes, uint32_t length, uint32_t at) {
    uint8_t sum = 0;
    bytes[at] = 0;
    for (uint32_t i = 0; i < length; i++)
        sum = (uint8_t)(sum + bytes[i]);
    bytes[at] = (uint8_t)-sum;
}

void put32(uint8_t *at, uint32_t value) {
    for (int i = 0; i < 4; i++)
        at[i] = (uint8_t)(value >> 8 * i);
}

void put64(uint8_t *at, uint64_t value) {
    put32(at, (uint32_t)value);
    put32(at + 4, (uint32_t)(value >> 32));
}

void repair_sums(const char *name, uint8_t *bytes, uint32_t size) {
    if (strcmp(name, "RSDP") == 0) {
        if (size >= 20)
            set_sum(bytes, 20, 8);
        uint32_t length = size >= 36 ? least(get32_at(bytes + 20), size) : 0;
        if (length > 32)
            set_sum(bytes, length, 32);
    } else if (size >= 10) {
        uint32_t length = least(get32_at(bytes + 4), size);
        if (length >= 10)
            set_sum(bytes, length, 9);
    }
}

uint32_t get32_at(const uint8_t *at) {
    return at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 | (uint32_t)at[3] << 24;
}

uint8_t *fake_table(struct fake *fake, uint64_t address, const char *signature, uint8_t revision,
                    const void *body, uint32_t body_size) {
    uint32_t length = 36 + body_size;
    uint8_t *bytes = fake_add(fake, address, NULL, length);
    memcpy(bytes, signature, 4);
    put32(bytes + 4, length);
    bytes[8] = revision;
    if (body_size != 0)
        memcpy(bytes + 36, body, body_size);
    set_sum(bytes, length, 9);
    return bytes;
}

bool file_read(struct file *file, const char *path) {
    FILE *in = fopen(path, "rb");
    if (!in)
        return false;
    file->name = path;
    file->bytes = NULL;
    file->size = 0;
    size_t got;
    do {
        file->bytes = must(realloc(file->bytes, file->size + 65536u));
        got = fread(file->bytes + file->size, 1, 65536, in);
        file->size += (uint32_t)got;
    } while (got != 0);
    bool whole = !ferror(in);
    fclose(in);
    return whole;
}

uint32_t machine_address(uint32_t i) { return 0x7f000000u + i * 0x10000u; }

static bool is(const struct file *file, const char *signature) {
    return file->size >= 4 && memcmp(file->bytes, signature, 4) == 0;
}

void fake_one_table(struct fake *fake, const struct file *file) {
    uint8_t rsdp[20] = "RSD PTR ", rsdt[4];
    put32(rsdp + 16, MACHINE_RSDT);
    set_sum(rsdp, 20, 8);
    fake_add(fake, MACHINE_RSDP, rsdp, 20);
    put32(rsdt, machine_address(0));
    fake_table(fake, MACHINE_RSDT, "RSDT", 1, rsdt, 4);
    fake_add(fake, machine_address(0), file->bytes, file->size);
}

void fake_machine(struct fake *fake, const struct file *files, uint32_t count, bool old) {
    uint8_t rsdt[4 * FAKE_PIECES], xsdt[8 * FAKE_PIECES];
    uint32_t named = 0, dsdt = 0, facs = 0;
    for (uint32_t i = 0; i < count; i++) {
        fake_add(fake, machine_address(i), files[i].bytes, files[i].size);
        if (is(&files[i], "DSDT")) {
            dsdt = machine_address(i);
        } else if (is(&files[i], "FACS")) {
            facs = machine_address(i);
        } else {
            put32(rsdt + 4 * named, machine_address(i));
            put64(xsdt + 8 * named, machine_address(i));
            named++;
        }
    }
    /* QEMU's test sets the addresses in the FADT to 0 before it writes the file. */
    for (uint32_t i = 0; i < count; i++) {
        if (!is(&files[i], "FACP") || files[i].size < 44)
            continue;
        uint8_t *fadt = fake_piece(fake, machine_address(i))->bytes;
        put32(fadt + 36, facs);
        put32(fadt + 40, dsdt);
        if (files[i].size >= 148) {
            put64(fadt + 132, facs);
            put64(fadt + 140, dsdt);
        }
        set_sum(fadt, files[i].size, 9);
    }
    uint8_t rsdp[36] = "RSD PTR ";
    put32(rsdp + 16, MACHINE_RSDT);
    fake_table(fake, MACHINE_RSDT, "RSDT", 1, rsdt, 4 * named);
    if (old) {
        set_sum(rsdp, 20, 8);
        fake_add(fake, MACHINE_RSDP, rsdp, 20);
        return;
    }
    fake_table(fake, MACHINE_XSDT, "XSDT", 1, xsdt, 8 * named);
    rsdp[15] = 2;
    put32(rsdp + 20, 36);
    put64(rsdp + 24, MACHINE_XSDT);
    set_sum(rsdp, 20, 8);
    set_sum(rsdp, 36, 32);
    fake_add(fake, MACHINE_RSDP, rsdp, 36);
}

#define ROOM(list) (uint32_t)(sizeof(list) / sizeof((list)[0]))

void read_everything(const struct memory *memory, uint64_t rsdp, struct everything *all) {
    struct acpi_remarks *remarks = &all->remarks;
    all->remarks = (struct acpi_remarks){.list = all->remark_list, .room = ROOM(all->remark_list)};
    all->tables = (struct acpi_tables){.list = all->table_list, .room = ROOM(all->table_list)};
    all->madt = (struct acpi_madt){.cpus = all->cpus,
                                   .cpu_room = ROOM(all->cpus),
                                   .ioapics = all->ioapics,
                                   .ioapic_room = ROOM(all->ioapics),
                                   .overrides = all->overrides,
                                   .override_room = ROOM(all->overrides)};
    all->mcfg = (struct acpi_mcfg){.ranges = all->ranges, .room = ROOM(all->ranges)};
    all->srat = (struct acpi_srat){.cpus = all->domains, .room = ROOM(all->domains)};
    all->have_madt = all->have_fadt = all->have_dsdt = all->have_facs = false;
    all->have_mcfg = all->have_hpet = all->have_srat = false;
    all->have_tables = acpi_find_tables(memory, rsdp, &all->tables, remarks);
    if (!all->have_tables)
        return;
    const struct acpi_table *table = acpi_get_table(&all->tables, "APIC", remarks);
    all->have_madt = table && acpi_read_madt(table, &all->madt, remarks);
    table = acpi_get_table(&all->tables, "FACP", remarks);
    all->have_fadt = table && acpi_read_fadt(table, &all->fadt, remarks);
    if (all->have_fadt) {
        all->have_dsdt = acpi_find_dsdt(memory, &all->fadt, &all->dsdt, remarks);
        all->have_facs = acpi_find_facs(memory, &all->fadt, &all->facs, remarks);
    }
    table = acpi_get_table(&all->tables, "MCFG", remarks);
    all->have_mcfg = table && acpi_read_mcfg(table, &all->mcfg, remarks);
    table = acpi_get_table(&all->tables, "HPET", remarks);
    all->have_hpet = table && acpi_read_hpet(table, &all->hpet, remarks);
    table = acpi_get_table(&all->tables, "SRAT", remarks);
    all->have_srat = table && acpi_read_srat(table, &all->srat, remarks);
}

void visit_everything(const struct everything *all, visitor *visit, void *context) {
#define VISIT(what, ...)                                                                                     \
    visit(context, what, (const uint64_t[]){__VA_ARGS__}, sizeof((const uint64_t[]){__VA_ARGS__}) / 8)
    if (!all->have_tables)
        return;
    for (uint32_t i = 0; i < least(all->tables.count, all->tables.room); i++) {
        const struct acpi_table *table = &all->tables.list[i];
        uint64_t letters = 0;
        for (int k = 0; k < 4; k++)
            letters = letters << 8 | (uint8_t)table->signature[k];
        VISIT("table", letters, table->revision, table->length, table->sum_right);
    }
    if (all->have_madt) {
        const struct acpi_madt *madt = &all->madt;
        VISIT("madt.local_apic", madt->local_apic);
        VISIT("madt.has_8259", madt->has_8259);
        for (uint32_t i = 0; i < least(madt->cpu_count, madt->cpu_room); i++) {
            const struct acpi_cpu *cpu = &madt->cpus[i];
            VISIT("madt.cpu", cpu->apic_id, cpu->uid, cpu->enabled, cpu->online_capable, cpu->in_apic,
                  cpu->in_x2apic);
        }
        for (uint32_t i = 0; i < least(madt->ioapic_count, madt->ioapic_room); i++)
            VISIT("madt.ioapic", madt->ioapics[i].id, madt->ioapics[i].address, madt->ioapics[i].gsi_base);
        for (uint32_t i = 0; i < least(madt->override_count, madt->override_room); i++)
            VISIT("madt.override", madt->overrides[i].source, madt->overrides[i].gsi,
                  madt->overrides[i].flags);
        VISIT("madt.counts", madt->cpu_count, madt->ioapic_count, madt->override_count);
    }
#define REGISTER(what, r) VISIT(what, (r).space, (r).width, (r).offset, (r).access, (r).address)
    if (all->have_fadt) {
        const struct acpi_fadt *fadt = &all->fadt;
        VISIT("fadt.dsdt", fadt->dsdt[0], fadt->dsdt[1]);
        VISIT("fadt.facs", fadt->facs[0], fadt->facs[1]);
        VISIT("fadt.sci", fadt->sci);
        VISIT("fadt.smi", fadt->smi_command, fadt->acpi_enable, fadt->acpi_disable);
        VISIT("fadt.flags", fadt->flags, fadt->boot_architecture);
        REGISTER("fadt.pm1a_event", fadt->pm1a_event);
        REGISTER("fadt.pm1b_event", fadt->pm1b_event);
        REGISTER("fadt.pm1a_control", fadt->pm1a_control);
        REGISTER("fadt.pm1b_control", fadt->pm1b_control);
        REGISTER("fadt.pm_timer", fadt->pm_timer);
        REGISTER("fadt.reset", fadt->reset);
        VISIT("fadt.can", fadt->can_reset, fadt->reset_value, fadt->hardware_reduced);
        REGISTER("fadt.sleep_control", fadt->sleep_control);
        REGISTER("fadt.sleep_status", fadt->sleep_status);
    }
    if (all->have_dsdt)
        VISIT("dsdt", all->dsdt.address, all->dsdt.revision, all->dsdt.length, all->dsdt.sum_right);
    if (all->have_facs)
        VISIT("facs", all->facs.address, all->facs.length, all->facs.version, all->facs.flags);
    if (all->have_mcfg) {
        for (uint32_t i = 0; i < least(all->mcfg.count, all->mcfg.room); i++) {
            const struct acpi_pci_range *range = &all->mcfg.ranges[i];
            VISIT("mcfg.range", range->address, range->segment, range->first_bus, range->last_bus);
        }
        VISIT("mcfg.count", all->mcfg.count);
    }
    if (all->have_hpet) {
        REGISTER("hpet.registers", all->hpet.registers);
        VISIT("hpet.block", all->hpet.block_id, all->hpet.number, all->hpet.least_ticks,
              all->hpet.protection);
    }
    if (all->have_srat) {
        for (uint32_t i = 0; i < least(all->srat.count, all->srat.room); i++) {
            const struct acpi_cpu_domain *cpu = &all->srat.cpus[i];
            VISIT("srat.cpu", cpu->apic_id, cpu->domain);
        }
        VISIT("srat.count", all->srat.count);
    }
#undef REGISTER
#undef VISIT
}

/* A hash is enough to see that something is different. */
static void add_value(void *context, const char *what, const uint64_t *values, uint32_t count) {
    uint64_t *hash = context;
    if (strcmp(what, "table") == 0)
        count = 1; /* the letters */
    if (strcmp(what, "dsdt") == 0)
        count = 1; /* the address */
    for (const char *c = what; *c; c++)
        *hash = (*hash ^ (uint8_t)*c) * 0x100000001b3;
    for (uint32_t i = 0; i < count; i++) {
        for (int k = 0; k < 64; k += 8)
            *hash = (*hash ^ (uint8_t)(values[i] >> k)) * 0x100000001b3;
    }
}

uint64_t read_and_hash(struct fake *fake, struct everything *all) {
    uint64_t hash = 0xcbf29ce484222325;
    read_everything(&fake->memory, MACHINE_RSDP, all);
    visit_everything(all, add_value, &hash);
    return hash;
}
