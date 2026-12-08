#ifndef DOOR_PE_INFO_H
#define DOOR_PE_INFO_H

#include <stddef.h>
#include <stdint.h>

#define DOOR_PE_PREFIX 4096u
typedef enum { DOOR_PE_OK, DOOR_PE_FORMAT, DOOR_PE_PREFIX_SHORT } DoorPeStatus;

typedef struct {
    uint64_t image_base;
    uint32_t entry_rva, image_size, import_size, relocation_size;
    uint16_t sections, subsystem;
} DoorPeInfo;

/* Inspect PE32+ AMD64 headers; does not map, import, relocate, or execute. */
DoorPeStatus door_pe_info(const unsigned char *, size_t prefix_size, uint32_t file_size,
                          DoorPeInfo *);
#endif
