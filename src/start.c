/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Running AML, as the user of the library sees it, and what has to be run before a device is used. */

#include "machine.h"

const char *aml_end_text(enum aml_end end) {
    static const char *const texts[AML_ENDS] = {
        [AML_DONE] = "done",
        [AML_UNKNOWN] = "code that is not known here",
        [AML_WRONG] = "wrong code or a value that does not fit",
        [AML_NO_NAME] = "no such name",
        [AML_NO_VALUE] = "nothing was stored there",
        [AML_NO_REGISTER] = "no such register",
        [AML_NO_ROOM] = "not enough room",
        [AML_TOO_DEEP] = "nested too deep",
        [AML_TOO_LONG] = "too many steps",
        [AML_GONE] = "what it refers to is gone",
    };
    return end < AML_ENDS ? texts[end] : "unknown";
}

static struct run begin(struct aml_machine *machine) {
    struct run run = {.machine = machine,
                      .names = machine->names,
                      .values = (struct values *)(void *)machine->room,
                      .steps = machine->steps,
                      .slots = machine->names->room,
                      .lasting = UINT32_MAX,
                      .mask = machine->names->narrow ? UINT32_MAX : UINT64_MAX};
    machine->end = AML_DONE;
    machine->end_table = 0;
    machine->end_offset = 0;
    drop_to(&run, machine->names->room);
    return run;
}

/* Calls a method with numbers. What it returns is on top. A call that ended in the middle leaves nothing
   behind but what it had stored. */
static bool call_with(struct run *run, uint32_t name, const uint64_t *arguments, uint32_t count) {
    uint32_t at = top(run);
    for (uint32_t i = 0; i < count; i++)
        if (!push_number(run, arguments[i]))
            return false;
    bool done = run->names->list[name].kind == AML_METHOD ? run_call(run, name, count)
                : count                                   ? stop(run, AML_WRONG)
                                                          : run_push_name(run, name);
    if (!done) {
        run->slots = run->names->room;
        run->depth = 0;
        drop_to(run, at);
    }
    return done;
}

/* A call at the start: if it fails, the next one is tried. */
static bool call_below(struct aml_machine *machine, uint32_t place, const char *letters,
                       const uint64_t *arguments, uint32_t count, uint64_t *number) {
    uint32_t name = aml_find_below(machine->names, place, letters);
    if (name == AML_NONE)
        return false;
    struct run run = begin(machine);
    bool done = call_with(&run, name, arguments, count);
    if (done && number) {
        done = run_to_number(&run, top(&run) - 1, false);
        if (done)
            *number = root(&run, top(&run) - 1)->number;
    }
    if (!done)
        machine->ignored[machine->end]++;
    return done;
}

static uint32_t next_name(const struct aml_names *names, uint32_t name, bool below) {
    if (below && names->list[name].first != AML_NONE)
        return names->list[name].first;
    while (name != 0 && names->list[name].next == AML_NONE)
        name = names->list[name].parent;
    return name == 0 ? AML_NONE : names->list[name].next;
}

static bool is_device(const struct aml_names *names, uint32_t name) {
    uint8_t kind = names->list[name].kind;
    return kind == AML_DEVICE || kind == AML_PROCESSOR || kind == AML_THERMAL;
}

/* Tells the code that the registers of a space can be used now: _REG(space, 1) beside each region that is
   there below `place`. */
static bool connect(struct aml_machine *machine, uint32_t place, uint8_t space) {
    const uint64_t arguments[] = {space, 1};
    const struct aml_names *names = machine->names;
    uint32_t end = next_name(names, place, false);
    bool found = false;
    for (uint32_t name = place; name != end && name != AML_NONE; name = next_name(names, name, true))
        if (names->list[name].kind == AML_REGION && names->list[name].flags == space) {
            found |= names->list[name].parent == place;
            call_below(machine, names->list[name].parent, "_REG", arguments, 2, NULL);
        }
    return found;
}

enum { PRESENT = 1, FUNCTIONING = 8 };

/* An embedded controller is a device of its own, and it is told even if it has no region. As the reference
   does it: only one that is present, or below such a device. */
static void connect_embedded(struct aml_machine *machine) {
    const uint64_t arguments[] = {AML_EMBEDDED, 1};
    const struct aml_names *names = machine->names;
    for (uint32_t name = 0; name != AML_NONE;) {
        bool below = true, found = false;
        if (names->list[name].kind == AML_DEVICE) {
            struct run run = begin(machine);
            if (!run_says(&run, name, "_HID", "PNP0C09", &found) ||
                (!found && !run_says(&run, name, "_CID", "PNP0C09", &found)))
                machine->ignored[machine->end]++;
        }
        if (found) {
            uint64_t status = PRESENT;
            if (aml_find_below(names, name, "_STA") != AML_NONE)
                below =
                    call_below(machine, name, "_STA", NULL, 0, &status) && status & (PRESENT | FUNCTIONING);
            if (below && !connect(machine, name, AML_EMBEDDED))
                call_below(machine, name, "_REG", arguments, 2, NULL);
        }
        name = next_name(names, name, below);
    }
}

static bool has_space(const struct aml_machine *machine, uint8_t space) {
    for (uint32_t i = 0; i < machine->registers.space_count; i++)
        if (machine->registers.spaces[i] == space)
            return true;
    return false;
}

static bool has_init_below(const struct aml_names *names, uint32_t device) {
    uint32_t end = next_name(names, device, false);
    for (uint32_t name = device; name != end && name != AML_NONE; name = next_name(names, name, true))
        if (is_device(names, name) && aml_find_below(names, name, "_INI") != AML_NONE)
            return true;
    return false;
}

/* The order was tried with acpiexec, see tests/asl/run/order.asl. */
static void start_devices(struct aml_machine *machine) {
    const struct aml_names *names = machine->names;
    uint32_t sb = aml_find_below(names, 0, "_SB_");
    call_below(machine, 0, "_INI", NULL, 0, NULL);
    call_below(machine, sb, "_INI", NULL, 0, NULL);
    if (has_space(machine, AML_PCI))
        connect(machine, 0, AML_PCI);
    for (uint32_t name = names->list[0].first; name != AML_NONE;) {
        uint64_t status = PRESENT | FUNCTIONING;
        bool below = true, known = true;
        if (is_device(names, name)) {
            below = has_init_below(names, name);
            if (below && aml_find_below(names, name, "_STA") != AML_NONE)
                known = call_below(machine, name, "_STA", NULL, 0, &status);
            if (below && known && !(status & PRESENT))
                below = status & FUNCTIONING;
            if (below && known && status & PRESENT && name != sb)
                call_below(machine, name, "_INI", NULL, 0, NULL);
        }
        name = next_name(names, name, below);
    }
}

enum aml_end aml_start(struct aml_machine *machine, const struct acpi_table *tables, uint32_t count) {
    uint32_t head = (sizeof(struct values) + 7) & ~7u;
    struct aml_names *names = machine->names;
    machine->deepest = 0;
    for (uint32_t i = 0; i < AML_ENDS; i++)
        machine->ignored[i] = 0;
    struct values *values = (struct values *)(void *)machine->room;
    machine->end = AML_NO_ROOM;
    /* What is left after the names is shared: one part in 8 for the stack. */
    uint64_t roots = (uint64_t)names->room * sizeof(struct value) + head;
    uint32_t stack =
        roots > machine->room_size ? 0 : (uint32_t)(machine->room_size - roots) / 8 / sizeof(struct value);
    if (stack < SLOTS || !names_start(names, tables, count) ||
        !values_start(values, machine->room + head, machine->room_size - head, names->room + stack)) {
        names->count = 0; /* nothing can be run */
        return machine->end;
    }
    for (uint32_t i = 0; i < names->room; i++)
        values->roots[i] = (struct value){.kind = VALUE_NONE};
    values->root_count = names->room;
    struct run run = begin(machine);
    *root(&run, aml_find_below(names, 0, "_REV")) = (struct value){.kind = VALUE_NUMBER, .number = 2};
    static const char system[] = "Microsoft Windows NT";
    if (!push_object(&run, VALUE_STRING, sizeof system - 1))
        return machine->end;
    for (uint32_t i = 0; i + 1 < sizeof system; i++)
        bytes_of(&run, names->room)[i] = (uint8_t)system[i];
    *root(&run, aml_find_below(names, 0, "_OS_")) = *root(&run, names->room);
    for (uint32_t i = 0; i < count; i++) {
        run = begin(machine);
        run.loading = run.open = true;
        for (uint32_t k = 0; k < SLOTS; k++) /* the reference lets a table have locals too */
            if (!push(&run, (struct value){.kind = VALUE_NONE}))
                return machine->end;
        begin_call(&run, 0);
        struct aml_code code = {.bytes = tables[i].bytes, .at = 36, .end = tables[i].length, .table = i};
        enum flow flow = code.end < code.at ? FLOW_BREAK : run_block(&run, &code);
        if (flow == FLOW_BREAK || flow == FLOW_CONTINUE)
            stop(&run, AML_WRONG);
        if (machine->end != AML_DONE) {
            if (machine->end == AML_NO_ROOM || machine->end == AML_TOO_DEEP || machine->end == AML_TOO_LONG)
                return machine->end;
            machine->ignored[machine->end]++;
        }
    }
    for (uint32_t name = 0; name < names->count; name++) {
        run = begin(machine);
        run.open = true;
        if (names->list[name].kind == AML_VALUE && run.values->roots[name].kind == VALUE_PACKAGE &&
            !run_resolve(&run, name)) {
            machine->ignored[machine->end]++;
        }
    }
    if (has_space(machine, AML_EMBEDDED))
        connect_embedded(machine);
    for (uint32_t i = 0; i < machine->registers.space_count; i++)
        if (machine->registers.spaces[i] > AML_EMBEDDED)
            connect(machine, 0, machine->registers.spaces[i]);
    start_devices(machine);
    return machine->end = AML_DONE;
}

/* False if it is nothing that the caller can use. */
static bool give(struct aml_machine *machine, const struct value *value, struct aml_result *result) {
    const struct values *values = (const struct values *)(const void *)machine->room;
    *result = (struct aml_result){.type = AML_NUMBER, .number = value->number, .name = AML_NONE};
    if (value->kind == VALUE_NUMBER)
        return true;
    /* No call is running any more, so only what stays is there. */
    if (value->kind == VALUE_SLOT || (value->kind == VALUE_NAME && value->number != 0)) {
        machine->end = AML_GONE;
        return false;
    }
    if (value->kind == VALUE_NAME) {
        result->name = value->object;
        return true;
    }
    if (!is_data(value->kind))
        return false;
    result->type = value->kind == VALUE_STRING   ? AML_STRING
                   : value->kind == VALUE_BUFFER ? AML_BUFFER
                                                 : AML_PACKAGE;
    result->number = values_size(values, value);
    result->value = value->object;
    if (value->kind != VALUE_PACKAGE) {
        result->bytes = values_bytes(values, value);
        result->length = (uint32_t)result->number;
    }
    return true;
}

bool aml_run(struct aml_machine *machine, uint32_t name, const uint64_t *arguments, uint32_t count,
             struct aml_result *result) {
    machine->end = AML_NO_NAME;
    if (name >= machine->names->count)
        return false;
    struct run run = begin(machine);
    if (!call_with(&run, name, arguments, count))
        return false;
    return give(machine, root(&run, top(&run) - 1), result);
}

bool aml_element(struct aml_machine *machine, const struct aml_result *package, uint32_t index,
                 struct aml_result *result) {
    const struct values *values = (const struct values *)(const void *)machine->room;
    struct value value = {.kind = VALUE_PACKAGE, .object = package->value};
    if (package->type != AML_PACKAGE || index >= values_size(values, &value))
        return false;
    value = values_element(values, &value, index);
    return give(machine, &value, result);
}

/* As acpi_off_by_names: one number has both values. */
bool acpi_off_by_running(struct aml_machine *machine, struct acpi_off *off) {
    struct aml_result package, first, second;
    uint32_t name = aml_find(machine->names, 0, "\\_S5_");
    if (!aml_run(machine, name, NULL, 0, &package) || !aml_element(machine, &package, 0, &first) ||
        first.type != AML_NUMBER || first.name != AML_NONE)
        return false;
    second = (struct aml_result){.type = AML_NUMBER, .number = first.number >> 8, .name = AML_NONE};
    if (package.number > 1 &&
        (!aml_element(machine, &package, 1, &second) || second.type != AML_NUMBER || second.name != AML_NONE))
        return false;
    const struct aml_name *from = &machine->names->list[name];
    *off = (struct acpi_off){.table = machine->names->tables[from->table].address,
                             .offset = from->letters_at,
                             .pm1a = (uint8_t)first.number,
                             .pm1b = (uint8_t)second.number};
    return true;
}
