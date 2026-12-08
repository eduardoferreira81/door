#include "../src/pe_info.h"
#include <assert.h>

static void put16(unsigned char *p, uint16_t v) {
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}
static void put32(unsigned char *p, uint32_t v) {
    put16(p, (uint16_t)v);
    put16(p + 2, (uint16_t)(v >> 16));
}

int main(void) {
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
    return 0;
}
