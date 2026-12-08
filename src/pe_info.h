#ifndef DOOR_PE_INFO_H
#define DOOR_PE_INFO_H

#include <stddef.h>
#include <stdint.h>

#define DOOR_PE_PREFIX 4096u
#define DOOR_PE_IMPORT_PREFIX 32768u
typedef enum { DOOR_PE_OK, DOOR_PE_FORMAT, DOOR_PE_PREFIX_SHORT, DOOR_PE_LIMIT } DoorPeStatus;

typedef struct {
    uint64_t image_base;
    uint32_t entry_rva, image_size, import_size, import_rva, relocation_size, section_table;
    uint16_t sections, subsystem;
} DoorPeInfo;

/* Inspect PE32+ AMD64 headers; does not map, import, relocate, or execute. */
DoorPeStatus door_pe_info(const unsigned char *, size_t prefix_size, uint32_t file_size,
                          DoorPeInfo *);
typedef void (*DoorPeImportVisit)(void *, const char *dll, const char *name,
                                  uint16_t ordinal);
/* No callback is called for an incomplete/malformed table. Names are printable ASCII. */
DoorPeStatus door_pe_imports(const unsigned char *, size_t prefix_size, uint32_t file_size,
                              DoorPeImportVisit, void *, unsigned *count);
typedef struct {
    const unsigned char *code;
    size_t size, entry;
} DoorPeLab;
/* Fixed-address, one RX section, no directories: deliberate VM fixture subset. */
DoorPeStatus door_pe_lab(const unsigned char *, size_t, DoorPeLab *);
#endif
