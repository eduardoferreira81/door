#include "pe_info.h"
#include "user_layout.h"
#include <stdbool.h>

static uint16_t le16(const unsigned char *p) {
    return (uint16_t)(p[0] | (unsigned)p[1] << 8);
}

static uint32_t le32(const unsigned char *p) {
    return (uint32_t)le16(p) | (uint32_t)le16(p + 2) << 16;
}

static bool fits(uint32_t offset, uint32_t bytes, uint32_t bound) {
    return offset <= bound && bytes <= bound - offset;
}

static bool power2(uint32_t x) { return x && !(x & (x - 1u)); }

static DoorPeStatus available(uint32_t offset, uint32_t bytes,
                              uint32_t prefix, uint32_t file) {
    if (!fits(offset, bytes, file)) return DOOR_PE_FORMAT;
    if (!fits(offset, bytes, prefix)) return DOOR_PE_PREFIX_SHORT;
    return DOOR_PE_OK;
}

static uint32_t max(uint32_t a, uint32_t b) { return a > b ? a : b; }

static bool directory(const unsigned char *opt, uint32_t count, unsigned i,
                      uint32_t image, uint32_t *out, uint32_t *address) {
    *out = 0;
    if (address) *address = 0;
    if (i >= count) return true;
    const uint32_t rva = le32(opt + 112 + i*8), n = le32(opt + 116 + i*8);
    if (!rva || !n) return !rva && !n;
    if (!fits(rva, n, image)) return false;
    *out = n;
    if (address) *address = rva;
    return true;
}

DoorPeStatus door_pe_info(const unsigned char *b, size_t n, uint32_t file, DoorPeInfo *info) {
    if (!b || !info || n > DOOR_PE_PREFIX || n > file) return DOOR_PE_FORMAT;
    DoorPeStatus status = available(0, 64, (uint32_t)n, file);
    if (status != DOOR_PE_OK) return status;
    if (b[0] != 'M' || b[1] != 'Z') return DOOR_PE_FORMAT;
    const uint32_t pe = le32(b + 60);
    if (pe < 64) return DOOR_PE_FORMAT;
    status = available(pe, 24, (uint32_t)n, file);
    if (status != DOOR_PE_OK) return status;
    const unsigned char *h = b + pe;
    if (le32(h) != UINT32_C(0x00004550) || le16(h + 4) != 0x8664 ||
        !(le16(h + 22) & 2)) return DOOR_PE_FORMAT;
    const uint16_t sections = le16(h + 6), opt_size = le16(h + 20);
    if (!sections || sections > 96 || opt_size < 112) return DOOR_PE_FORMAT;
    status = available(pe + 24, opt_size + sections * 40u, (uint32_t)n, file);
    if (status != DOOR_PE_OK) return status;
    const unsigned char *opt = h + 24, *table = opt + opt_size;
    if (le16(opt) != 0x20b) return DOOR_PE_FORMAT;
    const uint32_t entry = le32(opt + 16), sec_align = le32(opt + 32),
                   file_align = le32(opt + 36), image = le32(opt + 56),
                   headers = le32(opt + 60), directories = le32(opt + 108);
    if (!power2(file_align) || !power2(sec_align) || sec_align < file_align ||
        !image || image % sec_align || !headers || headers % file_align ||
        headers > file || headers > image || pe + 24u + opt_size + sections * 40u > headers ||
        directories > (opt_size - 112u) / 8 || !entry || entry >= image)
        return DOOR_PE_FORMAT;

    bool entry_found = false;
    for (unsigned i = 0; i < sections; ++i) {
        const unsigned char *s = table + 40*i;
        const uint32_t virt = max(le32(s + 8), le32(s + 16)),
                       va = le32(s + 12), raw = le32(s + 16), off = le32(s + 20);
        if (!virt || va < headers || va % sec_align || !fits(va, virt, image) ||
            (raw && (off < headers || off % file_align || !fits(off, raw, file))))
            return DOOR_PE_FORMAT;
        for (unsigned j = 0; j < i; ++j) {
            const unsigned char *prev = table + 40*j;
            const uint32_t other = le32(prev + 12),
                           prev_size = max(le32(prev + 8), le32(prev + 16));
            if (va < other + prev_size && other < va + virt) return DOOR_PE_FORMAT;
        }
        if (entry >= va && entry - va < raw && (le32(s + 36) & UINT32_C(0x20000000)))
            entry_found = true;
    }
    if (!entry_found) return DOOR_PE_FORMAT;

    uint32_t imports, relocations, import_rva;
    if (!directory(opt, directories, 1, image, &imports, &import_rva) ||
        !directory(opt, directories, 5, image, &relocations, NULL))
        return DOOR_PE_FORMAT;
    info->image_base = le32(opt + 24) | (uint64_t)le32(opt + 28) << 32;
    info->entry_rva = entry;
    info->image_size = image;
    info->sections = sections;
    info->subsystem = le16(opt + 68);
    info->import_size = imports;
    info->import_rva = import_rva;
    info->section_table = pe + 24u + opt_size;
    info->relocation_size = relocations;
    return DOOR_PE_OK;
}

/* Resolve an RVA only if all requested bytes have a single backing section. */
static bool file_offset(const unsigned char *b, const DoorPeInfo *image,
                        uint32_t rva, uint32_t count, uint32_t *out) {
    for (unsigned i = 0; i < image->sections; ++i) {
        const unsigned char *s = b + image->section_table + i*40;
        const uint32_t start = le32(s + 12), raw = le32(s + 16);
        if (rva < start || !fits(rva - start, count, raw)) continue;
        *out = le32(s + 20) + (rva - start);
        return true;
    }
    return false;
}

typedef struct {
    const unsigned char *headers;
    const DoorPeInfo *image;
    DoorPeReadAt read;
    void *ctx;
} PeSource;

static DoorPeStatus read_rva(const PeSource *s, uint32_t rva, size_t count,
                             unsigned char *out) {
    uint32_t offset;
    if (!file_offset(s->headers, s->image, rva, (uint32_t)count, &offset))
        return DOOR_PE_FORMAT;
    return s->read(s->ctx, offset, out, count);
}

static DoorPeStatus read_name(const PeSource *s, uint32_t rva, char out[64]) {
    for (uint32_t i = 0; i < 64; ++i) {
        uint32_t offset;
        if (!file_offset(s->headers, s->image, rva, i + 1, &offset))
            return DOOR_PE_FORMAT;
        unsigned char ch;
        const DoorPeStatus st = s->read(s->ctx, offset + i, &ch, 1);
        if (st != DOOR_PE_OK) return st;
        if (!ch) {
            out[i] = 0;
            return i ? DOOR_PE_OK : DOOR_PE_FORMAT;
        }
        if (ch < 33 || ch > 126) return DOOR_PE_FORMAT;
        out[i] = (char)ch;
    }
    return DOOR_PE_LIMIT;
}

enum { PE_DESCRIPTOR = 20 };

static DoorPeStatus collect_imports(const PeSource *s, DoorPeImportList *list) {
    list->count = 0;
    const DoorPeInfo *image = s->image;
    if (!image->import_size) return DOOR_PE_OK;
    uint32_t table;
    if (!file_offset(s->headers, image, image->import_rva, image->import_size, &table))
        return DOOR_PE_FORMAT;
    for (unsigned i = 0; i <= DOOR_PE_MAX_DLLS; ++i) {
        if (!fits(i*PE_DESCRIPTOR, PE_DESCRIPTOR, image->import_size)) return DOOR_PE_FORMAT;
        unsigned char d[PE_DESCRIPTOR];
        DoorPeStatus st = s->read(s->ctx, table + i*PE_DESCRIPTOR, d, sizeof d);
        if (st != DOOR_PE_OK) return st;
        uint32_t lookup = le32(d), name = le32(d + 12), iat = le32(d + 16);
        if (!(lookup | le32(d + 4) | le32(d + 8) | name | iat)) return DOOR_PE_OK;
        if (i == DOOR_PE_MAX_DLLS) return DOOR_PE_LIMIT;
        if (!name || !iat) return DOOR_PE_FORMAT;
        if (!lookup) {
            if (le32(d + 4)) return DOOR_PE_FORMAT; /* Unbound IAT only. */
            lookup = iat;
        }
        st = read_name(s, name, list->dll[i]);
        if (st != DOOR_PE_OK) return st;
        for (unsigned j = 0;; ++j) {
            if (lookup > UINT32_MAX - j*8) return DOOR_PE_FORMAT;
            unsigned char t[8];
            st = read_rva(s, lookup + j*8, sizeof t, t);
            if (st != DOOR_PE_OK) return st;
            const uint64_t slot = le32(t) | (uint64_t)le32(t + 4) << 32;
            if (!slot) break;
            if (list->count == DOOR_PE_MAX_SYMBOLS) return DOOR_PE_LIMIT;
            DoorPeImported *entry = &list->symbols[list->count++];
            entry->dll = i;
            entry->ordinal = 0;
            if (slot >> 63) {
                if ((slot & UINT64_C(0x7fffffffffff0000)) || !(uint16_t)slot)
                    return DOOR_PE_FORMAT;
                entry->ordinal = (uint16_t)slot;
            } else {
                if (slot > UINT32_MAX - 2) return DOOR_PE_FORMAT;
                unsigned char hint[2];
                st = read_rva(s, (uint32_t)slot, sizeof hint, hint);
                if (st != DOOR_PE_OK) return st;
                st = read_name(s, (uint32_t)slot + 2, entry->name);
                if (st != DOOR_PE_OK) return st;
            }
        }
    }
    return DOOR_PE_LIMIT;
}

DoorPeStatus door_pe_imports_at(const unsigned char *b, size_t n, uint32_t file,
                                DoorPeReadAt read, void *read_ctx, DoorPeImportList *imports,
                                DoorPeImportVisit visit, void *visit_ctx, unsigned *count) {
    if (!count || !read || !imports) return DOOR_PE_FORMAT;
    *count = 0;
    DoorPeInfo image;
    const DoorPeStatus header = door_pe_info(b, n, file, &image);
    if (header != DOOR_PE_OK) return header;
    const PeSource source = {b, &image, read, read_ctx};
    const DoorPeStatus status = collect_imports(&source, imports);
    if (status != DOOR_PE_OK) return status;
    for (unsigned i = 0; visit && i < imports->count; ++i) {
        const DoorPeImported *symbol = &imports->symbols[i];
        visit(visit_ctx, imports->dll[symbol->dll], symbol->ordinal ? NULL : symbol->name,
              symbol->ordinal);
    }
    *count = imports->count;
    return DOOR_PE_OK;
}

static bool exact_bytes(const unsigned char *data, const char *expected,
                        size_t n, bool fold_ascii) {
    for (size_t i = 0; i < n; ++i) {
        unsigned a = data[i], b = (unsigned char)expected[i];
        if (fold_ascii && a >= 'A' && a <= 'Z') a += 'a' - 'A';
        if (a != b) return false;
    }
    return true;
}

typedef struct {
    DoorPeReadAt read;
    void *ctx;
    uint32_t file_offset, rva, size;
    DoorPeStatus status;
} LabRo;

static bool lab_ro_read(LabRo *ro, uint32_t rva, unsigned char *out, uint32_t count) {
    if (rva < ro->rva || !fits(rva - ro->rva, count, ro->size)) return false;
    ro->status = ro->read(ro->ctx, ro->file_offset + (rva - ro->rva), out, count);
    return ro->status == DOOR_PE_OK;
}

static bool overlaps(uint32_t a, uint32_t an, uint32_t b, uint32_t bn) {
    /* Both spans have already been checked against the section range. */
    return a <= b ? b - a < an : a - b < bn;
}

static const char win_dll[] = "kernel32.dll";
static const struct { const char *name; size_t bytes; } win_names[DOOR_WIN_API_COUNT] = {
    [DOOR_WIN_EXIT] = {"ExitProcess", sizeof "ExitProcess"},
    [DOOR_WIN_STDOUT] = {"GetStdHandle", sizeof "GetStdHandle"},
    [DOOR_WIN_WRITE] = {"WriteFile", sizeof "WriteFile"},
    [DOOR_WIN_COMMAND] = {"GetCommandLineW", sizeof "GetCommandLineW"},
    [DOOR_WIN_PROCESS_HEAP] = {"GetProcessHeap", sizeof "GetProcessHeap"},
    [DOOR_WIN_ALLOC] = {"HeapAlloc", sizeof "HeapAlloc"},
    [DOOR_WIN_FREE] = {"HeapFree", sizeof "HeapFree"},
    [DOOR_WIN_HEAP_SIZE] = {"HeapSize", sizeof "HeapSize"},
    [DOOR_WIN_HEAP_REALLOC] = {"HeapReAlloc", sizeof "HeapReAlloc"},
    [DOOR_WIN_HEAP_COMPACT] = {"HeapCompact", sizeof "HeapCompact"},
    [DOOR_WIN_USER_LCID] = {"GetUserDefaultLCID", sizeof "GetUserDefaultLCID"},
    [DOOR_WIN_LOCALE_INFO_W] = {"GetLocaleInfoW", sizeof "GetLocaleInfoW"},
    [DOOR_WIN_HEAP_VALIDATE] = {"HeapValidate", sizeof "HeapValidate"},
    [DOOR_WIN_GET_ERROR] = {"GetLastError", sizeof "GetLastError"},
    [DOOR_WIN_SET_ERROR] = {"SetLastError", sizeof "SetLastError"},
    [DOOR_WIN_FILE_TYPE] = {"GetFileType", sizeof "GetFileType"},
    [DOOR_WIN_CONSOLE_MODE] = {"GetConsoleMode", sizeof "GetConsoleMode"},
    [DOOR_WIN_WRITE_WIDE] = {"WriteConsoleW", sizeof "WriteConsoleW"},
    [DOOR_WIN_PROCESS] = {"GetCurrentProcess", sizeof "GetCurrentProcess"},
    [DOOR_WIN_PROCESS_ID] = {"GetCurrentProcessId", sizeof "GetCurrentProcessId"},
    [DOOR_WIN_EXIT_CODE_PROCESS] = {"GetExitCodeProcess", sizeof "GetExitCodeProcess"},
    [DOOR_WIN_THREAD] = {"GetCurrentThread", sizeof "GetCurrentThread"},
    [DOOR_WIN_THREAD_ID] = {"GetCurrentThreadId", sizeof "GetCurrentThreadId"},
    [DOOR_WIN_STARTUP] = {"GetStartupInfoW", sizeof "GetStartupInfoW"},
    [DOOR_WIN_SYSTEM_INFO] = {"GetSystemInfo", sizeof "GetSystemInfo"},
    [DOOR_WIN_ACP] = {"GetACP", sizeof "GetACP"},
    [DOOR_WIN_OEMCP] = {"GetOEMCP", sizeof "GetOEMCP"},
    [DOOR_WIN_CONSOLE_OUTPUT_CP] = {"GetConsoleOutputCP", sizeof "GetConsoleOutputCP"},
    [DOOR_WIN_IS_VALID_CODEPAGE] = {"IsValidCodePage", sizeof "IsValidCodePage"},
    [DOOR_WIN_CPINFO] = {"GetCPInfo", sizeof "GetCPInfo"},
    [DOOR_WIN_MB_TO_WIDE] = {"MultiByteToWideChar", sizeof "MultiByteToWideChar"},
    [DOOR_WIN_WIDE_TO_MB] = {"WideCharToMultiByte", sizeof "WideCharToMultiByte"},
    [DOOR_WIN_COMMAND_A] = {"GetCommandLineA", sizeof "GetCommandLineA"},
    [DOOR_WIN_ENV_GET] = {"GetEnvironmentStringsW", sizeof "GetEnvironmentStringsW"},
    [DOOR_WIN_ENV_FREE] = {"FreeEnvironmentStringsW", sizeof "FreeEnvironmentStringsW"},
    [DOOR_WIN_CWD_W] = {"GetCurrentDirectoryW", sizeof "GetCurrentDirectoryW"},
    [DOOR_WIN_MODULE_PATH_W] = {"GetModuleFileNameW", sizeof "GetModuleFileNameW"},
    [DOOR_WIN_FILE_APIS_ANSI] = {"AreFileApisANSI", sizeof "AreFileApisANSI"},
    [DOOR_WIN_IS_THREAD_FIBER] = {"IsThreadAFiber", sizeof "IsThreadAFiber"},
    [DOOR_WIN_MODULE_HANDLE_W] = {"GetModuleHandleW", sizeof "GetModuleHandleW"},
    [DOOR_WIN_MODULE_HANDLE_EX_W] = {"GetModuleHandleExW", sizeof "GetModuleHandleExW"},
    [DOOR_WIN_FILE_ATTR_W] = {"GetFileAttributesW", sizeof "GetFileAttributesW"},
    [DOOR_WIN_FILE_ATTR_EX_W] = {"GetFileAttributesExW", sizeof "GetFileAttributesExW"},
    [DOOR_WIN_FILE_OPEN] = {"CreateFileW", sizeof "CreateFileW"},
    [DOOR_WIN_FILE_CLOSE] = {"CloseHandle", sizeof "CloseHandle"},
    [DOOR_WIN_FILE_READ] = {"ReadFile", sizeof "ReadFile"},
    [DOOR_WIN_FILE_SIZE] = {"GetFileSizeEx", sizeof "GetFileSizeEx"},
    [DOOR_WIN_FILE_SEEK] = {"SetFilePointerEx", sizeof "SetFilePointerEx"},
    [DOOR_WIN_FILE_TIME] = {"GetFileTime", sizeof "GetFileTime"},
    [DOOR_WIN_FULL_PATH_W] = {"GetFullPathNameW", sizeof "GetFullPathNameW"},
    [DOOR_WIN_FILE_SIZE_LEGACY] = {"GetFileSize", sizeof "GetFileSize"},
    [DOOR_WIN_FILE_INFO] = {"GetFileInformationByHandleEx", sizeof "GetFileInformationByHandleEx"},
    [DOOR_WIN_FILE_IDENTITY] = {"GetFileInformationByHandle", sizeof "GetFileInformationByHandle"},
    [DOOR_WIN_DRIVE_TYPE] = {"GetDriveTypeW", sizeof "GetDriveTypeW"},
    [DOOR_WIN_DRIVES] = {"GetLogicalDrives", sizeof "GetLogicalDrives"},
    [DOOR_WIN_DRIVE_STRINGS] = {"GetLogicalDriveStringsW", sizeof "GetLogicalDriveStringsW"},
    [DOOR_WIN_FIND_FIRST] = {"FindFirstFileW", sizeof "FindFirstFileW"},
    [DOOR_WIN_FIND_FIRST_EX] = {"FindFirstFileExW", sizeof "FindFirstFileExW"},
    [DOOR_WIN_FIND_NEXT] = {"FindNextFileW", sizeof "FindNextFileW"},
    [DOOR_WIN_FIND_CLOSE] = {"FindClose", sizeof "FindClose"},
    [DOOR_WIN_FILETIME_TO_SYSTEM] = {"FileTimeToSystemTime", sizeof "FileTimeToSystemTime"},
    [DOOR_WIN_SYSTEM_TO_FILETIME] = {"SystemTimeToFileTime", sizeof "SystemTimeToFileTime"},
    [DOOR_WIN_COMPARE_FILE_TIME] = {"CompareFileTime", sizeof "CompareFileTime"},
    [DOOR_WIN_IS_VALID_LOCALE] = {"IsValidLocale", sizeof "IsValidLocale"},
    [DOOR_WIN_TIME_ZONE_INFO] = {"GetTimeZoneInformation", sizeof "GetTimeZoneInformation"},
    [DOOR_WIN_UTC_TO_LOCAL] = {"SystemTimeToTzSpecificLocalTime", sizeof "SystemTimeToTzSpecificLocalTime"},
    [DOOR_WIN_DATE_FORMAT_W] = {"GetDateFormatW", sizeof "GetDateFormatW"},
    [DOOR_WIN_TIME_FORMAT_W] = {"GetTimeFormatW", sizeof "GetTimeFormatW"},
    [DOOR_WIN_PROCESSOR_FEATURE] = {"IsProcessorFeaturePresent", sizeof "IsProcessorFeaturePresent"}
};

static bool same_name(const char *a, const char *b, bool fold_ascii) {
    while (*a && *b) {
        if (!exact_bytes((const unsigned char *)a, b, 1, fold_ascii)) return false;
        ++a;
        ++b;
    }
    return *a == *b;
}

bool door_pe_win_api_known(const char *dll, const char *name) {
    if (!dll || !name || !same_name(dll, win_dll, true)) return false;
    for (unsigned i = 0; i < DOOR_WIN_API_COUNT; ++i)
        if (same_name(name, win_names[i].name, false)) return true;
    return false;
}

/* Validate one unbound KERNEL32 descriptor with small bounded disk reads.
 * Only offsets and allowlisted IDs survive into the image binder. */
static bool lab_imports(LabRo *ro, const DoorPeInfo *image, uint32_t iat_dir,
                        uint32_t iat_size, DoorPeLab *out) {
    unsigned char desc[40], dll_name[sizeof win_dll];
    if (image->import_size != sizeof desc ||
        !lab_ro_read(ro, image->import_rva, desc, sizeof desc) ||
        le32(desc + 4) || le32(desc + 8)) return false;
    for (unsigned i = 20; i < sizeof desc; ++i) if (desc[i]) return false;
    const uint32_t lookup = le32(desc), dll_rva = le32(desc + 12), iat = le32(desc + 16);
    if ((iat | lookup) & 7u) return false;
    if (!lab_ro_read(ro, dll_rva, dll_name, sizeof dll_name) ||
        !exact_bytes(dll_name, win_dll, sizeof win_dll, true)) return false;

    uint32_t hints[DOOR_WIN_API_COUNT];
    uint64_t seen[(DOOR_WIN_API_COUNT + 63u) / 64u] = {0};
    for (unsigned i = 0; i <= DOOR_WIN_API_COUNT; ++i) {
        const uint32_t bytes = (i + 1u) * 8;
        unsigned char ilt[8], slots[8];
        if (lookup < ro->rva || iat < ro->rva ||
            !fits(lookup - ro->rva, bytes, ro->size) ||
            !fits(iat - ro->rva, bytes, ro->size) ||
            !lab_ro_read(ro, lookup + i*8, ilt, sizeof ilt) ||
            !lab_ro_read(ro, iat + i*8, slots, sizeof slots) ||
            !exact_bytes(slots, (const char *)ilt, sizeof ilt, false))
            return false;
        const uint32_t symbol = le32(ilt);
        if (le32(ilt + 4)) return false;
        if (!symbol) {
            if (!(seen[DOOR_WIN_EXIT / 64u] & (UINT64_C(1) << (DOOR_WIN_EXIT % 64u))) ||
                (iat_size && (iat_dir != iat || iat_size != bytes)) ||
                overlaps(iat, bytes, image->import_rva, sizeof desc) ||
                overlaps(iat, bytes, lookup, bytes) ||
                overlaps(iat, bytes, dll_rva, sizeof win_dll))
                return false;
            for (unsigned j = 0; j < i; ++j)
                if (overlaps(iat, bytes, hints[j], 2 + win_names[out->imports[j]].bytes))
                    return false;
            out->iat_offset = iat - ro->rva;
            out->import_count = i;
            return true;
        }
        if (i == DOOR_WIN_API_COUNT || symbol < ro->rva ||
            symbol - ro->rva >= ro->size) return false;
        /* Same name capacity as the diagnostic reader; exact allowlist still applies. */
        unsigned char hint[2 + sizeof ((DoorPeImported *)0)->name];
        const uint32_t left = ro->size - (symbol - ro->rva);
        const uint32_t available = left < sizeof hint ? left : sizeof hint;
        if (!lab_ro_read(ro, symbol, hint, available)) return false;
        unsigned id = 0;
        for (; id < DOOR_WIN_API_COUNT; ++id)
            if (2 + win_names[id].bytes <= available &&
                exact_bytes(hint + 2, win_names[id].name, win_names[id].bytes, false)) break;
        if (id == DOOR_WIN_API_COUNT) return false;
        const uint64_t bit = UINT64_C(1) << (id % 64u);
        if (seen[id / 64u] & bit) return false;
        hints[i] = symbol;
        out->imports[i] = (DoorWinApi)id;
        seen[id / 64u] |= bit;
    }
    return false;
}

/* Apply only aligned internal DIR64 values in initialized data.
 * Each block owns a distinct page; execute and import bytes remain unchanged. */
DoorPeStatus door_pe_lab_fixups(const DoorPeLab *lab, DoorPeFixupVisit visit, void *ctx) {
    enum { CHUNK = 256 };
    const uint32_t len = lab->reloc_size, off = lab->reloc_offset;
    if (!len) return DOOR_PE_OK;
    if (!lab->reader || len < 12 ||
        len > DOOR_PE_LAB_RELOC_BYTES || len % 4 || off > UINT32_MAX - len)
        return DOOR_PE_FORMAT;
    const uint32_t stride = DOOR_PE_STANDARD_STRIDE;
    const uint64_t preferred = lab->preferred_base;
    uint32_t previous = 0, total = 0;
    unsigned char buf[CHUNK], pointer[8];
    for (uint32_t pos = 0; pos < len;) {
        if (!fits(pos, 8, len)) return DOOR_PE_FORMAT;
        DoorPeStatus st = lab->reader(lab->read_ctx, off + pos, buf, 8);
        if (st != DOOR_PE_OK) return st;
        const uint32_t page = le32(buf), block = le32(buf + 4);
        if (page <= previous || (page & (stride - 1u)) ||
            block < 12 || block % 4 || !fits(pos, block, len)) return DOOR_PE_FORMAT;
        /* In legacy images .rdata can include the IAT; leave it untouched. */
        const bool ro = lab->idata_size && page >= lab->rdata_rva &&
                        page - lab->rdata_rva < lab->rdata_size;
        const uint32_t section_rva = ro ? lab->rdata_rva : lab->data_rva;
        const uint32_t initialized = ro ? (uint32_t)lab->rdata_size : (uint32_t)lab->data_init;
        const uint32_t source = ro ? lab->rdata_offset : lab->data_offset;
        if (page < section_rva || page - section_rva >= initialized ||
            source > UINT32_MAX - initialized) return DOOR_PE_FORMAT;
        const uint32_t before = total;
        /* There are at most 512 naturally aligned destinations per page. */
        volatile uint64_t seen[8];
        for (unsigned i = 0; i < 8; ++i) seen[i] = 0;
        for (uint32_t at = 8; at < block;) {
            const uint32_t n = block - at < CHUNK ? block - at : CHUNK;
            st = lab->reader(lab->read_ctx, off + pos + at, buf, n);
            if (st != DOOR_PE_OK) return st;
            for (uint32_t i = 0; i < n; i += 2) {
                const uint16_t entry = le16(buf + i);
                if (!entry) continue; /* ABSOLUTE padding. */
                const uint32_t within = entry & 0xfffu, slot = within / 8;
                const uint32_t offset = page - section_rva + within;
                if ((entry >> 12) != 10 || (within & 7u) ||
                    !fits(offset, 8, initialized) ||
                    total == DOOR_PE_LAB_MAX_RELOCS) return DOOR_PE_FORMAT;
                const uint64_t bit = UINT64_C(1) << (slot % 64);
                if (seen[slot / 64] & bit) return DOOR_PE_FORMAT;
                seen[slot / 64] |= bit;
                st = lab->reader(lab->read_ctx, source + offset, pointer, sizeof pointer);
                if (st != DOOR_PE_OK) return st;
                const uint64_t value = le32(pointer) | (uint64_t)le32(pointer + 4) << 32;
                if (value < preferred || value - preferred > UINT32_MAX) return DOOR_PE_FORMAT;
                const uint32_t rva = (uint32_t)(value - preferred);
                if (!((rva >= stride && rva - stride < lab->size) ||
                      (rva >= lab->rdata_rva && rva - lab->rdata_rva < lab->rdata_size) ||
                      (rva >= lab->data_rva && rva - lab->data_rva < lab->data_size)))
                    return DOOR_PE_FORMAT;
                if (visit && !visit(ctx, page + within, rva, ro)) return DOOR_PE_FORMAT;
                ++total;
            }
            at += n;
        }
        if (total == before) return DOOR_PE_FORMAT;
        previous = page;
        pos += block;
    }
    return total ? DOOR_PE_OK : DOOR_PE_FORMAT;
}

/* Keep x64 procedure records as inert metadata: validate outer ranges,
 * but do not interpret unwind instructions or dispatch Windows exceptions. */
static DoorPeStatus lab_pdata(DoorPeReadAt read, void *ctx, uint32_t off, uint32_t size,
                               const DoorPeLab *lab) {
    enum { RECORD = 12, BATCH = 16 };
    unsigned char buffer[RECORD * BATCH];
    uint32_t previous_end = lab->section_alignment;
    const uint32_t text_end = lab->section_alignment + (uint32_t)lab->size;
    for (uint32_t pos = 0; pos < size;) {
        const uint32_t n = size - pos < sizeof buffer ? size - pos : sizeof buffer;
        const DoorPeStatus st = read(ctx, off + pos, buffer, n);
        if (st != DOOR_PE_OK) return st;
        for (uint32_t j = 0; j < n; j += RECORD) {
            const uint32_t start = le32(buffer + j), end = le32(buffer + j + 4);
            const uint32_t unwind = le32(buffer + j + 8);
            if (start < previous_end || end <= start || end > text_end ||
                (unwind & 3u) || unwind < lab->rdata_rva ||
                !fits(unwind - lab->rdata_rva, 4, (uint32_t)lab->rdata_size))
                return DOOR_PE_FORMAT;
            previous_end = end;
        }
        pos += n;
    }
    return DOOR_PE_OK;
}

DoorPeStatus door_pe_lab_at(const unsigned char *b, size_t n, uint32_t file,
                            DoorPeReadAt read, void *ctx, DoorPeLabWorkspace *work, DoorPeLab *lab) {
    if (!read || !work || !lab) return DOOR_PE_FORMAT;
    if (file > DOOR_PE_LAB_FILE_MAX) return DOOR_PE_LIMIT;
    DoorPeInfo info;
    DoorPeStatus st = door_pe_info(b, n, file, &info);
    if (st != DOOR_PE_OK) return st;

    const unsigned char *coff = b + le32(b + 60);
    const unsigned char *opt = coff + 24, *sec = b + info.section_table;
    const bool win = info.sections >= 2;
    const uint32_t align = le32(opt + 32);
    if (align != DOOR_PE_LAB_STRIDE && !(win && align == DOOR_PE_STANDARD_STRIDE))
        return DOOR_PE_FORMAT;
    const uint64_t base = align == DOOR_PE_STANDARD_STRIDE ?
        DOOR_USER_TEXT : DOOR_USER_TEXT - DOOR_PE_LAB_STRIDE;
    const bool standard = align == DOOR_PE_STANDARD_STRIDE;
    const bool reloc = standard && info.relocation_size;
    const uint32_t directories = le32(opt + 108);
    uint32_t exc_size, exc_rva, res_size, res_rva, dbg_size, dbg_rva;
    if (!directory(opt, directories, 2, info.image_size, &res_size, &res_rva) ||
        !directory(opt, directories, 3, info.image_size, &exc_size, &exc_rva) ||
        !directory(opt, directories, 6, info.image_size, &dbg_size, &dbg_rva))
        return DOOR_PE_FORMAT;
    const bool pdata = standard && exc_size, resources = standard && res_size;
    const uint16_t coff_flags = le16(coff + 22);
    if (info.sections > 3u + reloc + pdata + standard + resources || info.subsystem != 3 ||
        (coff_flags & 0x2000))
        return DOOR_PE_FORMAT;
    if (!reloc && info.image_base != base) return DOOR_PE_FORMAT;
    if (reloc && (!info.relocation_size || (coff_flags & 1) || !info.image_base ||
                  (info.image_base & 0xffffu) ||
                  info.image_base > UINT64_C(0x0000800000000000) - info.image_size))
        return DOOR_PE_FORMAT;

    for (uint32_t i = 0; i < directories; ++i) {
        if ((win && (i == 1 || i == 12)) || (reloc && i == 5) ||
            (pdata && i == 3) || (resources && i == 2) || (standard && i == 6)) continue;
        if (le32(opt + 112 + i*8) || le32(opt + 116 + i*8))
            return DOOR_PE_FORMAT;
    }

    const uint32_t bytes = le32(sec + 8), raw = le32(sec + 16), off = le32(sec + 20);
    const uint32_t text_limit = win ? DOOR_PE_LAB_TEXT_BYTES :
                                     DOOR_PE_STANDARD_STRIDE;
    if (!exact_bytes(sec, ".text\0\0", 8, false) ||
        le32(sec + 12) != align ||
        (le32(sec + 36) & UINT32_C(0xe0000000)) != UINT32_C(0x60000000) ||
        !bytes || bytes > raw || raw > text_limit || info.entry_rva < align ||
        info.entry_rva - align >= bytes || !fits(off, bytes, file))
        return DOOR_PE_FORMAT;

    DoorPeLab result;
    result.data_offset = 0;
    result.rdata_offset = 0;
    result.idata_offset = result.idata_rva = result.idata_size = 0;
    result.resource_offset = result.resource_rva = result.resource_size = 0;
    result.pdata_offset = result.pdata_rva = result.pdata_size = 0;
    result.rdata_size = result.iat_offset = result.data_init = result.data_size = 0;
    result.import_count = result.data_rva = result.rdata_rva = 0;
    result.reloc_offset = result.reloc_size = 0;
    result.preferred_base = info.image_base;
    uint32_t image_end = align + ((raw + align - 1u) / align) * align;
    const size_t initial = bytes < sizeof work->code ? bytes : sizeof work->code;
    st = read(ctx, off, work->code, initial);
    if (st != DOOR_PE_OK) return st;
    result.code = work->code;
    result.reader = read;
    result.read_ctx = ctx;
    result.code_offset = off;
    result.size = bytes;
    result.entry = info.entry_rva - align;
    result.section_alignment = align;
    if (win) {
        const unsigned char *r = sec + 40;
        const uint32_t len = le32(r + 8), roff = le32(r + 20), rraw = le32(r + 16);
        uint32_t iat_size, iat_rva;
        if (!exact_bytes(r, ".rdata\0", 8, false) ||
            le32(r + 12) != image_end ||
            (le32(r + 36) & UINT32_C(0xe0000000)) != UINT32_C(0x40000000) ||
            !len || len > DOOR_PE_LAB_RDATA_BYTES ||
            len > rraw || rraw > DOOR_PE_LAB_RDATA_BYTES || !fits(roff, len, file) ||
            (off < roff + rraw && roff < off + raw) ||
            !directory(opt, directories, 12, info.image_size, &iat_size, &iat_rva))
            return DOOR_PE_FORMAT;
        LabRo ro = {read, ctx, roff, image_end, len, DOOR_PE_OK};
        result.rdata_offset = roff;
        result.rdata_size = len;
        result.rdata_rva = image_end;
        /* Only preserve the mapped debug table. Do not follow file pointers. */
        if (dbg_size && (dbg_size % 28 || (dbg_rva & 3u) || dbg_rva < image_end ||
                         !fits(dbg_rva - image_end, dbg_size, len))) return DOOR_PE_FORMAT;
        image_end += ((rraw + align - 1u) / align) * align;
        unsigned next = 2;
        uint32_t woff = 0, wraw = 0, poff = 0, praw = 0;
        const unsigned char *w = sec + 40 * next;
        if (next < info.sections && exact_bytes(w, ".data\0\0", 8, false)) {
            ++next;
            const uint32_t wlen = le32(w + 8);
            woff = le32(w + 20);
            wraw = le32(w + 16);
            if (le32(w + 12) != image_end ||
                (le32(w + 36) & UINT32_C(0xe0000000)) != UINT32_C(0xc0000000) ||
                !wlen || wlen > DOOR_PE_LAB_DATA_BYTES ||
                wraw > DOOR_PE_LAB_DATA_BYTES ||
                (!wraw && woff) ||
                (wraw && ((off < woff + wraw && woff < off + raw) ||
                          (roff < woff + wraw && woff < roff + rraw))))
                return DOOR_PE_FORMAT;
            result.data_rva = image_end;
            result.data_size = wlen;
            result.data_init = wraw < wlen ? wraw : wlen;
            result.data_offset = woff;
            /* Section raw length can include file-alignment padding. */
            image_end += ((max(wlen, wraw) + align - 1u) / align) * align;
        }
        if (pdata) {
            if (next >= info.sections) return DOOR_PE_FORMAT;
            const unsigned char *p = sec + 40 * next++;
            const uint32_t plen = le32(p + 8);
            poff = le32(p + 20);
            praw = le32(p + 16);
            if (!exact_bytes(p, ".pdata\0", 8, false) ||
                le32(p + 12) != image_end || exc_rva != image_end || exc_size > plen ||
                (le32(p + 36) & UINT32_C(0xe0000000)) != UINT32_C(0x40000000) ||
                exc_size % 12 || plen > praw || praw > DOOR_PE_LAB_PDATA_BYTES ||
                !fits(poff, praw, file) || overlaps(poff, praw, off, raw) ||
                overlaps(poff, praw, roff, rraw) || (wraw && overlaps(poff, praw, woff, wraw)))
                return DOOR_PE_FORMAT;
            st = lab_pdata(read, ctx, poff, exc_size, &result);
            if (st != DOOR_PE_OK) return st;
            result.pdata_offset = poff;
            result.pdata_rva = image_end;
            result.pdata_size = plen;
            image_end += ((praw + align - 1u) / align) * align;
        }
        uint32_t ioff = 0, iraw = 0;
        const unsigned char *id = sec + 40 * next;
        if (standard && next < info.sections && exact_bytes(id, ".idata\0", 8, false)) {
            ++next;
            const uint32_t ilen = le32(id + 8);
            ioff = le32(id + 20);
            iraw = le32(id + 16);
            if (le32(id + 12) != image_end ||
                (le32(id + 36) & UINT32_C(0xe0000000)) != UINT32_C(0x40000000) ||
                !ilen || ilen > iraw || iraw > DOOR_PE_LAB_IDATA_BYTES ||
                !fits(ioff, iraw, file) || overlaps(ioff, iraw, off, raw) ||
                overlaps(ioff, iraw, roff, rraw) || (wraw && overlaps(ioff, iraw, woff, wraw)) ||
                (praw && overlaps(ioff, iraw, poff, praw)))
                return DOOR_PE_FORMAT;
            ro.file_offset = result.idata_offset = ioff;
            ro.rva = result.idata_rva = image_end;
            ro.size = result.idata_size = ilen;
            image_end += ((iraw + align - 1u) / align) * align;
        }
        uint32_t soff = 0, sraw = 0;
        if (resources) {
            if (next >= info.sections) return DOOR_PE_FORMAT;
            const unsigned char *res = sec + 40 * next++;
            const uint32_t slen = le32(res + 8);
            soff = le32(res + 20);
            sraw = le32(res + 16);
            if (!exact_bytes(res, ".rsrc\0\0", 8, false) ||
                le32(res + 12) != image_end || res_rva != image_end ||
                res_size < 16 || res_size > slen || slen > sraw || sraw > DOOR_PE_LAB_RSRC_BYTES ||
                (le32(res + 36) & UINT32_C(0xe0000000)) != UINT32_C(0x40000000) ||
                !fits(soff, sraw, file) || overlaps(soff, sraw, off, raw) ||
                overlaps(soff, sraw, roff, rraw) || (wraw && overlaps(soff, sraw, woff, wraw)) ||
                (praw && overlaps(soff, sraw, poff, praw)) ||
                (iraw && overlaps(soff, sraw, ioff, iraw)))
                return DOOR_PE_FORMAT;
            /* Check the root table's extent, not the descendants. These bytes
             * are data only; no resource lookup or Windows loader is active. */
            unsigned char root[16];
            st = read(ctx, soff, root, sizeof root);
            if (st != DOOR_PE_OK) return st;
            const uint32_t entries = (uint32_t)le16(root + 12) + le16(root + 14);
            if (le32(root) || !fits(16, entries * 8, res_size)) return DOOR_PE_FORMAT;
            result.resource_offset = soff;
            result.resource_rva = image_end;
            result.resource_size = slen;
            image_end += ((sraw + align - 1u) / align) * align;
        }
        if (!lab_imports(&ro, &info, iat_rva, iat_size, &result))
            return ro.status == DOOR_PE_OK ? DOOR_PE_FORMAT : ro.status;
        if (reloc) {
            if (next >= info.sections) return DOOR_PE_FORMAT;
            const unsigned char *l = sec + 40 * next++;
            const uint32_t llen = le32(l + 8), loff = le32(l + 20), lraw = le32(l + 16);
            uint32_t dir_size, dir_rva;
            if (!exact_bytes(l, ".reloc\0", 8, false) ||
                le32(l + 12) != image_end ||
                (le32(l + 36) & UINT32_C(0xe0000000)) != UINT32_C(0x40000000) ||
                !llen || llen > lraw || lraw > DOOR_PE_LAB_RELOC_BYTES || !fits(loff, lraw, file) ||
                (off < loff + lraw && loff < off + raw) ||
                (roff < loff + lraw && loff < roff + rraw) ||
                (wraw && woff < loff + lraw && loff < woff + wraw) ||
                (praw && overlaps(poff, praw, loff, lraw)) ||
                (iraw && overlaps(ioff, iraw, loff, lraw)) ||
                (sraw && overlaps(soff, sraw, loff, lraw)) ||
                !directory(opt, directories, 5, info.image_size, &dir_size, &dir_rva) ||
                !dir_size || dir_size > llen || dir_rva != image_end)
                return DOOR_PE_FORMAT;
            result.reloc_offset = loff;
            result.reloc_size = dir_size;
            st = door_pe_lab_fixups(&result, NULL, NULL);
            if (st != DOOR_PE_OK) return st;
            image_end += ((lraw + align - 1u) / align) * align;
        }

        if (next != info.sections) return DOOR_PE_FORMAT;
    }
    if (info.image_size != image_end) return DOOR_PE_FORMAT;
    /* Copy initialized fields only; no C runtime memcpy in the boot image. */
    lab->code = result.code;
    lab->reader = result.reader;
    lab->read_ctx = result.read_ctx;
    lab->code_offset = result.code_offset;
    lab->rdata_offset = result.rdata_offset;
    lab->idata_offset = result.idata_offset;
    lab->idata_rva = result.idata_rva;
    lab->idata_size = result.idata_size;
    lab->resource_offset = result.resource_offset;
    lab->resource_rva = result.resource_rva;
    lab->resource_size = result.resource_size;
    lab->pdata_offset = result.pdata_offset;
    lab->pdata_rva = result.pdata_rva;
    lab->pdata_size = result.pdata_size;
    lab->data_offset = result.data_offset;
    lab->size = result.size;
    lab->entry = result.entry;
    lab->rdata_size = result.rdata_size;
    lab->rdata_rva = result.rdata_rva;
    lab->iat_offset = result.iat_offset;
    lab->data_init = result.data_init;
    lab->data_size = result.data_size;
    lab->data_rva = result.data_rva;
    lab->section_alignment = result.section_alignment;
    lab->import_count = result.import_count;
    lab->reloc_offset = result.reloc_offset;
    lab->reloc_size = result.reloc_size;
    lab->preferred_base = result.preferred_base;
    volatile DoorWinApi *imports = lab->imports;
    for (unsigned i = 0; i < result.import_count; ++i) imports[i] = result.imports[i];
    return DOOR_PE_OK;
}
