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

static const unsigned char *in_lab_data(const unsigned char *data, uint32_t size,
                                         uint32_t rdata_rva, uint32_t rva, uint32_t count) {
    return rva >= rdata_rva && fits(rva - rdata_rva, count, size) ?
        data + (rva - rdata_rva) : NULL;
}

static bool overlaps(const unsigned char *a, size_t an,
                     const unsigned char *b, size_t bn) {
    return a < b + bn && b < a + an;
}

/* Only one unbound KERNEL32 descriptor. Pass offsets and enum IDs to the binder. */
static bool lab_imports(const unsigned char *data, uint32_t size,
                        uint32_t rdata_rva, const DoorPeInfo *image, uint32_t iat_dir,
                        uint32_t iat_size, DoorPeLab *out) {
    static const char dll[] = "kernel32.dll";
    static const struct { const char *name; size_t bytes; } names[DOOR_WIN_API_COUNT] = {
        [DOOR_WIN_EXIT] = {"ExitProcess", sizeof "ExitProcess"},
        [DOOR_WIN_STDOUT] = {"GetStdHandle", sizeof "GetStdHandle"},
        [DOOR_WIN_WRITE] = {"WriteFile", sizeof "WriteFile"},
        [DOOR_WIN_COMMAND] = {"GetCommandLineW", sizeof "GetCommandLineW"},
        [DOOR_WIN_PROCESS_HEAP] = {"GetProcessHeap", sizeof "GetProcessHeap"},
        [DOOR_WIN_ALLOC] = {"HeapAlloc", sizeof "HeapAlloc"},
        [DOOR_WIN_FREE] = {"HeapFree", sizeof "HeapFree"},
        [DOOR_WIN_GET_ERROR] = {"GetLastError", sizeof "GetLastError"},
        [DOOR_WIN_SET_ERROR] = {"SetLastError", sizeof "SetLastError"}
    };
    const unsigned char *d = in_lab_data(data, size, rdata_rva, image->import_rva, 40);
    if (image->import_size != 40 || !d || le32(d + 4) || le32(d + 8))
        return false;
    for (unsigned i = 20; i < 40; ++i) if (d[i]) return false;
    const uint32_t lookup = le32(d), dll_rva = le32(d + 12), iat = le32(d + 16);
    if ((iat | lookup) & 7u) return false;
    const unsigned char *name = in_lab_data(data, size, rdata_rva, dll_rva, sizeof dll);
    if (!name || !exact_bytes(name, dll, sizeof dll, true)) return false;

    const unsigned char *hints[DOOR_WIN_API_COUNT];
    unsigned seen = 0;
    for (unsigned i = 0; i <= DOOR_WIN_API_COUNT; ++i) {
        const size_t bytes = (i + 1u) * 8;
        const unsigned char *ilt = in_lab_data(data, size, rdata_rva, lookup, bytes);
        const unsigned char *slots = in_lab_data(data, size, rdata_rva, iat, bytes);
        if (!ilt || !slots || !exact_bytes(slots + i*8, (const char *)ilt + i*8, 8, false))
            return false;
        const uint32_t symbol = le32(ilt + i*8);
        if (le32(ilt + i*8 + 4)) return false;
        if (!symbol) {
            if (!(seen & (1u << DOOR_WIN_EXIT)) ||
                (iat_size && (iat_dir != iat || iat_size != bytes)) ||
                overlaps(slots, bytes, d, 40) || overlaps(slots, bytes, ilt, bytes) ||
                overlaps(slots, bytes, name, sizeof dll))
                return false;
            for (unsigned j = 0; j < i; ++j)
                if (overlaps(slots, bytes, hints[j], 2 + names[out->imports[j]].bytes))
                    return false;
            out->iat_offset = iat - rdata_rva;
            out->import_count = i;
            return true;
        }
        if (i == DOOR_WIN_API_COUNT) return false;
        unsigned id = 0;
        for (; id < DOOR_WIN_API_COUNT; ++id) {
            const unsigned char *hint = in_lab_data(data, size, rdata_rva, symbol, 2 + names[id].bytes);
            if (hint && exact_bytes(hint + 2, names[id].name, names[id].bytes, false)) {
                hints[i] = hint;
                break;
            }
        }
        if (id == DOOR_WIN_API_COUNT || (seen & (1u << id))) return false;
        out->imports[i] = (DoorWinApi)id;
        seen |= 1u << id;
    }
    return false;
}

/* One data page can hold initialized internal pointers. The linker describes
 * fixups in one block; no relocation changes executable or import bytes. */
static bool lab_fixups(const unsigned char *p, uint32_t len, uint64_t preferred,
                       DoorPeLab *lab) {
    const uint32_t page = lab->data_rva;
    if (len < 12 || len % 4 || len > 8 + 4 * DOOR_PE_LAB_MAX_RELOCS ||
        le32(p) != page || le32(p + 4) != len || !lab->data)
        return false;
    for (uint32_t i = 8; i < len; i += 2) {
        const uint16_t entry = le16(p + i);
        if (!entry) continue; /* ABSOLUTE padding. */
        const uint16_t at = entry & 0xfffu;
        if ((entry >> 12) != 10 || (at & 7u) ||
            !fits(at, 8, (uint32_t)lab->data_init) ||
            lab->reloc_count == DOOR_PE_LAB_MAX_RELOCS) return false;
        for (unsigned j = 0; j < lab->reloc_count; ++j)
            if (lab->reloc[j].offset == at) return false;
        const uint64_t value = le32(lab->data + at) | (uint64_t)le32(lab->data + at + 4) << 32;
        if (value < preferred || value - preferred > UINT32_MAX) return false;
        const uint32_t rva = (uint32_t)(value - preferred);
        const uint32_t stride = DOOR_PE_STANDARD_STRIDE;
        if (!((rva >= stride && rva - stride < lab->size) ||
              (rva >= lab->rdata_rva && rva - lab->rdata_rva < lab->rdata_size) ||
              (rva >= page && rva - page < lab->data_size))) return false;
        lab->reloc[lab->reloc_count++] = (DoorPeLabReloc){at, rva};
    }
    return lab->reloc_count != 0;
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
    const bool reloc = info.sections == 4 && align == DOOR_PE_STANDARD_STRIDE;
    const uint16_t coff_flags = le16(coff + 22);
    if (info.sections > (reloc ? 4u : 3u) || info.subsystem != 3 ||
        (coff_flags & 0x2000))
        return DOOR_PE_FORMAT;
    if (!reloc && info.image_base != base) return DOOR_PE_FORMAT;
    if (reloc && (!info.relocation_size || (coff_flags & 1) || !info.image_base ||
                  (info.image_base & 0xffffu) ||
                  info.image_base > UINT64_C(0x0000800000000000) - info.image_size))
        return DOOR_PE_FORMAT;

    const uint32_t directories = le32(opt + 108);
    for (uint32_t i = 0; i < directories; ++i) {
        if ((win && (i == 1 || i == 12)) || (reloc && i == 5)) continue;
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
    result.rdata = result.data = NULL;
    result.rdata_size = result.iat_offset = result.data_init = result.data_size = 0;
    result.import_count = result.reloc_count = result.data_rva = result.rdata_rva = 0;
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
            !len || len > DOOR_PE_LAB_RDATA_PAGES * DOOR_PE_STANDARD_STRIDE ||
            len > rraw || rraw > DOOR_PE_LAB_RDATA_PAGES * DOOR_PE_STANDARD_STRIDE || !fits(roff, len, file) ||
            (off < roff + rraw && roff < off + raw) ||
            !directory(opt, directories, 12, info.image_size, &iat_size, &iat_rva))
            return DOOR_PE_FORMAT;
        st = read(ctx, roff, work->rdata, len);
        if (st != DOOR_PE_OK) return st;
        if (!lab_imports(work->rdata, len, image_end, &info, iat_rva, iat_size, &result))
            return DOOR_PE_FORMAT;
        result.rdata = work->rdata;
        result.rdata_size = len;
        result.rdata_rva = image_end;
        image_end += ((rraw + align - 1u) / align) * align;
        if (info.sections >= 3) {
            const unsigned char *w = r + 40;
            const uint32_t wlen = le32(w + 8), woff = le32(w + 20), wraw = le32(w + 16);
            if (!exact_bytes(w, ".data\0\0", 8, false) ||
                le32(w + 12) != image_end ||
                (le32(w + 36) & UINT32_C(0xe0000000)) != UINT32_C(0xc0000000) ||
                !wlen || wlen > DOOR_PE_LAB_DATA_BYTES ||
                wraw > DOOR_PE_LAB_DATA_INIT_PAGES * DOOR_PE_STANDARD_STRIDE ||
                (!wraw && woff) ||
                (wraw && ((off < woff + wraw && woff < off + raw) ||
                          (roff < woff + wraw && woff < roff + rraw))))
                return DOOR_PE_FORMAT;
            result.data_rva = image_end;
            result.data_size = wlen;
            result.data_init = wraw < wlen ? wraw : wlen;
            if (result.data_init) {
                st = read(ctx, woff, work->data, result.data_init);
                if (st != DOOR_PE_OK) return st;
                result.data = work->data;
            }
            /* Section raw length can include file-alignment padding. */
            image_end += ((max(wlen, wraw) + align - 1u) / align) * align;
            if (reloc) {
                const unsigned char *l = w + 40;
                const uint32_t llen = le32(l + 8), loff = le32(l + 20), lraw = le32(l + 16);
                uint32_t dir_size, dir_rva;
                unsigned char reloc_block[8 + 4 * DOOR_PE_LAB_MAX_RELOCS];
                if (!exact_bytes(l, ".reloc\0", 8, false) ||
                    le32(l + 12) != image_end ||
                    (le32(l + 36) & UINT32_C(0xe0000000)) != UINT32_C(0x40000000) ||
                    !llen || llen > sizeof reloc_block || llen > lraw || lraw > align || !fits(loff, llen, file) ||
                    (off < loff + lraw && loff < off + raw) ||
                    (roff < loff + lraw && loff < roff + rraw) ||
                    (wraw && woff < loff + lraw && loff < woff + wraw) ||
                    !directory(opt, directories, 5, info.image_size, &dir_size, &dir_rva) ||
                    dir_size != llen || dir_rva != image_end)
                    return DOOR_PE_FORMAT;
                st = read(ctx, loff, reloc_block, llen);
                if (st != DOOR_PE_OK) return st;
                if (!lab_fixups(reloc_block, llen, info.image_base, &result)) return DOOR_PE_FORMAT;
                image_end += align;
            }
        }
    }
    if (info.image_size != image_end) return DOOR_PE_FORMAT;
    /* Copy initialized fields only; no C runtime memcpy in the boot image. */
    lab->code = result.code;
    lab->reader = result.reader;
    lab->read_ctx = result.read_ctx;
    lab->code_offset = result.code_offset;
    lab->rdata = result.rdata;
    lab->data = result.data;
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
    lab->reloc_count = result.reloc_count;
    volatile DoorWinApi *imports = lab->imports;
    for (unsigned i = 0; i < result.import_count; ++i) imports[i] = result.imports[i];
    volatile DoorPeLabReloc *fixups = lab->reloc;
    for (unsigned i = 0; i < result.reloc_count; ++i) {
        fixups[i].offset = result.reloc[i].offset;
        fixups[i].rva = result.reloc[i].rva;
    }
    return DOOR_PE_OK;
}
