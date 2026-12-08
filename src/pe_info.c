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
static DoorPeStatus at_rva(const unsigned char *b, uint32_t n, const DoorPeInfo *image,
                           uint32_t rva, uint32_t count, const unsigned char **out) {
    for (unsigned i = 0; i < image->sections; ++i) {
        const unsigned char *s = b + image->section_table + i*40;
        const uint32_t start = le32(s + 12), raw = le32(s + 16);
        if (rva < start || !fits(rva - start, count, raw)) continue;
        /* door_pe_info validated both the start and raw extent against the file. */
        const uint32_t offset = le32(s + 20) + (rva - start);
        if (!fits(offset, count, n)) return DOOR_PE_PREFIX_SHORT;
        *out = b + offset;
        return DOOR_PE_OK;
    }
    return DOOR_PE_FORMAT;
}

static DoorPeStatus name_at(const unsigned char *b, uint32_t n, const DoorPeInfo *image,
                            uint32_t rva, char out[64]) {
    for (uint32_t i = 0; i < 64; ++i) {
        if (rva > UINT32_MAX - i) return DOOR_PE_FORMAT;
        const unsigned char *p;
        const DoorPeStatus st = at_rva(b, n, image, rva, i + 1, &p);
        if (st != DOOR_PE_OK) return st;
        if (!p[i]) {
            out[i] = 0;
            return i ? DOOR_PE_OK : DOOR_PE_FORMAT;
        }
        if (p[i] < 33 || p[i] > 126) return DOOR_PE_FORMAT;
        out[i] = (char)p[i];
    }
    return DOOR_PE_LIMIT;
}

static DoorPeStatus walk_imports(const unsigned char *b, uint32_t n, const DoorPeInfo *image,
                                 DoorPeImportVisit visit, void *ctx, unsigned *count) {
    *count = 0;
    if (!image->import_size) return DOOR_PE_OK;
    const unsigned char *table;
    DoorPeStatus st = at_rva(b, n, image, image->import_rva, image->import_size, &table);
    if (st != DOOR_PE_OK) return st;
    enum { DESCRIPTOR = 20, MAX_DLLS = 16, MAX_SYMBOLS = 64 };
    for (unsigned i = 0; i <= MAX_DLLS; ++i) {
        if (!fits(i*DESCRIPTOR, DESCRIPTOR, image->import_size)) return DOOR_PE_FORMAT;
        const unsigned char *d = table + i*DESCRIPTOR;
        uint32_t lookup = le32(d), name_rva = le32(d + 12), iat = le32(d + 16);
        if (!(lookup | le32(d + 4) | le32(d + 8) | name_rva | iat))
            return DOOR_PE_OK;
        if (i == MAX_DLLS) return DOOR_PE_LIMIT;
        if (!name_rva || !iat) return DOOR_PE_FORMAT;
        if (!lookup) {
            if (le32(d + 4)) return DOOR_PE_FORMAT; /* Don't treat a bound IAT as RVAs. */
            lookup = iat;
        }
        char dll[64];
        st = name_at(b, n, image, name_rva, dll);
        if (st != DOOR_PE_OK) return st;
        for (unsigned j = 0;; ++j) {
            const unsigned char *t;
            if (lookup > UINT32_MAX - j*8) return DOOR_PE_FORMAT;
            st = at_rva(b, n, image, lookup + j*8, 8, &t);
            if (st != DOOR_PE_OK) return st;
            const uint64_t slot = le32(t) | (uint64_t)le32(t + 4) << 32;
            if (!slot) break;
            if (*count == MAX_SYMBOLS) return DOOR_PE_LIMIT;
            ++*count;
            if (slot >> 63) {
                if ((slot & UINT64_C(0x7fffffffffff0000)) || !(uint16_t)slot)
                    return DOOR_PE_FORMAT;
                if (visit) visit(ctx, dll, NULL, (uint16_t)slot);
            } else {
                if (slot > UINT32_MAX - 2) return DOOR_PE_FORMAT;
                const unsigned char *hint;
                st = at_rva(b, n, image, (uint32_t)slot, 2, &hint);
                if (st != DOOR_PE_OK) return st;
                char symbol[64];
                st = name_at(b, n, image, (uint32_t)slot + 2, symbol);
                if (st != DOOR_PE_OK) return st;
                if (visit) visit(ctx, dll, symbol, 0);
            }
        }
    }
    return DOOR_PE_LIMIT;
}

DoorPeStatus door_pe_imports(const unsigned char *b, size_t n, uint32_t file,
                              DoorPeImportVisit visit, void *ctx, unsigned *count) {
    if (!count || n > DOOR_PE_IMPORT_PREFIX || n > file) return DOOR_PE_FORMAT;
    *count = 0;
    DoorPeInfo image;
    DoorPeStatus st = door_pe_info(b, n < DOOR_PE_PREFIX ? n : DOOR_PE_PREFIX, file, &image);
    if (st != DOOR_PE_OK) return st;
    unsigned total = 0;
    st = walk_imports(b, (uint32_t)n, &image, NULL, NULL, &total);
    if (st == DOOR_PE_OK && visit)
        st = walk_imports(b, (uint32_t)n, &image, visit, ctx, &total);
    if (st == DOOR_PE_OK) *count = total;
    return st;
}

DoorPeStatus door_pe_lab(const unsigned char *b, size_t n, DoorPeLab *lab) {
    if (!lab || n > DOOR_PE_PREFIX) return DOOR_PE_FORMAT;
    DoorPeInfo info;
    const DoorPeStatus st = door_pe_info(b, n, (uint32_t)n, &info);
    if (st != DOOR_PE_OK) return st;

    enum { LAB_RVA = 65536u };
    const unsigned char *coff = b + le32(b + 60);
    const unsigned char *opt = coff + 24, *sec = b + info.section_table;
    if (info.sections != 1 || info.subsystem != 3 ||
        info.image_base != DOOR_USER_TEXT - LAB_RVA ||
        info.image_size != 2 * LAB_RVA ||
        le32(opt + 32) != LAB_RVA || (le16(coff + 22) & 0x2000))
        return DOOR_PE_FORMAT;

    /* No imports, TLS, relocations, or any other loader-managed facilities. */
    const uint32_t directories = le32(opt + 108);
    for (uint32_t i = 0; i < directories; ++i)
        if (le32(opt + 112 + i*8) || le32(opt + 116 + i*8))
            return DOOR_PE_FORMAT;

    static const unsigned char text_name[8] = {'.','t','e','x','t',0,0,0};
    for (unsigned i = 0; i < sizeof text_name; ++i)
        if (sec[i] != text_name[i]) return DOOR_PE_FORMAT;
    const uint32_t bytes = le32(sec + 8), raw = le32(sec + 16), off = le32(sec + 20);
    const uint32_t characteristics = le32(sec + 36);
    if (le32(sec + 12) != LAB_RVA || (characteristics & UINT32_C(0xe0000000)) != UINT32_C(0x60000000) ||
        !bytes || bytes > 4096 || bytes > raw || info.entry_rva < LAB_RVA ||
        info.entry_rva - LAB_RVA >= bytes || !fits(off, bytes, (uint32_t)n))
        return DOOR_PE_FORMAT;
    lab->code = b + off;
    lab->size = bytes;
    lab->entry = info.entry_rva - LAB_RVA;
    return DOOR_PE_OK;
}
