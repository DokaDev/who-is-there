/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Values of AML: copies and conversions. */

#include "machine.h"

/* An object of its own, with everything in it. A package can have itself inside, then the depth or the steps
   end it. */
bool run_copy(struct run *run, uint32_t at) {
    if (!is_data(root(run, at)->kind))
        return true;
    if (!enter(run) || !push_object(run, (enum value_kind)root(run, at)->kind, size_of(run, at)))
        return false;
    uint32_t new = top(run) - 1, size = size_of(run, at);
    if (root(run, at)->kind != VALUE_PACKAGE) {
        for (uint32_t i = 0; i < size; i++)
            bytes_of(run, new)[i] = bytes_of(run, at)[i];
    } else {
        for (uint32_t i = 0; i < size; i++) {
            if (!spend(run) || !push(run, values_element(run->values, root(run, at), i)) ||
                !run_copy(run, new + 1))
                return false;
            values_elements(run->values, root(run, new))[i] = *root(run, new + 1);
            drop_to(run, new + 1);
        }
    }
    *root(run, at) = *root(run, new);
    drop_to(run, new);
    run->depth--;
    return true;
}

static int digit_of(uint8_t letter, int base) {
    int digit = letter >= '0' && letter <= '9'   ? letter - '0'
                : letter >= 'a' && letter <= 'f' ? letter - 'a' + 10
                : letter >= 'A' && letter <= 'F' ? letter - 'A' + 10
                                                 : 16;
    return digit < base ? digit : -1;
}

/* A string as a number, up to the first letter that is no digit or makes it too large. If nothing asks for
   the conversion it is in base 16; ToInteger takes base 10, or 16 after 0x. */
static uint64_t number_in(const uint8_t *text, uint32_t length, bool asked, uint64_t most) {
    uint32_t i = 0;
    int base = asked ? 10 : 16;
    while (i < length && (text[i] == ' ' || text[i] == '\t'))
        i++;
    if (length - i >= 2 && text[i] == '0' && (text[i + 1] == 'x' || text[i + 1] == 'X')) {
        base = 16;
        i += 2;
    }
    uint64_t number = 0;
    for (; i < length && digit_of(text[i], base) >= 0; i++) {
        uint64_t digit = (uint64_t)digit_of(text[i], base);
        if (number > (most - digit) / (uint64_t)base)
            break;
        number = number * (uint64_t)base + digit;
    }
    return number;
}

bool run_to_number(struct run *run, uint32_t at, bool asked) {
    struct value *value = root(run, at);
    uint64_t number = 0;
    if (value->kind == VALUE_NUMBER)
        return true;
    if (value->kind == VALUE_NONE)
        return stop(run, AML_NO_VALUE);
    if (value->kind != VALUE_STRING && value->kind != VALUE_BUFFER)
        return stop(run, AML_WRONG);
    const uint8_t *bytes = bytes_of(run, at);
    uint32_t size = size_of(run, at), most = run->mask == UINT64_MAX ? 8 : 4;
    if (value->kind == VALUE_STRING) {
        number = number_in(bytes, size, asked, run->mask);
    } else {
        if (size == 0)
            return stop(run, AML_WRONG);
        for (uint32_t i = 0; i < size && i < most; i++)
            number |= (uint64_t)bytes[i] << 8 * i;
    }
    *value = (struct value){.kind = VALUE_NUMBER, .number = number & run->mask};
    return true;
}

bool run_to_buffer(struct run *run, uint32_t at) {
    struct value value = *root(run, at);
    if (value.kind == VALUE_BUFFER)
        return true;
    if (value.kind != VALUE_NUMBER && value.kind != VALUE_STRING)
        return stop(run, value.kind == VALUE_NONE ? AML_NO_VALUE : AML_WRONG);
    /* A string takes the 0 at its end with it. */
    uint32_t size = value.kind == VALUE_STRING ? size_of(run, at) + 1 : run->mask == UINT64_MAX ? 8 : 4;
    if (!push_object(run, VALUE_BUFFER, size))
        return false;
    uint8_t *to = bytes_of(run, top(run) - 1);
    if (value.kind == VALUE_NUMBER)
        for (uint32_t i = 0; i < size; i++)
            to[i] = (uint8_t)(value.number >> 8 * i);
    else
        for (uint32_t i = 0; i + 1 < size; i++)
            to[i] = bytes_of(run, at)[i];
    return replace(run, at);
}

/* A number as text, at most 20 letters. Returns how many. */
static uint32_t write_number(uint8_t *to, uint64_t number, enum text form, uint32_t digits) {
    static const char letters[] = "0123456789ABCDEF";
    uint8_t reversed[20];
    uint32_t count = 0, base = form == TEXT_DECIMAL ? 10 : 16;
    do {
        reversed[count++] = (uint8_t)letters[number % base];
        number /= base;
    } while (number || count < digits);
    for (uint32_t i = 0; i < count; i++)
        to[i] = reversed[count - 1 - i];
    return count;
}

bool run_to_string(struct run *run, uint32_t at, enum text form) {
    struct value value = *root(run, at);
    if (value.kind == VALUE_STRING)
        return true;
    if (value.kind != VALUE_NUMBER && value.kind != VALUE_BUFFER)
        return stop(run, value.kind == VALUE_NONE ? AML_NO_VALUE : AML_WRONG);
    uint8_t text[24];
    uint32_t length = 0, wide = run->mask == UINT64_MAX ? 16 : 8;
    if (value.kind == VALUE_NUMBER) {
        if (form == TEXT_HEX) {
            text[length++] = '0';
            text[length++] = 'x';
        }
        length += write_number(text + length, value.number, form, form == TEXT_IMPLICIT ? wide : 1);
        if (!push_object(run, VALUE_STRING, length))
            return false;
        for (uint32_t i = 0; i < length; i++)
            bytes_of(run, top(run) - 1)[i] = text[i];
    } else {
        /* Two rounds: how long it gets, then the text. */
        uint32_t size = size_of(run, at);
        for (int round = 0; round < 2; round++) {
            uint32_t end = 0;
            for (uint32_t i = 0; i < size; i++) {
                uint32_t count = 0;
                if (i)
                    text[count++] = form == TEXT_IMPLICIT ? ' ' : ',';
                if (form != TEXT_DECIMAL) {
                    text[count++] = '0';
                    text[count++] = 'x';
                }
                count += write_number(text + count, bytes_of(run, at)[i], form, form == TEXT_DECIMAL ? 1 : 2);
                for (uint32_t k = 0; round && k < count; k++)
                    bytes_of(run, top(run) - 1)[end + k] = text[k];
                end += count;
            }
            if (!round && !push_object(run, VALUE_STRING, end))
                return false;
        }
    }
    return replace(run, at);
}

/* Less than 0, 0 or more. The second gets the type of the first. */
bool run_compare(struct run *run, uint32_t at, int *order) {
    uint8_t kind = root(run, at)->kind;
    if (kind == VALUE_STRING   ? !run_to_string(run, at + 1, TEXT_IMPLICIT)
        : kind == VALUE_BUFFER ? !run_to_buffer(run, at + 1)
                               : !run_to_number(run, at, false) || !run_to_number(run, at + 1, false))
        return false;
    if (kind != VALUE_STRING && kind != VALUE_BUFFER) {
        uint64_t a = root(run, at)->number, b = root(run, at + 1)->number;
        *order = (a > b) - (a < b);
        return true;
    }
    uint32_t a = size_of(run, at), b = size_of(run, at + 1);
    *order = (a > b) - (a < b);
    for (uint32_t i = 0; i < a && i < b; i++) {
        uint8_t x = bytes_of(run, at)[i], y = bytes_of(run, at + 1)[i];
        if (x != y) {
            *order = x > y ? 1 : -1;
            return true;
        }
    }
    return true;
}

bool run_concatenate(struct run *run, uint32_t at) {
    uint8_t kind = root(run, at)->kind;
    if (kind == VALUE_NUMBER || kind == VALUE_BUFFER) {
        /* Two numbers become a buffer with both. */
        if (kind == VALUE_NUMBER && !run_to_number(run, at + 1, false))
            return false;
        if (!run_to_buffer(run, at) || !run_to_buffer(run, at + 1))
            return false;
        kind = VALUE_BUFFER;
    } else if (kind != VALUE_STRING) {
        return stop(run, kind == VALUE_NONE ? AML_NO_VALUE : AML_UNKNOWN);
    } else if (!run_to_string(run, at + 1, TEXT_IMPLICIT)) {
        return false;
    }
    uint32_t a = size_of(run, at), b = size_of(run, at + 1);
    if (!push_object(run, (enum value_kind)kind, (uint64_t)a + b))
        return false;
    uint8_t *to = bytes_of(run, top(run) - 1);
    for (uint32_t i = 0; i < a; i++)
        to[i] = bytes_of(run, at)[i];
    for (uint32_t i = 0; i < b; i++)
        to[a + i] = bytes_of(run, at + 1)[i];
    return true;
}

/* Where the end tag is in a list of resources; `size` if there is none. Every round takes at least one byte.
 */
static uint32_t end_of_resources(const uint8_t *bytes, uint32_t size) {
    uint32_t at = 0;
    while (at < size && (bytes[at] & 0xf8) != 0x78)
        if (!(bytes[at] & 0x80))
            at += 1 + (bytes[at] & 7u);
        else if (size - at >= 3)
            at += 3 + (bytes[at + 1] | (uint32_t)bytes[at + 2] << 8);
        else
            break;
    return at < size && (bytes[at] & 0xf8) == 0x78 && size - at >= 2 ? at : size;
}

/* Two lists of resources become one, with one end tag. */
bool run_join_resources(struct run *run, uint32_t at) {
    uint32_t sizes[2];
    for (uint32_t i = 0; i < 2; i++) {
        if (!run_to_buffer(run, at + i))
            return false;
        uint32_t size = size_of(run, at + i);
        sizes[i] = end_of_resources(bytes_of(run, at + i), size);
        if (size > 0 && sizes[i] == size)
            return stop(run, AML_WRONG);
    }
    if (!push_object(run, VALUE_BUFFER, (uint64_t)sizes[0] + sizes[1] + 2))
        return false;
    uint8_t *to = bytes_of(run, top(run) - 1);
    for (uint32_t k = 0; k < 2; k++)
        for (uint32_t i = 0; i < sizes[k]; i++)
            *to++ = bytes_of(run, at + k)[i];
    *to = 0x79;
    return true;
}

bool run_mid(struct run *run, uint32_t at) {
    uint8_t kind = root(run, at)->kind;
    if (kind == VALUE_NUMBER ? !run_to_string(run, at, TEXT_IMPLICIT)
                             : kind != VALUE_STRING && kind != VALUE_BUFFER)
        return stop(run, AML_WRONG);
    if (!run_to_number(run, at + 1, false) || !run_to_number(run, at + 2, false))
        return false;
    uint64_t first = root(run, at + 1)->number, count = root(run, at + 2)->number, size = size_of(run, at);
    first = first < size ? first : size;
    count = count < size - first ? count : size - first;
    if (!push_object(run, (enum value_kind)root(run, at)->kind, count))
        return false;
    for (uint64_t i = 0; i < count; i++)
        bytes_of(run, top(run) - 1)[i] = bytes_of(run, at)[first + i];
    return true;
}
