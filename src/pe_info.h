#ifndef DOOR_PE_INFO_H
#define DOOR_PE_INFO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "user_layout.h"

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
/* The guest keeps its small fixed bounds. The offline reader builds both
 * translation units with larger values, still bounded by its own workspace. */
#ifndef DOOR_PE_MAX_DLLS
#define DOOR_PE_MAX_DLLS 16
#endif
#ifndef DOOR_PE_MAX_SYMBOLS
#define DOOR_PE_MAX_SYMBOLS 192
#endif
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
typedef enum { DOOR_WIN_EXIT, DOOR_WIN_STDOUT, DOOR_WIN_WRITE, DOOR_WIN_COMMAND,
               DOOR_WIN_PROCESS_HEAP, DOOR_WIN_ALLOC, DOOR_WIN_FREE, DOOR_WIN_HEAP_SIZE, DOOR_WIN_HEAP_REALLOC, DOOR_WIN_HEAP_VALIDATE,
               DOOR_WIN_GET_ERROR, DOOR_WIN_SET_ERROR, DOOR_WIN_FILE_TYPE,
               DOOR_WIN_CONSOLE_MODE, DOOR_WIN_WRITE_WIDE, DOOR_WIN_PROCESS, DOOR_WIN_PROCESS_ID, DOOR_WIN_EXIT_CODE_PROCESS,
               DOOR_WIN_THREAD, DOOR_WIN_THREAD_ID, DOOR_WIN_STARTUP, DOOR_WIN_SYSTEM_INFO,
               DOOR_WIN_ACP, DOOR_WIN_OEMCP, DOOR_WIN_CPINFO, DOOR_WIN_MB_TO_WIDE, DOOR_WIN_WIDE_TO_MB,
               DOOR_WIN_COMMAND_A, DOOR_WIN_ENV_GET, DOOR_WIN_ENV_FREE,
               DOOR_WIN_CWD_W, DOOR_WIN_MODULE_PATH_W, DOOR_WIN_FILE_ATTR_W, DOOR_WIN_FILE_ATTR_EX_W,
               DOOR_WIN_FILE_OPEN, DOOR_WIN_FILE_CLOSE, DOOR_WIN_FILE_READ, DOOR_WIN_FILE_SIZE, DOOR_WIN_FILE_SEEK,
               DOOR_WIN_FILE_TIME, DOOR_WIN_FULL_PATH_W,
               DOOR_WIN_FILE_SIZE_LEGACY, DOOR_WIN_FILE_INFO, DOOR_WIN_FILE_IDENTITY, DOOR_WIN_DRIVE_TYPE,
               DOOR_WIN_DRIVES, DOOR_WIN_DRIVE_STRINGS,
               DOOR_WIN_FIND_FIRST, DOOR_WIN_FIND_FIRST_EX, DOOR_WIN_FIND_NEXT, DOOR_WIN_FIND_CLOSE,
               DOOR_WIN_MODULE_HANDLE_W, DOOR_WIN_CONSOLE_OUTPUT_CP, DOOR_WIN_IS_VALID_CODEPAGE, DOOR_WIN_FILETIME_TO_SYSTEM, DOOR_WIN_SYSTEM_TO_FILETIME,
               DOOR_WIN_FILE_APIS_ANSI, DOOR_WIN_IS_THREAD_FIBER, DOOR_WIN_HEAP_COMPACT,
               DOOR_WIN_USER_LCID, DOOR_WIN_LOCALE_INFO_W, DOOR_WIN_MODULE_HANDLE_EX_W, DOOR_WIN_COMPARE_FILE_TIME,
               DOOR_WIN_IS_VALID_LOCALE, DOOR_WIN_TIME_ZONE_INFO,
               DOOR_WIN_UTC_TO_LOCAL, DOOR_WIN_DATE_FORMAT_W, DOOR_WIN_TIME_FORMAT_W, DOOR_WIN_PROCESSOR_FEATURE, DOOR_WIN_API_COUNT } DoorWinApi;
/* Registry check only; does not imply the image can be loaded. */
bool door_pe_win_api_known(const char *dll, const char *name);
typedef struct {
    const unsigned char *code;
    DoorPeReadAt reader;
    void *read_ctx;
    uint32_t code_offset, data_offset, rdata_offset, pdata_offset, pdata_rva, pdata_size;
    uint32_t idata_offset, idata_rva, idata_size;
    uint32_t resource_offset, resource_rva, resource_size;
    size_t size, entry, rdata_size, iat_offset, data_init, data_size;
    uint64_t preferred_base;
    uint32_t reloc_offset, reloc_size;
    unsigned import_count, section_alignment, data_rva, rdata_rva;
    DoorWinApi imports[DOOR_WIN_API_COUNT];
} DoorPeLab;
typedef struct {
    unsigned char code[DOOR_PE_STANDARD_STRIDE];
} DoorPeLabWorkspace;
typedef bool (*DoorPeFixupVisit)(void *, uint32_t destination_rva, uint32_t target_rva,
                                bool readonly);
/* Call with a visitor only after preflight, while the guest image is inactive. */
DoorPeStatus door_pe_lab_fixups(const DoorPeLab *, DoorPeFixupVisit, void *);
/* Loads section bytes on demand; output pointers borrow the provided workspace. */
DoorPeStatus door_pe_lab_at(const unsigned char *headers, size_t header_size, uint32_t file_size,
                            DoorPeReadAt, void *, DoorPeLabWorkspace *, DoorPeLab *);
#endif
