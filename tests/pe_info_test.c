#include "../src/pe_info.h"
#include <assert.h>
#include <string.h>

static void put16(unsigned char *p, uint16_t v) {
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}
static void put32(unsigned char *p, uint32_t v) {
    put16(p, (uint16_t)v);
    put16(p + 2, (uint16_t)(v >> 16));
}

static void visit(void *ctx, const char *dll, const char *name, uint16_t ordinal) {
    unsigned *calls = ctx;
    assert(!strcmp(dll, "TEST.DLL"));
    if (*calls == 0) assert(name && !strcmp(name, "DoorTest") && !ordinal);
    else assert(*calls == 1 && !name && ordinal == 7);
    ++*calls;
}

typedef struct {
    const unsigned char *b;
    size_t available;
    uint32_t fail_at;
} TestSource;

static DoorPeStatus fetch(void *ctx, uint32_t offset, unsigned char *out, size_t n) {
    const TestSource *s = ctx;
    if (offset == s->fail_at) return DOOR_PE_IO;
    if (offset > s->available || n > s->available - offset) return DOOR_PE_PREFIX_SHORT;
    memcpy(out, s->b + offset, n);
    return DOOR_PE_OK;
}

int main(void) {
    assert(door_pe_win_api_known("KERNEL32.DLL", "ExitProcess"));
    assert(door_pe_win_api_known("kernel32.dll", "SetLastError"));
    assert(door_pe_win_api_known("kernel32.dll", "GetModuleHandleW"));
    assert(door_pe_win_api_known("kernel32.dll", "HeapSize"));
    assert(door_pe_win_api_known("kernel32.dll", "HeapReAlloc"));
    assert(door_pe_win_api_known("kernel32.dll", "HeapValidate"));
    assert(door_pe_win_api_known("kernel32.dll", "FindFirstFileExW"));
    assert(door_pe_win_api_known("kernel32.dll", "HeapCompact"));
    assert(door_pe_win_api_known("kernel32.dll", "GetExitCodeProcess"));
    assert(door_pe_win_api_known("KERNEL32.dll", "AreFileApisANSI"));
    assert(door_pe_win_api_known("KERNEL32.dll", "IsValidLocale"));
    assert(door_pe_win_api_known("KERNEL32.dll", "GetTimeZoneInformation"));
    assert(door_pe_win_api_known("KERNEL32.dll", "SystemTimeToTzSpecificLocalTime"));
    assert(door_pe_win_api_known("KERNEL32.dll", "GetDateFormatW"));
    assert(!door_pe_win_api_known("KERNEL32.dll", "GetDateFormatEx"));
    assert(!door_pe_win_api_known("KERNEL32.dll", "GetDynamicTimeZoneInformation"));
    assert(!door_pe_win_api_known("KERNEL32.dll", "IsValidLocaleName"));
    assert(door_pe_win_api_known("kernel32.dll", "IsThreadAFiber"));
    assert(door_pe_win_api_known("kernel32.dll", "IsProcessorFeaturePresent"));
    assert(!door_pe_win_api_known("kernel32.dll", "GetExitCodeThread"));
    assert(door_pe_win_api_known("kernel32.dll", "GetConsoleOutputCP"));
    assert(door_pe_win_api_known("KERNEL32.DLL", "IsValidCodePage"));
    assert(!door_pe_win_api_known("kernel32.dll", "SetConsoleOutputCP"));
    assert(!door_pe_win_api_known("other.dll", "GetModuleHandleW"));
    assert(!door_pe_win_api_known("kernel32.dll", "exitprocess"));
    assert(!door_pe_win_api_known("kernel32.dll", "ExitProcessExtra"));
    assert(!door_pe_win_api_known("OTHER.DLL", "ExitProcess"));
    assert(!door_pe_win_api_known("kernel32.dll", NULL));
    unsigned char bytes[512] = {'M', 'Z'};
    unsigned char *const h = bytes + 128, *const opt = h + 24, *const s = opt + 240;
    put32(bytes + 60, 128);
    put32(h, 0x4550);
    put16(h + 4, 0x8664);
    put16(h + 6, 2);
    put16(h + 20, 240);
    put16(h + 22, 2);
    put16(opt, 0x20b);
    put32(opt + 16, 0x1000);
    put32(opt + 24, 0x40000000);
    put32(opt + 28, 1);
    put32(opt + 32, 0x1000);
    put32(opt + 36, 512);
    put32(opt + 56, 0x3000);
    put32(opt + 60, 512);
    put16(opt + 68, 3);
    put32(opt + 108, 16);
    put32(opt + 120, 0x2000);
    put32(opt + 124, 20);
    put32(s + 8, 20);
    put32(s + 12, 0x1000);
    put32(s + 16, 512);
    put32(s + 20, 512);
    put32(s + 36, 0x60000020);
    put32(s + 48, 20);
    put32(s + 52, 0x2000);
    put32(s + 56, 512);
    put32(s + 60, 1024);
    DoorPeInfo info;
    assert(door_pe_info(bytes, sizeof bytes, 1536, &info) == DOOR_PE_OK);
    assert(info.subsystem == 3 && info.sections == 2 && info.entry_rva == 0x1000);
    assert(info.image_base == UINT64_C(0x140000000) && info.import_size == 20);
    assert(!info.relocation_size && info.image_size == 0x3000);
    for (size_t i = 0; i < 472; ++i)
        assert(door_pe_info(bytes, i, 1536, &info) == DOOR_PE_PREFIX_SHORT);
    assert(door_pe_info(bytes, 471, 471, &info) == DOOR_PE_FORMAT);
    put32(bytes + 60, UINT32_MAX - 3);
    assert(door_pe_info(bytes, sizeof bytes, UINT32_MAX, &info) == DOOR_PE_FORMAT);
    put32(bytes + 60, 128);
    put16(opt, 0x10b);
    assert(door_pe_info(bytes, sizeof bytes, 1536, &info) == DOOR_PE_FORMAT);
    put16(opt, 0x20b);
    put32(s + 60, UINT32_MAX - 511);
    assert(door_pe_info(bytes, sizeof bytes, UINT32_MAX, &info) == DOOR_PE_FORMAT);
    put32(s + 60, 1024);
    put32(s + 52, 0x1000);
    assert(door_pe_info(bytes, sizeof bytes, 1536, &info) == DOOR_PE_FORMAT);
    put32(s + 52, 0x2000);
    put32(opt + 16, 0x2000);
    assert(door_pe_info(bytes, sizeof bytes, 1536, &info) == DOOR_PE_FORMAT);
    put32(opt + 16, 0x1000);
    put32(opt + 108, 17);
    assert(door_pe_info(bytes, sizeof bytes, 1536, &info) == DOOR_PE_FORMAT);
    put32(opt + 108, 16);
    put32(opt + 124, 40);
    unsigned char full[1536] = {0};
    memcpy(full, bytes, sizeof bytes);
    unsigned char *const data = full + 1024;
    put32(data, 0x2040);
    put32(data + 12, 0x2060);
    put32(data + 16, 0x2080);
    put32(data + 64, 0x2070);
    put32(data + 72, 7);
    put32(data + 76, 0x80000000);
    memcpy(data + 96, "TEST.DLL", sizeof "TEST.DLL");
    memcpy(data + 114, "DoorTest", sizeof "DoorTest");
    unsigned calls = 0, count = 99;
    DoorPeImportList imports;
    TestSource source = {full, sizeof full, UINT32_MAX};
    assert(door_pe_imports_at(full, 512, sizeof full, fetch, &source, &imports, visit, &calls, &count) == DOOR_PE_OK);
    assert(calls == 2 && count == 2);
    calls = 0;
    source.available = 1024;
    assert(door_pe_imports_at(full, 512, sizeof full, fetch, &source, &imports, visit,
                              &calls, &count) == DOOR_PE_PREFIX_SHORT);
    assert(!calls && !count);
    source.available = sizeof full;
    source.fail_at = 1024 + 72; /* Fail after the first import was parsed. */
    assert(door_pe_imports_at(full, 512, sizeof full, fetch, &source, &imports, visit,
                              &calls, &count) == DOOR_PE_IO);
    source.fail_at = UINT32_MAX;
    assert(!calls && !count);
    put32(data + 76, 0x80000001);
    assert(door_pe_imports_at(full, 512, sizeof full, fetch, &source, &imports, visit, &calls, &count) == DOOR_PE_FORMAT);
    assert(!calls && !count);
    put32(data + 76, 0x80000000);
    data[114] = '\n';
    assert(door_pe_imports_at(full, 512, sizeof full, fetch, &source, &imports, visit, &calls, &count) == DOOR_PE_FORMAT);
    assert(!calls && !count);
    return 0;
}
