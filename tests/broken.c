/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The tables of QEMU, changed on purpose. For every change the library reads the whole machine again and what
   it says is compared with what it said before. The same changes in every run. Output, one line for each
   machine, table, kind of change and checksum:

     cases      how many
     same       the same values as before, no remark
     remarked   the same values as before, and a remark
     noticed    other values, or none, and a remark
     unnoticed  other values, or none, and no remark

   A checksum is "left" as it was, or made "right" again after the change. The FACS has "none".
   After that, for changes that go unnoticed although the checksum was not left wrong:
     unnoticed-value  which value is another one, over all kinds of changes; "table" if the whole table is
   gone. A case with several wrong values counts for each of them. unnoticed-at     at which offsets a single
   changed byte goes unnoticed

   Values are those of read_and_hash in fake.h. A table that is not found any more because its letters are
   changed counts as unnoticed: whether a machine has to have it is not known to the library. */

#include "fake.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MOST_FILES 10
#define MOST_ENTRIES 600
#define MOST_BYTES 8192
#define RANDOM_CASES 4000

#define MOST_VALUES 40

/* All lines of visit_everything with one name. */
struct value {
    const char *name;
    uint64_t hash;
};

struct values {
    struct value list[MOST_VALUES];
    uint32_t count;
};

enum outcome { SAME, REMARKED, NOTICED, UNNOTICED, OUTCOMES };

struct target {
    const char *machine;
    char name[5];
    struct fake *fake;
    struct piece *piece;
    const uint8_t *bytes; /* as they are in QEMU */
    uint32_t size;
    uint64_t before;               /* what the library says about the machine without a change */
    const char *kind;              /* of the change that is counted now */
    uint32_t counts[2][OUTCOMES];  /* with the checksum left, and right */
    bool unnoticed_at[MOST_BYTES]; /* by a single byte, with a right checksum */
    const struct values *values;   /* without a change */
    uint32_t wrong[MOST_VALUES];   /* how often each of them was another one, unnoticed */
    uint32_t views, view_bytes;    /* the most that one case took */
};

static struct everything all;
static uint64_t total[OUTCOMES], total_cases;

static bool is(const struct target *target, const char *name) { return strcmp(target->name, name) == 0; }

static struct value *find_value(struct values *values, const char *name) {
    for (uint32_t i = 0; i < values->count; i++) {
        if (strcmp(values->list[i].name, name) == 0)
            return &values->list[i];
    }
    if (values->count == MOST_VALUES)
        abort();
    values->list[values->count] = (struct value){.name = name, .hash = 1};
    return &values->list[values->count++];
}

static void add_by_name(void *context, const char *what, const uint64_t *values, uint32_t count) {
    add_value(&find_value(context, what)->hash, what, values, count);
}

/* What is another value than before. The numbers of entries say nothing that the entries do not say. */
static void count_wrong(struct target *target) {
    struct values now = {0};
    visit_everything(&all, add_by_name, &now);
    for (uint32_t i = 0; i < target->values->count; i++) {
        const struct value *before = &target->values->list[i];
        if (strstr(before->name, ".count") || find_value(&now, before->name)->hash == before->hash)
            continue;
        target->wrong[i]++;
        if (strcmp(before->name, "table") == 0)
            return; /* the first one of all, everything else is gone with it */
    }
}

static enum outcome one_case(struct target *target, const uint8_t *bytes, uint32_t size) {
    struct piece whole = *target->piece;
    uint8_t *copy = malloc(size + 1u);
    if (!copy)
        abort();
    memcpy(copy, bytes, size);
    target->piece->bytes = copy;
    target->piece->size = size;
    bool same = read_and_hash(target->fake, &all) == target->before;
    enum outcome outcome = all.remarks.count == 0 ? (same ? SAME : UNNOTICED) : (same ? REMARKED : NOTICED);
    if (target->fake->view_count > target->views)
        target->views = target->fake->view_count;
    if (target->fake->viewed > target->view_bytes)
        target->view_bytes = (uint32_t)target->fake->viewed;
    fake_forget(target->fake);
    *target->piece = whole;
    free(copy);
    return outcome;
}

/* The change with both checksums. Returns the outcome with the right one. */
static enum outcome try(struct target *target, uint8_t *bytes, uint32_t size) {
    bool unchanged = size == target->size && memcmp(bytes, target->bytes, size) == 0;
    if (unchanged)
        return SAME;
    enum outcome outcome = one_case(target, bytes, size);
    target->counts[0][outcome]++;
    if (is(target, "FACS")) {
        if (outcome == UNNOTICED)
            count_wrong(target);
        return outcome;
    }
    repair_sums(target->name, bytes, size);
    if (size == target->size && memcmp(bytes, target->bytes, size) == 0)
        return SAME; /* only the checksum itself had been changed */
    outcome = one_case(target, bytes, size);
    target->counts[1][outcome]++;
    if (outcome == UNNOTICED)
        count_wrong(target);
    return outcome;
}

static void begin(struct target *target, const char *kind) {
    target->kind = kind;
    memset(target->counts, 0, sizeof target->counts);
}

static void end(struct target *target) {
    static const char *const sums[] = {"left", "right"};
    for (int right = 0; right < 2; right++) {
        const uint32_t *counts = target->counts[right];
        uint32_t cases = counts[SAME] + counts[REMARKED] + counts[NOTICED] + counts[UNNOTICED];
        if (cases == 0)
            continue;
        printf("%-10s %-5s %-12s %-5s %7u %7u %8u %7u %9u\n", target->machine, target->name, target->kind,
               is(target, "FACS") ? "none" : sums[right], cases, counts[SAME], counts[REMARKED],
               counts[NOTICED], counts[UNNOTICED]);
        for (int i = 0; i < OUTCOMES; i++)
            total[i] += counts[i];
        total_cases += cases;
    }
}

/* Each byte in turn: each bit the other way round, all bits 0, all bits 1. */
static void each_byte(struct target *target) {
    uint8_t bytes[MOST_BYTES];
    begin(target, "byte");
    for (uint32_t at = 0; at < target->size; at++) {
        for (int change = 0; change < 10; change++) {
            uint8_t old = target->bytes[at];
            uint8_t new = change < 8 ? old ^ (uint8_t)(1 << change) : change == 8 ? 0 : 0xff;
            uint8_t bits = old ^ new;
            if (change >= 8 && (bits & (bits - 1)) == 0)
                continue; /* no change, or one that was a single bit */
            memcpy(bytes, target->bytes, target->size);
            bytes[at] = new;
            if (try(target, bytes, target->size) == UNNOTICED)
                target->unnoticed_at[at] = true;
        }
    }
    end(target);
}

/* The memory ends at every length, the table still says the whole one. */
static void each_cut(struct target *target) {
    uint8_t bytes[MOST_BYTES];
    begin(target, "cut");
    for (uint32_t size = 0; size < target->size; size++) {
        memcpy(bytes, target->bytes, size);
        target->counts[0][one_case(target, bytes, size)]++;
    }
    end(target);
}

/* The table says every length from 0 to a bit more than there is, and some large ones. */
static void each_length(struct target *target) {
    static const uint32_t large[] = {0xffff,     0x10000,    0xffffff,   0x7fffffff,
                                     0x80000000, 0xfffffff0, 0xfffffffe, 0xffffffff};
    uint8_t bytes[MOST_BYTES];
    uint32_t at = is(target, "RSDP") ? 20 : 4;
    if (target->size < at + 4)
        return;
    begin(target, "length");
    for (uint32_t i = 0; i < target->size + 16 + sizeof large / sizeof *large; i++) {
        memcpy(bytes, target->bytes, target->size);
        put32(bytes + at, i < target->size + 16 ? i : large[i - target->size - 16]);
        try(target, bytes, target->size);
    }
    end(target);
}

struct entry {
    uint32_t at;
    uint32_t size;
};

/* Where the entries are, by the original table, not by the library. */
static uint32_t list_entries(const struct target *target, struct entry *entries) {
    uint32_t count = 0, at = 36, size = 0;
    bool say_length = is(target, "APIC") || is(target, "SRAT");
    if (is(target, "RSDT"))
        size = 4;
    else if (is(target, "XSDT"))
        size = 8;
    else if (is(target, "MCFG"))
        at = 44, size = 16;
    else if (is(target, "APIC"))
        at = 44;
    else if (is(target, "SRAT"))
        at = 48;
    else
        return 0;
    for (; at < target->size && count < MOST_ENTRIES; at += entries[count++].size)
        entries[count] = (struct entry){.at = at, .size = say_length ? target->bytes[at + 1] : size};
    return count;
}

static void each_entry(struct target *target) {
    static struct entry entries[MOST_ENTRIES];
    uint8_t bytes[MOST_BYTES + 256];
    uint32_t count = list_entries(target, entries);
    if (count == 0)
        return;
    if (is(target, "APIC") || is(target, "SRAT")) {
        begin(target, "entry-length");
        for (uint32_t i = 0; i < count; i++) {
            const uint32_t lengths[] = {
                0, 1, 2, entries[i].size - 1, entries[i].size + 1, entries[i].size * 2, 255};
            for (size_t k = 0; k < sizeof lengths / sizeof *lengths; k++) {
                memcpy(bytes, target->bytes, target->size);
                bytes[entries[i].at + 1] = (uint8_t)lengths[k];
                try(target, bytes, target->size);
            }
        }
        end(target);
        begin(target, "entry-type");
        for (uint32_t i = 0; i < count; i++) {
            for (uint32_t type = 0; type < 20; type++) {
                memcpy(bytes, target->bytes, target->size);
                bytes[entries[i].at] = (uint8_t)(type == 17   ? 127
                                                 : type == 18 ? 128
                                                 : type == 19 ? 255
                                                              : type);
                try(target, bytes, target->size);
            }
        }
        end(target);
    }
    begin(target, "entry-gone");
    for (uint32_t i = 0; i < count; i++) {
        uint32_t after = entries[i].at + entries[i].size;
        memcpy(bytes, target->bytes, entries[i].at);
        memcpy(bytes + entries[i].at, target->bytes + after, target->size - after);
        put32(bytes + 4, target->size - entries[i].size);
        try(target, bytes, target->size - entries[i].size);
    }
    end(target);
    begin(target, "entry-twice");
    for (uint32_t i = 0; i < count; i++) {
        uint32_t after = entries[i].at + entries[i].size;
        memcpy(bytes, target->bytes, after);
        memcpy(bytes + after, target->bytes + entries[i].at, target->size - entries[i].at);
        put32(bytes + 4, target->size + entries[i].size);
        try(target, bytes, target->size + entries[i].size);
    }
    end(target);
}

/* Each address in the table, set to places that are special. */
static void each_address(struct target *target) {
    struct entry fields[MOST_FILES + 4];
    uint32_t count = 0;
    uint8_t bytes[MOST_BYTES];
    if (is(target, "RSDP")) {
        fields[count++] = (struct entry){16, 4};
        fields[count++] = (struct entry){24, 8};
    } else if (is(target, "RSDT") || is(target, "XSDT")) {
        count = list_entries(target, fields);
    } else if (is(target, "FACP")) {
        fields[count++] = (struct entry){36, 4};
        fields[count++] = (struct entry){40, 4};
        fields[count++] = (struct entry){132, 8};
        fields[count++] = (struct entry){140, 8};
    } else if (is(target, "MCFG") || is(target, "HPET")) {
        fields[count++] = (struct entry){44, 8};
    } else if (is(target, "APIC")) {
        fields[count++] = (struct entry){36, 4};
    } else {
        return;
    }
    begin(target, "address");
    for (uint32_t i = 0; i < count; i++) {
        if (fields[i].at + fields[i].size > target->size)
            continue;
        uint64_t places[MOST_FILES + 16];
        uint32_t place_count = 0;
        places[place_count++] = 0;
        places[place_count++] = 1;
        places[place_count++] = 0x12345000; /* nothing there */
        places[place_count++] = UINT32_MAX;
        places[place_count++] = UINT64_MAX;
        places[place_count++] = UINT64_MAX - 35;
        for (uint32_t k = 0; k < target->fake->piece_count; k++)
            places[place_count++] = target->fake->pieces[k].address;
        places[place_count++] = target->piece->address + 1;
        for (uint32_t k = 0; k < place_count; k++) {
            memcpy(bytes, target->bytes, target->size);
            if (fields[i].size == 8)
                put64(bytes + fields[i].at, places[k]);
            else if (places[k] <= UINT32_MAX)
                put32(bytes + fields[i].at, (uint32_t)places[k]);
            else
                continue;
            try(target, bytes, target->size);
        }
    }
    end(target);
}

/* One to eight bytes changed at random, from a seed that is always the same. */
static void at_random(struct target *target) {
    uint8_t bytes[MOST_BYTES];
    uint64_t state = 0x9e3779b97f4a7c15;
    begin(target, "random");
    for (uint32_t i = 0; i < RANDOM_CASES; i++) {
        memcpy(bytes, target->bytes, target->size);
        uint32_t changes = 1 + i % 8;
        for (uint32_t k = 0; k < changes; k++) {
            state ^= state << 13;
            state ^= state >> 7;
            state ^= state << 17;
            bytes[(state >> 8) % target->size] = (uint8_t)state;
        }
        try(target, bytes, target->size);
    }
    end(target);
}

static void print_wrong(const struct target *target) {
    for (uint32_t i = 0; i < target->values->count; i++) {
        if (target->wrong[i] != 0)
            printf("unnoticed-value %s %s %s %u\n", target->machine, target->name,
                   target->values->list[i].name, target->wrong[i]);
    }
}

static void print_unnoticed(const struct target *target) {
    bool any = false;
    for (uint32_t at = 0; at < target->size; at++) {
        if (!target->unnoticed_at[at] || (at > 0 && target->unnoticed_at[at - 1]))
            continue;
        uint32_t last = at;
        while (last + 1 < target->size && target->unnoticed_at[last + 1])
            last++;
        if (!any)
            printf("unnoticed-at %s %s", target->machine, target->name);
        any = true;
        if (last == at)
            printf(" %u", at);
        else
            printf(" %u-%u", at, last);
    }
    if (any)
        putchar('\n');
}

struct machine {
    const char *name;
    const char *files[MOST_FILES];
    const char *targets[MOST_FILES];
    bool old;
};

static const struct machine machines[] = {
    {.name = "pc",
     .files = {"pc/FACP", "pc/APIC.cphp", "pc/HPET", "pc/SRAT.cphp", "pc/WAET", "pc/FACS", "pc/DSDT.cphp"},
     .targets = {"RSDP", "RSDT", "FACP", "APIC"},
     .old = true},
    {.name = "q35",
     .files = {"q35/FACP", "q35/APIC.cphp", "q35/HPET", "q35/SRAT.cphp", "q35/MCFG", "q35/WAET", "q35/FACS",
               "q35/DSDT.cphp"},
     .targets = {"RSDP", "RSDT", "XSDT", "FACP", "FACS", "APIC", "SRAT", "MCFG", "HPET"}},
    {.name = "q35-260", .files = {"q35/APIC.thread-count2"}, .targets = {"APIC"}},
};

static struct piece *find_piece(struct fake *fake, const char *name) {
    for (uint32_t i = 0; i < fake->piece_count; i++) {
        const char *letters = strcmp(name, "RSDP") == 0 ? "RSD " : name;
        if (memcmp(fake->pieces[i].bytes, letters, 4) == 0)
            return &fake->pieces[i];
    }
    fprintf(stderr, "broken: no %s\n", name);
    exit(1);
}

static struct target targets[32];

int main(int count, char **arguments) {
    if (count < 2) {
        fputs("usage: broken <folder with the tables of QEMU> [machine]\n", stderr);
        return 1;
    }
    alarm(600); /* a loop without an end is a failure too */
    printf("%-10s %-5s %-12s %-5s %7s %7s %8s %7s %9s\n", "machine", "table", "change", "sum", "cases",
           "same", "remarked", "noticed", "unnoticed");
    uint32_t target_count = 0;
    static struct values values[sizeof machines / sizeof *machines];
    for (size_t m = 0; m < sizeof machines / sizeof *machines; m++) {
        const struct machine *machine = &machines[m];
        struct file files[MOST_FILES];
        uint32_t file_count = 0;
        static struct fake fake;
        if (count > 2 && strcmp(arguments[2], machine->name) != 0)
            continue;
        for (; file_count < MOST_FILES && machine->files[file_count]; file_count++) {
            char path[512];
            snprintf(path, sizeof path, "%s/%s", arguments[1], machine->files[file_count]);
            if (!file_read(&files[file_count], path)) {
                fprintf(stderr, "broken: cannot read %s\n", path);
                return 1;
            }
        }
        fake_start(&fake);
        fake_machine(&fake, files, file_count, machine->old);
        uint64_t before = read_and_hash(&fake, &all);
        visit_everything(&all, add_by_name, &values[m]);
        fake_forget(&fake);
        if (all.remarks.count != 0) {
            fprintf(stderr, "broken: a remark on %s without a change\n", machine->name);
            return 1;
        }
        for (uint32_t t = 0; t < MOST_FILES && machine->targets[t]; t++) {
            struct target *target = &targets[target_count++];
            target->machine = machine->name;
            memcpy(target->name, machine->targets[t], 4);
            target->fake = &fake;
            target->piece = find_piece(&fake, target->name);
            target->bytes = target->piece->bytes;
            target->size = target->piece->size;
            target->before = before;
            target->values = &values[m];
            if (target->size > MOST_BYTES)
                abort();
            each_byte(target);
            each_cut(target);
            each_length(target);
            each_address(target);
            each_entry(target);
            at_random(target);
            fflush(stdout);
        }
        fake_end(&fake);
        while (file_count > 0)
            free(files[--file_count].bytes);
    }
    printf("%-10s %-5s %-12s %-5s %7" PRIu64 " %7" PRIu64 " %8" PRIu64 " %7" PRIu64 " %9" PRIu64 "\n", "all",
           "all", "all", "all", total_cases, total[SAME], total[REMARKED], total[NOTICED], total[UNNOTICED]);
    for (size_t m = 0; m < sizeof machines / sizeof *machines; m++) {
        if (count > 2 && strcmp(arguments[2], machines[m].name) != 0)
            continue;
        printf("files %s", machines[m].name);
        for (int i = 0; i < MOST_FILES && machines[m].files[i]; i++)
            printf(" %s", machines[m].files[i]);
        putchar('\n');
    }
    for (uint32_t t = 0; t < target_count; t++)
        print_wrong(&targets[t]);
    for (uint32_t t = 0; t < target_count; t++)
        print_unnoticed(&targets[t]);
    for (uint32_t t = 0; t < target_count; t++)
        printf("most-views %s %s %u views %u bytes\n", targets[t].machine, targets[t].name, targets[t].views,
               targets[t].view_bytes);
    return 0;
}
