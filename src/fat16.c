#include "fat16.h"

static uint16_t le16(const unsigned char *p) {
    return (uint16_t)(p[0] | (unsigned)p[1] << 8);
}

static uint32_t le32(const unsigned char *p) {
    return (uint32_t)le16(p) | (uint32_t)le16(p + 2) << 16;
}

DoorFatStatus door_fat_mount(DoorFat16 *fs, DoorFatRead read, void *ctx) {
    unsigned char b[DOOR_FAT_SECTOR];
    fs->read = NULL;
    if (!read(ctx, 0, b)) return DOOR_FAT_IO;
    const unsigned spc = b[13], copies = b[16];
    const uint32_t reserved = le16(b + 14), entries = le16(b + 17);
    const uint32_t fat_size = le16(b + 22), small = le16(b + 19);
    const uint32_t large = le32(b + 32), sectors = small ? small : large;
    if (le16(b + 510) != 0xaa55 || le16(b + 11) != DOOR_FAT_SECTOR ||
        (b[0] != 0xe9 && (b[0] != 0xeb || b[2] != 0x90)) ||
        !spc || spc > 64 || (spc & (spc - 1u)) ||
        (copies != 1 && copies != 2) || !reserved || !entries || entries > 1024 || entries % 16 ||
        !fat_size || (small && large) || le32(b + 28))
        return DOOR_FAT_FORMAT;
    const uint32_t root = reserved + copies * fat_size;
    const uint32_t data = root + entries / 16;
    if (data >= sectors) return DOOR_FAT_FORMAT;
    const uint32_t clusters = (sectors - data) / spc;
    if (clusters < 4085 || clusters >= 65525 ||
        clusters + 2 > fat_size * (DOOR_FAT_SECTOR / 2))
        return DOOR_FAT_FORMAT;
    /* Confirm the advertised volume fits the underlying block device. */
    if (!read(ctx, sectors - 1, b)) return DOOR_FAT_IO;
    fs->read = read;
    fs->context = ctx;
    fs->fat = reserved;
    fs->root = root;
    fs->data = data;
    fs->clusters = clusters;
    fs->root_entries = (uint16_t)entries;
    fs->per_cluster = (uint8_t)spc;
    return DOOR_FAT_OK;
}

static char upper(char c) {
    return c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c;
}

/* Use a safe printable subset in this diagnostic console. */
static bool name_char(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == '_' || c == '-' || c == '~';
}

static bool short_name(const unsigned char *entry, char name[13]) {
    unsigned n = 0;
    for (unsigned field = 0; field < 2; ++field) {
        const unsigned start = field ? 8 : 0, width = field ? 3 : 8;
        if (field && entry[start] != ' ') name[n++] = '.';
        bool pad = false;
        for (unsigned i = 0; i < width; ++i) {
            const char c = upper((char)entry[start + i]);
            if (c == ' ') pad = true;
            else {
                if (pad || !name_char(c)) return false;
                name[n++] = c;
            }
        }
        if (!n) return false;
    }
    name[n] = 0;
    return true;
}

static bool request_name(const char *name) {
    unsigned base = 0, ext = 0;
    bool dot = false;
    for (; *name; ++name) {
        if (*name == '.' && base && !dot) dot = true;
        else if (!name_char(upper(*name))) return false;
        else if (dot) { if (++ext > 3) return false; }
        else if (++base > 8) return false;
    }
    return base && (!dot || ext);
}

static bool equal_name(const char *a, const char *b) {
    while (*b && upper(*a) == *b) { ++a; ++b; }
    return !*a && !*b;
}

typedef struct { uint32_t size; uint16_t first; } FatEntry;

static DoorFatStatus root_walk(const DoorFat16 *fs, const char *find,
                               FatEntry *file, DoorFatList visit, void *context) {
    if (!fs->read) return DOOR_FAT_FORMAT;
    unsigned char b[DOOR_FAT_SECTOR];
    for (unsigned i = 0; i < fs->root_entries; ++i) {
        if (!(i % 16) && !fs->read(fs->context, fs->root + i / 16, b))
            return DOOR_FAT_IO;
        const unsigned char *e = b + (i % 16) * 32;
        if (!e[0]) break;
        /* Deleted entry, long name, volume label or directory. */
        if (e[0] == 0xe5 || (e[11] & 0xd8)) continue;
        char name[13];
        if (!short_name(e, name)) continue;
        if (find && equal_name(find, name)) {
            if (le16(e + 20)) return DOOR_FAT_FORMAT;
            file->first = le16(e + 26);
            file->size = le32(e + 28);
            return DOOR_FAT_OK;
        }
        if (visit) visit(context, name);
    }
    return find ? DOOR_FAT_MISSING : DOOR_FAT_OK;
}

DoorFatStatus door_fat_list(const DoorFat16 *fs, DoorFatList visit, void *ctx) {
    return root_walk(fs, NULL, NULL, visit, ctx);
}

DoorFatStatus door_fat_read(const DoorFat16 *fs, const char *name, unsigned char *out,
                           size_t capacity, size_t *size) {
    *size = 0;
    if (!request_name(name)) return DOOR_FAT_NAME;
    FatEntry file;
    DoorFatStatus status = root_walk(fs, name, &file, NULL, NULL);
    if (status != DOOR_FAT_OK) return status;
    if (file.size > capacity || file.size > DOOR_FAT_TEXT_LIMIT) return DOOR_FAT_TOO_BIG;
    if (!file.size) return file.first ? DOOR_FAT_FORMAT : DOOR_FAT_OK;

    uint16_t cluster = file.first;
    unsigned char b[DOOR_FAT_SECTOR];
    size_t used = 0;
    /* The byte limit bounds reads; requiring exact end-of-chain rejects cycles. */
    while (used < file.size) {
        if (cluster < 2 || cluster >= 0xfff0 || cluster > fs->clusters + 1)
            return DOOR_FAT_FORMAT;
        const uint32_t start = fs->data + (uint32_t)(cluster - 2u) * fs->per_cluster;
        for (unsigned s = 0; s < fs->per_cluster && used < file.size; ++s) {
            if (!fs->read(fs->context, start + s, b)) return DOOR_FAT_IO;
            const size_t remaining = file.size - used;
            const size_t count = remaining < sizeof b ? remaining : sizeof b;
            for (size_t i = 0; i < count; ++i) out[used + i] = b[i];
            used += count;
        }
        const unsigned offset = (unsigned)cluster * 2;
        if (!fs->read(fs->context, fs->fat + offset / sizeof b, b)) return DOOR_FAT_IO;
        cluster = le16(b + offset % sizeof b);
    }
    if (cluster < 0xfff8) return DOOR_FAT_FORMAT;
    *size = used;
    return DOOR_FAT_OK;
}
