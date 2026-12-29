/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The bytes of AML. ACPI 20.2. */

#include "code.h"

bool code_byte(struct aml_code *code, uint8_t *value) {
    if (code->at >= code->end)
        return false;
    *value = code->bytes[code->at++];
    return true;
}

bool code_opcode(struct aml_code *code, uint16_t *opcode) {
    uint32_t left = code->end - code->at;
    if (left == 0)
        return false;
    uint8_t first = code->bytes[code->at];
    if (first != CODE_EXTENDED) {
        *opcode = first;
        code->at++;
        return true;
    }
    if (left < 2)
        return false;
    *opcode = (uint16_t)(CODE_EXTENDED << 8 | code->bytes[code->at + 1]);
    code->at += 2;
    return true;
}

/* ACPI 20.2.4: the upper two bits say how many bytes follow. If none, the lower six are the value. */
bool code_length(struct aml_code *code, uint32_t *value) {
    if (code->at >= code->end)
        return false;
    uint8_t first = code->bytes[code->at];
    uint32_t more = first >> 6;
    if (code->end - code->at <= more)
        return false;
    uint32_t length = more ? first & 0x0f : first & 0x3f;
    for (uint32_t i = 1; i <= more; i++)
        length |= (uint32_t)code->bytes[code->at + i] << (8 * i - 4);
    code->at += 1 + more;
    *value = length;
    return true;
}

/* A length counts itself, but not the opcode before it. */
bool code_block(struct aml_code *code, struct aml_code *block) {
    uint32_t start = code->at, length;
    if (!code_length(code, &length))
        return false;
    uint32_t inside = code->at;
    code->at = start;
    if (length > code->end - start || length < inside - start)
        return false;
    *block = *code;
    block->at = inside;
    block->end = start + length;
    code->at = block->end;
    return true;
}

bool code_number(struct aml_code *code, uint64_t *value) {
    if (code->at >= code->end)
        return false;
    uint32_t size;
    switch (code->bytes[code->at]) {
    case CODE_ZERO:
    case CODE_ONE:
        *value = code->bytes[code->at++];
        return true;
    case CODE_ONES:
        *value = UINT64_MAX;
        code->at++;
        return true;
    case CODE_BYTE:
        size = 1;
        break;
    case CODE_WORD:
        size = 2;
        break;
    case CODE_DWORD:
        size = 4;
        break;
    case CODE_QWORD:
        size = 8;
        break;
    default:
        return false;
    }
    if (code->end - code->at <= size)
        return false;
    uint64_t number = 0;
    for (uint32_t i = 0; i < size; i++)
        number |= (uint64_t)code->bytes[code->at + 1 + i] << 8 * i;
    *value = number;
    code->at += 1 + size;
    return true;
}

bool code_string(struct aml_code *code, const uint8_t **bytes, uint32_t *length) {
    if (code->at >= code->end || code->bytes[code->at] != CODE_STRING)
        return false;
    for (uint32_t i = code->at + 1; i < code->end; i++) {
        if (code->bytes[i] == 0) {
            *bytes = code->bytes + code->at + 1;
            *length = i - code->at - 1;
            code->at = i + 1;
            return true;
        }
    }
    return false;
}

bool code_path(struct aml_code *code, struct aml_path *path) {
    uint32_t at = code->at;
    *path = (struct aml_path){0};
    if (at < code->end && code->bytes[at] == CODE_ROOT) {
        path->from_root = true;
        at++;
    }
    while (at < code->end && code->bytes[at] == CODE_PARENT && path->up < UINT8_MAX) {
        path->up++;
        at++;
    }
    if (at >= code->end)
        return false;
    uint8_t first = code->bytes[at];
    path->parts = 1;
    if (first == 0) {
        path->parts = 0;
        at++;
    } else if (first == CODE_TWO_NAMES) {
        path->parts = 2;
        at++;
    } else if (first == CODE_MANY_NAMES) {
        if (code->end - at < 2)
            return false;
        path->parts = code->bytes[at + 1];
        at += 2;
    }
    uint32_t size = 4u * path->parts;
    if (code->end - at < size)
        return false;
    path->letters = code->bytes + at;
    for (uint32_t i = 0; i < size; i++) {
        uint8_t letter = path->letters[i];
        bool digit = letter >= '0' && letter <= '9';
        if (!(letter >= 'A' && letter <= 'Z') && letter != '_' && (!digit || i % 4 == 0))
            return false;
    }
    code->at = at + size;
    path->letters_at = path->parts ? code->at - 4 : at;
    return true;
}

const char *code_arguments(uint16_t opcode) {
    switch (opcode) {
    case CODE_ZERO:
    case CODE_ONE:
    case CODE_ONES:
    case 0x60: /* Local0 to Local7 */
    case 0x61:
    case 0x62:
    case 0x63:
    case 0x64:
    case 0x65:
    case 0x66:
    case 0x67:
    case 0x68: /* Arg0 to Arg6 */
    case 0x69:
    case 0x6a:
    case 0x6b:
    case 0x6c:
    case 0x6d:
    case 0x6e:
    case 0x9f:   /* Continue */
    case 0xa3:   /* Noop */
    case 0xa5:   /* Break */
    case 0xcc:   /* BreakPoint */
    case 0x5b30: /* Revision */
    case 0x5b31: /* Debug */
    case 0x5b33: /* Timer */
        return "";
    case CODE_BYTE:
        return "b";
    case CODE_WORD:
        return "w";
    case CODE_DWORD:
        return "d";
    case CODE_QWORD:
        return "q";
    case CODE_STRING:
        return "s";
    case CODE_NAME:
        return "nt";
    case CODE_ALIAS:
        return "nn";
    case CODE_EXTERNAL:
        return "nbb";
    case CODE_SCOPE:
    case CODE_BUFFER:
    case CODE_PACKAGE:
    case CODE_VAR_PACKAGE:
    case CODE_METHOD:
    case CODE_IF:
    case CODE_ELSE:
    case CODE_WHILE:
    case CODE_FIELD:
    case CODE_DEVICE:
    case CODE_PROCESSOR:
    case CODE_POWER:
    case CODE_THERMAL:
    case CODE_INDEX_FIELD:
    case CODE_BANK_FIELD:
        return "p";
    case 0x70:   /* Store */
    case 0x80:   /* Not */
    case 0x81:   /* FindSetLeftBit */
    case 0x82:   /* FindSetRightBit */
    case 0x96:   /* ToBuffer */
    case 0x97:   /* ToDecimalString */
    case 0x98:   /* ToHexString */
    case 0x99:   /* ToInteger */
    case 0x5b28: /* FromBCD */
    case 0x5b29: /* ToBCD */
        return "tT";
    case CODE_COPY:
        return "tr";
    case 0x71: /* RefOf */
    case 0x8e: /* ObjectType */
        return "r";
    case 0x75:   /* Increment */
    case 0x76:   /* Decrement */
    case 0x5b24: /* Signal */
    case 0x5b26: /* Reset */
    case 0x5b27: /* Release */
    case 0x5b2a: /* Unload */
        return "T";
    case 0x72: /* Add */
    case 0x73: /* Concatenate */
    case 0x74: /* Subtract */
    case 0x77: /* Multiply */
    case 0x79: /* ShiftLeft */
    case 0x7a: /* ShiftRight */
    case 0x7b: /* And */
    case 0x7c: /* NAnd */
    case 0x7d: /* Or */
    case 0x7e: /* NOr */
    case 0x7f: /* XOr */
    case 0x84: /* ConcatenateResTemplate */
    case 0x85: /* Mod */
    case 0x88: /* Index */
    case 0x9c: /* ToString */
        return "ttT";
    case 0x78: /* Divide */
        return "ttTT";
    case 0x9e: /* Mid */
        return "tttT";
    case 0x86:   /* Notify */
    case 0x5b25: /* Wait */
        return "Tt";
    case 0x89: /* Match */
        return "tbtbtt";
    case CODE_CREATE_DWORD:
    case CODE_CREATE_WORD:
    case CODE_CREATE_BYTE:
    case CODE_CREATE_BIT:
    case CODE_CREATE_QWORD:
        return "ttn";
    case CODE_CREATE_FIELD:
        return "tttn";
    case 0x90: /* LAnd */
    case 0x91: /* LOr */
    case 0x93: /* LEqual */
    case 0x94: /* LGreater */
    case 0x95: /* LLess */
        return "tt";
    case 0x83: /* DerefOf */
    case 0x87: /* SizeOf */
    case 0x92: /* LNot */
    case CODE_RETURN:
    case 0x5b21: /* Stall */
    case 0x5b22: /* Sleep */
        return "t";
    case CODE_MUTEX:
        return "nb";
    case CODE_EVENT:
        return "n";
    case 0x5b12: /* CondRefOf */
        return "rT";
    case 0x5b1f: /* LoadTable */
        return "tttttt";
    case 0x5b20: /* Load */
        return "nT";
    case 0x5b23: /* Acquire */
        return "Tw";
    case 0x5b32: /* Fatal */
        return "bdt";
    case CODE_REGION:
        return "nbtt";
    case CODE_DATA_REGION:
        return "nttt";
    default:
        return NULL;
    }
}

static bool stop(struct code_fault *fault, enum acpi_problem problem, uint32_t at) {
    *fault = (struct code_fault){problem, at};
    return false;
}

/* One of the letters that code_arguments gives. */
static bool skip_argument(const struct aml_names *names, struct aml_code *code, char letter, uint32_t depth,
                          struct code_fault *fault) {
    uint32_t start = code->at, size = 0;
    struct aml_code block;
    struct aml_path path;
    const uint8_t *bytes;
    switch (letter) {
    case 'b':
        size = 1;
        break;
    case 'w':
        size = 2;
        break;
    case 'd':
        size = 4;
        break;
    case 'q':
        size = 8;
        break;
    case 's':
        code->at--; /* code_string looks at the opcode too */
        return code_string(code, &bytes, &size) || stop(fault, ACPI_ENTRY_OVER, start);
    case 'p':
        return code_block(code, &block) || stop(fault, ACPI_ENTRY_OVER, start);
    case 'n':
        return code_path(code, &path) || stop(fault, ACPI_OPCODE, start);
    case 'r':
        if (code->at < code->end && starts_name(code->bytes[code->at]))
            return code_path(code, &path) || stop(fault, ACPI_OPCODE, start);
        return code_skip(names, code, depth + 1, fault);
    default: /* a term. 0 for "nothing" is one byte, as the number 0 is */
        return code_skip(names, code, depth + 1, fault);
    }
    if (code->end - code->at < size)
        return stop(fault, ACPI_ENTRY_OVER, start);
    code->at += size;
    return true;
}

/* If a name comes next, the value of it does not stay what the table says. The names are not const behind the
   pointer in `names`. */
static void mark_stored(const struct aml_names *names, struct aml_code code) {
    struct aml_path path;
    if (code.at >= code.end || !starts_name(code.bytes[code.at]) || !code_path(&code, &path))
        return;
    uint32_t name = names_find(names, code.scope, &path);
    if (name != AML_NONE)
        names->list[name].uncertain = true;
}

/* Never goes deeper than AML_DEEPEST, and every round of a loop is an argument. Each term has at least one
   byte of its own, so all of it takes no more steps than the piece of code has bytes. */
bool code_skip(const struct aml_names *names, struct aml_code *code, uint32_t depth,
               struct code_fault *fault) {
    uint32_t start = code->at;
    if (depth >= AML_DEEPEST)
        return stop(fault, ACPI_TOO_DEEP, start);
    if (start >= code->end)
        return stop(fault, ACPI_ENTRY_OVER, start);
    if (starts_name(code->bytes[start])) {
        struct aml_path path;
        if (!code_path(code, &path))
            return stop(fault, ACPI_OPCODE, start);
        uint32_t name = names_find(names, code->scope, &path);
        if (name == AML_NONE)
            *fault = (struct code_fault){ACPI_NO_NAME, start};
        if (name == AML_NONE || names->list[name].kind != AML_METHOD)
            return true;
        for (uint8_t i = 0; i < names->list[name].arguments; i++)
            if (!code_skip(names, code, depth + 1, fault))
                return false;
        return true;
    }
    uint16_t opcode;
    const char *arguments = code_opcode(code, &opcode) ? code_arguments(opcode) : NULL;
    if (!arguments)
        return stop(fault, ACPI_OPCODE, start);
    for (; *arguments; arguments++) {
        if (*arguments == 'T' || (opcode == CODE_COPY && *arguments == 'r'))
            mark_stored(names, *code);
        if (!skip_argument(names, code, *arguments, depth, fault))
            return false;
    }
    return true;
}
