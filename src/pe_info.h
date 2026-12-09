#ifndef DOOR_PE_INFO_H
#define DOOR_PE_INFO_H

#include <stddef.h>
#include <stdint.h>

#define DOOR_PE_PREFIX 4096u
typedef enum { DOOR_PE_OK, DOOR_PE_FORMAT, DOOR_PE_PREFIX_SHORT, DOOR_PE_LIMIT, DOOR_PE_IO } DoorPeStatus;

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
typedef DoorPeStatus (*DoorPeReadAt)(void *, uint32_t offset, unsigned char *, size_t);
enum { DOOR_PE_MAX_DLLS = 16, DOOR_PE_MAX_SYMBOLS = 64 };
typedef struct { char name[64]; uint16_t ordinal; unsigned dll; } DoorPeImported;
typedef struct {
    char dll[DOOR_PE_MAX_DLLS][64];
    DoorPeImported symbols[DOOR_PE_MAX_SYMBOLS];
    unsigned count;
} DoorPeImportList;
/* No import names emitted until every requested read and field is validated. */
DoorPeStatus door_pe_imports_at(const unsigned char *header, size_t header_size, uint32_t file_size,
                                DoorPeReadAt, void *, DoorPeImportList *, DoorPeImportVisit,
                                void *, unsigned *count);
typedef enum { DOOR_WIN_EXIT, DOOR_WIN_STDOUT, DOOR_WIN_WRITE, DOOR_WIN_API_COUNT } DoorWinApi;
typedef struct {
    const unsigned char *code, *rdata, *data;
    size_t size, entry, rdata_size, iat_offset, data_init, data_size;
    unsigned import_count, section_alignment;
    DoorWinApi imports[DOOR_WIN_API_COUNT];
} DoorPeLab;
/* Fixed-address lab subset: RX code, optional RO imports, and optional RW/NX data. */
DoorPeStatus door_pe_lab(const unsigned char *, size_t, DoorPeLab *);
#endif
