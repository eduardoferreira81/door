#include "pe_info.h"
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
                      uint32_t image, uint32_t *out) {
    *out = 0;
    if (i >= count) return true;
    const uint32_t rva = le32(opt + 112 + i*8), n = le32(opt + 116 + i*8);
    if (!rva || !n) return !rva && !n;
    if (!fits(rva, n, image)) return false;
    *out = n;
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

    uint32_t imports, relocations;
    if (!directory(opt, directories, 1, image, &imports) ||
        !directory(opt, directories, 5, image, &relocations))
        return DOOR_PE_FORMAT;
    info->image_base = le32(opt + 24) | (uint64_t)le32(opt + 28) << 32;
    info->entry_rva = entry;
    info->image_size = image;
    info->sections = sections;
    info->subsystem = le16(opt + 68);
    info->import_size = imports;
    info->relocation_size = relocations;
    return DOOR_PE_OK;
}
