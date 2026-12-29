/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Which functions of which devices are on PCI, found by asking. */
#ifndef KERNEL_PCI_H
#define KERNEL_PCI_H

#include <stdbool.h>
#include <stdint.h>

struct pci_place {
    uint16_t segment;
    uint8_t bus, slot, function;
};

/* A way to the registers. Offsets are multiples of 4. */
struct pci_access {
    const char *name;
    uint32_t (*read)(struct pci_place place, uint32_t offset);
    void (*write)(struct pci_place place, uint32_t offset, uint32_t value);
};

/* Through CF8h and CFCh: segment 0, the first 256 bytes of each function. */
extern const struct pci_access pci_ports;

/* Through memory: 4096 bytes of each function. Null until pci_map_memory was called for the segment. */
const struct pci_access *pci_memory(void);

/* The registers of the buses from `first` to `last` of a segment. `address` belongs to bus 0, also if `first`
   is another one, as in the table MCFG. False, and nothing is mapped, if no device can be there, or if there
   are already as many ranges as fit. */
bool pci_map_memory(uint16_t segment, uint64_t address, uint8_t first, uint8_t last);

/* One register as AML asks for it: segment << 32 | bus << 20 | device << 15 | function << 12 | register, with
   8, 16 or 32 bits. Through memory if the segment is there, else through ports. False if neither reaches it.
 */
bool pci_read_register(uint64_t address, uint32_t bits, uint64_t *value);
bool pci_write_register(uint64_t address, uint32_t bits, uint64_t value);

enum pci_search {
    PCI_EVERY_PLACE, /* all 65536, whatever function 0 says */
    PCI_BY_THE_RULE, /* all buses, the functions 1 to 7 only if function 0 is there and says that there are
                        more */
    PCI_BRIDGES,     /* the same, but only bus 0 and what is behind the bridges found */
    PCI_ROOTS,       /* the same, but from the bus of each root that pci_add_root was called for */
};

struct pci_function {
    struct pci_place place;
    uint16_t vendor, device;
    uint32_t class_code; /* class, subclass, interface */
    uint8_t header;      /* without the bit that the next one is */
    bool more_functions;
    uint8_t primary, secondary, subordinate; /* of a bridge */
};

struct pci_found {
    struct pci_function *list;
    uint32_t room;
    uint32_t count; /* goes on when the room is full */
    uint32_t asked; /* places */
};

/* The first bus of a root, as AML names it. */
void pci_add_root(uint8_t bus);

void pci_search(const struct pci_access *access, enum pci_search search, struct pci_found *found);

enum pci_base_kind { PCI_NOTHING, PCI_IO, PCI_MEMORY_32, PCI_MEMORY_64, PCI_ROM };

struct pci_base {
    enum pci_base_kind kind;
    bool prefetchable;
    uint64_t address, size;
};

enum { PCI_BASES = 7 }; /* six and the ROM */

enum pci_sizes { PCI_SIZES_READ, PCI_SIZES_LEFT_ALONE, PCI_SIZES_NOT_PUT_BACK };

/* Base addresses and sizes of one function. The size is found by writing: all bits are set, those that stay 0
   are the size, and the old value is written again. In between the device would answer at an address that
   belongs to something else, so it does not answer at all for that time. This is only done while nobody else
   uses the device: one CPU, interrupts off, nothing printed. A host bridge is left alone, because memory may
   be behind what it decodes: its sizes are 0. */
enum pci_sizes pci_read_bases(const struct pci_access *access, const struct pci_function *function,
                              struct pci_base bases[static PCI_BASES]);

#endif
