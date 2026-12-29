/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The names of AML and how they are looked for. ACPI 5.3. */

#include "code.h"

/* Every loop over the children of a name ends, as each name is the child of one other and is put behind those
   that are there. Every loop upwards ends, as the parent of a name is before it in the list. */

uint32_t names_below(const struct aml_names *names, uint32_t parent, const uint8_t *letters) {
    uint32_t name = names->list[parent].first;
    while (name != AML_NONE && !same_letters((const char *)names->list[name].letters, (const char *)letters))
        name = names->list[name].next;
    return name;
}

/* An alias never names an alias. */
static uint32_t behind_alias(const struct aml_names *names, uint32_t name) {
    return name != AML_NONE && names->list[name].kind == AML_ALIAS ? names->list[name].target : name;
}

/* From where a path with a prefix begins. The root has no parent. */
static uint32_t begin(const struct aml_names *names, uint32_t from, const struct aml_path *path) {
    if (path->from_root)
        from = 0;
    for (uint8_t i = 0; i < path->up && from != AML_NONE; i++)
        from = names->list[from].parent;
    return from;
}

uint32_t names_find(const struct aml_names *names, uint32_t from, const struct aml_path *path) {
    uint32_t name = begin(names, from, path);
    if (name == AML_NONE || path->parts == 0)
        return name;
    if (path->parts == 1 && !path->from_root && path->up == 0) {
        uint32_t found = AML_NONE;
        for (; name != AML_NONE && found == AML_NONE; name = names->list[name].parent)
            found = names_below(names, name, path->letters);
        return behind_alias(names, found);
    }
    for (uint8_t i = 0; i < path->parts && name != AML_NONE; i++)
        name = behind_alias(names, names_below(names, name, path->letters + 4u * i));
    return name;
}

static uint32_t append(struct aml_names *names, uint32_t parent, const uint8_t *letters, enum aml_kind kind) {
    if (names->count >= names->room)
        return AML_NONE;
    uint32_t name = names->count++;
    names->list[name] = (struct aml_name){.kind = (uint8_t)kind,
                                          .parent = parent,
                                          .first = AML_NONE,
                                          .last = AML_NONE,
                                          .next = AML_NONE,
                                          .table = AML_NONE,
                                          .target = AML_NONE,
                                          .second = AML_NONE};
    for (int i = 0; i < 4; i++)
        names->list[name].letters[i] = letters[i];
    if (parent != AML_NONE) {
        struct aml_name *above = &names->list[parent];
        if (above->last == AML_NONE)
            above->first = name;
        else
            names->list[above->last].next = name;
        above->last = name;
    }
    return name;
}

uint32_t names_add(struct aml_names *names, uint32_t from, const struct aml_path *path, enum aml_kind kind,
                   bool conditional, enum acpi_problem *problem) {
    uint32_t parent = begin(names, from, path);
    for (uint8_t i = 0; i + 1 < path->parts && parent != AML_NONE; i++)
        parent = behind_alias(names, names_below(names, parent, path->letters + 4u * i));
    if (parent == AML_NONE) {
        *problem = ACPI_NO_NAME;
        return AML_NONE;
    }
    const uint8_t *letters = path->letters + 4u * (path->parts - 1u);
    uint32_t there = path->parts == 0 ? parent : names_below(names, parent, letters);
    *problem = ACPI_PROBLEMS;
    if (there == AML_NONE)
        return append(names, parent, letters, kind);
    struct aml_name *name = &names->list[there];
    /* What is there for certain takes the place of what may be there. Not an alias: it could then be the
       target of another one. */
    if (conditional || !name->conditional || kind == AML_ALIAS) {
        *problem = ACPI_TWICE;
        return AML_NONE;
    }
    name->kind = (uint8_t)kind;
    name->uncertain = true;
    name->arguments = name->flags = 0;
    name->target = name->second = AML_NONE;
    name->first_bit = name->bits = 0;
    return there;
}

/* ACPI 5.3.1 and 5.7. _OSI is a method that the system has to give; its code is in no table. */
bool names_start(struct aml_names *names, const struct acpi_table *tables, uint32_t count) {
    static const struct {
        char letters[5];
        uint8_t kind;
    } first[] = {
        {"\\___", AML_SCOPE}, {"_GPE", AML_SCOPE},  {"_PR_", AML_SCOPE}, {"_SB_", AML_DEVICE},
        {"_SI_", AML_SCOPE},  {"_TZ_", AML_DEVICE}, {"_REV", AML_VALUE}, {"_OS_", AML_VALUE},
        {"_GL_", AML_MUTEX},  {"_OSI", AML_METHOD},
    };
    names->count = 0;
    names->tables = tables;
    names->table_count = count;
    names->narrow = count > 0 && tables[0].revision < 2;
    for (size_t i = 0; i < sizeof first / sizeof *first; i++) {
        uint32_t name =
            append(names, i ? 0 : AML_NONE, (const uint8_t *)first[i].letters, (enum aml_kind)first[i].kind);
        if (name == AML_NONE)
            return false;
        if (first[i].kind == AML_METHOD)
            names->list[name].arguments = 1;
    }
    return true;
}

/* ACPI 20.2.5.2, FieldList. Every round takes at least one byte. */
bool names_add_fields(struct aml_names *names, struct aml_code *list, const struct aml_name *like,
                      struct acpi_remarks *remarks) {
    const struct acpi_table *table = &names->tables[list->table];
    struct aml_name field = *like;
    uint32_t bit = 0;
    while (list->at < list->end) {
        uint32_t start = list->at, bits = 0;
        uint8_t what = list->bytes[list->at++], access;
        enum acpi_problem problem = ACPI_PROBLEMS;
        bool right = true;
        switch (what) {
        case 0x00: /* bits without a name */
            right = code_length(list, &bits);
            break;
        case 0x01: /* another width of access from here on */
        case 0x03: /* the same with a length for the protocols that have one */
            right = code_byte(list, &access) && list->end - list->at >= (what == 0x01 ? 1u : 2u);
            if (right) {
                field.flags = (uint8_t)((field.flags & 0xf0) | (access & 0x0f));
                list->at += what == 0x01 ? 1 : 2;
            }
            break;
        case 0x02: { /* a connection, as a name or a buffer: not used here */
            struct aml_path path;
            struct aml_code block;
            uint8_t opcode;
            if (list->at < list->end && starts_name(list->bytes[list->at]))
                right = code_path(list, &path);
            else
                right = code_byte(list, &opcode) && opcode == CODE_BUFFER && code_block(list, &block);
            break;
        }
        default: {
            list->at--;
            struct aml_path path = {.letters = list->bytes + list->at, .letters_at = list->at, .parts = 1};
            right = starts_name(what) && what != CODE_ROOT && list->end - list->at > 4;
            if (!right)
                break;
            list->at += 4;
            right = code_length(list, &bits);
            if (!right)
                break;
            uint32_t name =
                names_add(names, list->scope, &path, (enum aml_kind)like->kind, like->conditional, &problem);
            if (name == AML_NONE && problem == ACPI_PROBLEMS)
                return false;
            if (name == AML_NONE) {
                if (!like->conditional)
                    remark_in(remarks, problem, table, start);
                break;
            }
            struct aml_name *added = &names->list[name];
            added->conditional = like->conditional;
            added->flags = field.flags;
            added->table = list->table;
            added->letters_at = path.letters_at;
            added->at = like->at;
            added->end = like->end;
            added->target = like->target;
            added->second = like->second;
            added->first_bit = bit;
            added->bits = bits;
        }
        }
        if (!right || bits > UINT32_MAX - bit) {
            remark_in(remarks, right ? ACPI_VALUE : ACPI_OPCODE, table, start);
            break;
        }
        bit += bits;
    }
    return true;
}

/* A path as it is written, turned into the form that is in the code. */
static bool write_path(const char *text, struct aml_path *path, uint8_t *letters, uint32_t room) {
    *path = (struct aml_path){.letters = letters};
    if (*text == '\\') {
        path->from_root = true;
        text++;
    }
    for (; *text == '^'; text++)
        path->up++;
    while (*text) {
        if (4u * path->parts + 4 > room)
            return false;
        for (uint32_t i = 0; i < 4; i++)
            letters[4u * path->parts + i] = (uint8_t)(*text && *text != '.' ? *text++ : '_');
        path->parts++;
        if (*text == '.')
            text++;
        else if (*text)
            return false;
    }
    return true;
}

uint32_t aml_find(const struct aml_names *names, uint32_t from, const char *path) {
    uint8_t letters[64];
    struct aml_path place;
    if (from >= names->count || !write_path(path, &place, letters, sizeof letters))
        return AML_NONE;
    return names_find(names, from, &place);
}

uint32_t aml_find_below(const struct aml_names *names, uint32_t parent, const char *letters) {
    if (parent >= names->count)
        return AML_NONE;
    return behind_alias(names, names_below(names, parent, (const uint8_t *)letters));
}
