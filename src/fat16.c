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
    const uint32_t serial = b[38] == 0x29 ? le32(b + 39) : 0;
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
    fs->serial = serial;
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

typedef struct {
    uint32_t size;
    uint64_t file_id;
    uint16_t first, created_date, created_time, accessed_date, modified_date, modified_time;
    uint8_t attributes, created_fraction;
    bool directory;
} FatEntry;
static bool valid_cluster(const DoorFat16 *fs, uint16_t cluster) {
    return cluster >= 2 && cluster < 0xfff0 && cluster <= fs->clusters + 1;
}

static uint32_t cluster_start(const DoorFat16 *fs, uint16_t cluster) {
    return fs->data + (uint32_t)(cluster - 2u) * fs->per_cluster;
}

static bool next_cluster(const DoorFat16 *fs, uint16_t cluster, uint16_t *next,
                         unsigned char *scratch) {
    const unsigned offset = (unsigned)cluster * 2;
    if (!fs->read(fs->context, fs->fat + offset / DOOR_FAT_SECTOR, scratch)) return false;
    *next = le16(scratch + offset % DOOR_FAT_SECTOR);
    return true;
}

static void directory_init(DoorFatDirectory *dir, const DoorFat16 *fs, uint16_t cluster) {
    dir->fs = fs;
    dir->status = DOOR_FAT_OK;
    dir->cluster = cluster;
    dir->sector_index = dir->sectors = dir->visited = 0;
    dir->slot = DOOR_FAT_SECTOR / 32;
}

static DoorFatStatus directory_sector(DoorFatDirectory *dir) {
    const DoorFat16 *fs = dir->fs;
    if (!dir->cluster) {
        if (dir->sector_index == fs->root_entries / 16) return DOOR_FAT_MISSING;
        dir->lba = fs->root + dir->sector_index;
    } else {
        if (dir->sector_index == fs->per_cluster) {
            uint16_t next;
            if (!next_cluster(fs, dir->cluster, &next, dir->sector)) return DOOR_FAT_IO;
            if (next >= 0xfff8) return DOOR_FAT_MISSING;
            if (!valid_cluster(fs, next)) return DOOR_FAT_FORMAT;
            dir->cluster = next;
            dir->sector_index = 0;
        }
        if (!dir->sector_index) {
            for (unsigned i = 0; i < dir->visited; ++i)
                if (dir->chain[i] == dir->cluster) return DOOR_FAT_FORMAT;
            if (dir->visited == DOOR_FAT_DIR_SECTORS) return DOOR_FAT_TOO_BIG;
            dir->chain[dir->visited++] = dir->cluster;
        }
        dir->lba = cluster_start(fs, dir->cluster) + dir->sector_index;
    }
    if (dir->sectors == DOOR_FAT_DIR_SECTORS) return DOOR_FAT_TOO_BIG;
    if (!fs->read(fs->context, dir->lba, dir->sector)) return DOOR_FAT_IO;
    ++dir->sectors;
    ++dir->sector_index;
    dir->slot = 0;
    return DOOR_FAT_OK;
}

static DoorFatStatus directory_next(DoorFatDirectory *dir, char name[13],
                                    const unsigned char **raw, uint64_t *id) {
    if (!dir || !dir->fs || !dir->fs->read) return DOOR_FAT_FORMAT;
    while (dir->status == DOOR_FAT_OK) {
        if (dir->slot == DOOR_FAT_SECTOR / 32) {
            dir->status = directory_sector(dir);
            if (dir->status != DOOR_FAT_OK) break;
        }
        const unsigned slot = dir->slot++;
        const unsigned char *e = dir->sector + slot * 32;
        if (!e[0]) { dir->status = DOOR_FAT_MISSING; break; }
        if (e[0] == 0xe5 || (e[11] & 0xc8)) continue; /* Deleted, LFN, volume label. */
        if (!short_name(e, name)) continue; /* Also excludes '.' and '..'. */
        *raw = e;
        *id = (uint64_t)dir->lba * (DOOR_FAT_SECTOR / 32) + slot;
        return DOOR_FAT_OK;
    }
    return dir->status;
}

static DoorFatStatus entry_decode(const unsigned char *e, uint64_t id, FatEntry *entry) {
    const bool dir = (e[11] & 0x10) != 0;
    if (le16(e + 20) || (dir && le32(e + 28))) return DOOR_FAT_FORMAT;
    *entry = (FatEntry){
        .first = le16(e + 26), .file_id = id, .size = le32(e + 28), .directory = dir,
        .attributes = e[11] & 0x37u, .created_fraction = e[13],
        .created_time = le16(e + 14), .created_date = le16(e + 16),
        .accessed_date = le16(e + 18), .modified_time = le16(e + 22),
        .modified_date = le16(e + 24),
    };
    return DOOR_FAT_OK;
}

static DoorFatStatus scan_directory(const DoorFat16 *fs, uint16_t cluster, const char *find,
                                    FatEntry *match, DoorFatList visit, void *context) {
    DoorFatDirectory dir;
    directory_init(&dir, fs, cluster);
    char name[13];
    const unsigned char *raw;
    uint64_t id;
    DoorFatStatus status;
    while ((status = directory_next(&dir, name, &raw, &id)) == DOOR_FAT_OK) {
        if (find && equal_name(find, name)) return entry_decode(raw, id, match);
        if (visit) visit(context, name, (raw[11] & DOOR_FAT_ATTR_DIRECTORY) != 0);
    }
    return !find && status == DOOR_FAT_MISSING ? DOOR_FAT_OK : status;
}

static DoorFatStatus lookup(const DoorFat16 *fs, const char *path, FatEntry *entry) {
    uint16_t directory = 0;
    for (unsigned depth = 0; depth < 4; ++depth) {
        char name[13];
        unsigned pos = 0;
        while (*path && *path != '/') {
            if (pos == sizeof name - 1) return DOOR_FAT_NAME;
            name[pos++] = *path++;
        }
        name[pos] = 0;
        if (!request_name(name) || (*path && !path[1])) return DOOR_FAT_NAME;
        const DoorFatStatus status = scan_directory(fs, directory, name, entry, NULL, NULL);
        if (status != DOOR_FAT_OK) return status;
        if (entry->directory && !valid_cluster(fs, entry->first)) return DOOR_FAT_FORMAT;
        if (!*path) return DOOR_FAT_OK;
        if (!entry->directory) return DOOR_FAT_NOT_DIR;
        directory = entry->first;
        ++path;
    }
    return DOOR_FAT_NAME;
}

DoorFatStatus door_fat_list(const DoorFat16 *fs, const char *path,
                            DoorFatList visit, void *ctx) {
    uint16_t cluster = 0;
    if (path && *path) {
        FatEntry entry;
        const DoorFatStatus status = lookup(fs, path, &entry);
        if (status != DOOR_FAT_OK) return status;
        if (!entry.directory) return DOOR_FAT_NOT_DIR;
        cluster = entry.first;
    }
    return scan_directory(fs, cluster, NULL, NULL, visit, ctx);
}

static DoorFatMeta entry_metadata(FatEntry entry) {
    return (DoorFatMeta){
        .size = entry.size, .attributes = entry.attributes,
        .created_date = entry.created_date, .created_time = entry.created_time,
        .accessed_date = entry.accessed_date, .created_fraction = entry.created_fraction,
        .modified_date = entry.modified_date, .modified_time = entry.modified_time,
    };
}

DoorFatStatus door_fat_directory_open(const DoorFat16 *fs, const char *path,
                                      DoorFatDirectory *dir) {
    if (!dir) return DOOR_FAT_FORMAT;
    dir->fs = NULL;
    if (!fs || !fs->read) return DOOR_FAT_FORMAT;
    uint16_t cluster = 0;
    if (path && *path) {
        FatEntry entry;
        const DoorFatStatus status = lookup(fs, path, &entry);
        if (status != DOOR_FAT_OK) return status;
        if (!entry.directory) return DOOR_FAT_NOT_DIR;
        cluster = entry.first;
    }
    directory_init(dir, fs, cluster);
    return DOOR_FAT_OK;
}

static DoorFatStatus directory_result(DoorFatDirectory *dir, const char name[13],
                                      const unsigned char *raw, uint64_t id,
                                      DoorFatDirEntry *out) {
    FatEntry entry;
    const DoorFatStatus status = entry_decode(raw, id, &entry);
    if (status != DOOR_FAT_OK ||
        (entry.directory ? !valid_cluster(dir->fs, entry.first) :
         (entry.size ? !valid_cluster(dir->fs, entry.first) : entry.first != 0))) {
        dir->status = DOOR_FAT_FORMAT;
        return dir->status;
    }
    unsigned pos = 0;
    while (name[pos]) { out->name[pos] = name[pos]; ++pos; }
    for (; pos < sizeof out->name; ++pos) out->name[pos] = 0;
    out->meta = entry_metadata(entry);
    out->file_id = id;
    return DOOR_FAT_OK;
}

DoorFatStatus door_fat_directory_next(DoorFatDirectory *dir, DoorFatDirEntry *out) {
    if (!out) return DOOR_FAT_FORMAT;
    char name[13] = {0};
    const unsigned char *raw;
    uint64_t id;
    const DoorFatStatus status = directory_next(dir, name, &raw, &id);
    return status == DOOR_FAT_OK ? directory_result(dir, name, raw, id, out) : status;
}

static bool short_pattern(const char *src, char out[13]) {
    unsigned len = 0, part = 0;
    bool dot = false;
    while (*src) {
        const char c = upper(*src++);
        if (len == 12) return false;
        if (c == '.') {
            if (!part || dot) return false;
            dot = true;
            part = 0;
        } else {
            if (c != '*' && c != '?' && !name_char(c)) return false;
            if (++part > (dot ? 3u : 8u)) return false;
        }
        out[len++] = c;
    }
    if (!part) return false;
    out[len] = 0;
    if (len == 3 && out[0] == '*' && out[1] == '.' && out[2] == '*') out[1] = 0;
    return true;
}

static bool matches_pattern(const char *name, const char *pattern) {
    /* Remember only the last star. Both strings fit in 12 ASCII characters. */
    const char *after_star = NULL, *star_end = NULL;
    while (*name) {
        if (*pattern == '*') {
            after_star = ++pattern;
            star_end = name;
        } else if (*pattern == *name || (*pattern == '?' && *name != '.')) {
            ++pattern;
            ++name;
        } else if (after_star) {
            name = ++star_end;
            pattern = after_star;
        } else return false;
    }
    while (*pattern == '*') ++pattern;
    return !*pattern;
}

DoorFatStatus door_fat_search_open(const DoorFat16 *fs, const char *path, DoorFatSearch *s) {
    if (!s) return DOOR_FAT_FORMAT;
    s->cursor.fs = NULL;
    if (!path || !*path) return DOOR_FAT_NAME;
    char parent[39]; /* Three 8.3 components plus two separators and NUL. */
    size_t n = 0, leaf = 0;
    unsigned slash = 0;
    for (; path[n]; ++n) {
        if (n == 51) return DOOR_FAT_NAME;
        if (path[n] == '/') {
            if (n == leaf || ++slash > 3) return DOOR_FAT_NAME;
            leaf = n + 1;
        }
    }
    if (!short_pattern(path + leaf, s->pattern)) return DOOR_FAT_NAME;
    if (leaf) {
        if (leaf > sizeof parent) return DOOR_FAT_NAME;
        for (size_t i = 0; i + 1 < leaf; ++i) parent[i] = path[i];
        parent[leaf - 1] = 0;
    }
    return door_fat_directory_open(fs, leaf ? parent : NULL, &s->cursor);
}

DoorFatStatus door_fat_search_next(DoorFatSearch *s, DoorFatDirEntry *out) {
    if (!s || !out) return DOOR_FAT_FORMAT;
    char name[13] = {0};
    const unsigned char *raw;
    uint64_t id;
    DoorFatStatus status;
    while ((status = directory_next(&s->cursor, name, &raw, &id)) == DOOR_FAT_OK) {
        if (matches_pattern(name, s->pattern))
            return directory_result(&s->cursor, name, raw, id, out);
    }
    return status;
}

DoorFatStatus door_fat_stat(const DoorFat16 *fs, const char *path, DoorFatMeta *out) {
    if (!fs || !fs->read || !out) return DOOR_FAT_FORMAT;
    if (!path || !*path) {
        *out = (DoorFatMeta){.attributes = DOOR_FAT_ATTR_DIRECTORY};
        return DOOR_FAT_OK;
    }
    FatEntry entry;
    DoorFatStatus status = lookup(fs, path, &entry);
    if (status != DOOR_FAT_OK) return status;
    if (!entry.directory && ((!entry.size && entry.first) ||
                            (entry.size && !valid_cluster(fs, entry.first))))
        return DOOR_FAT_FORMAT;
    *out = entry_metadata(entry);
    return DOOR_FAT_OK;
}

static DoorFatStatus read_file(const DoorFat16 *fs, const char *name, unsigned char *out,
                               size_t capacity, size_t *size, uint32_t *file_size,
                               bool prefix) {
    *size = 0;
    FatEntry file;
    DoorFatStatus status = lookup(fs, name, &file);
    if (status != DOOR_FAT_OK) return status;
    if (file.directory) return DOOR_FAT_IS_DIR;
    const size_t limit = prefix ? DOOR_FAT_INSPECT_LIMIT : DOOR_FAT_TEXT_LIMIT;
    if (capacity > limit) capacity = limit;
    if (!prefix && file.size > capacity) return DOOR_FAT_TOO_BIG;
    if (!file.size && file.first) return DOOR_FAT_FORMAT;
    const size_t length = file.size < capacity ? file.size : capacity;

    uint16_t cluster = file.first;
    unsigned char b[DOOR_FAT_SECTOR];
    size_t used = 0, count_seen = 0;
    uint16_t seen[DOOR_FAT_INSPECT_LIMIT / DOOR_FAT_SECTOR];
    while (used < length) {
        if (!valid_cluster(fs, cluster) || count_seen == sizeof seen / sizeof seen[0])
            return DOOR_FAT_FORMAT;
        for (size_t i = 0; i < count_seen; ++i)
            if (seen[i] == cluster) return DOOR_FAT_FORMAT;
        seen[count_seen++] = cluster;
        const uint32_t start = cluster_start(fs, cluster);
        for (unsigned s = 0; s < fs->per_cluster && used < length; ++s) {
            if (!fs->read(fs->context, start + s, b)) return DOOR_FAT_IO;
            const size_t remaining = length - used;
            const size_t count = remaining < sizeof b ? remaining : sizeof b;
            for (size_t i = 0; i < count; ++i) out[used + i] = b[i];
            used += count;
        }
        /* Do not look beyond the prefix, but validate EOC for complete reads. */
        if (used == length && length < file.size) break;
        if (!next_cluster(fs, cluster, &cluster, b)) return DOOR_FAT_IO;
    }
    if (length && length == file.size && cluster < 0xfff8) return DOOR_FAT_FORMAT;
    if (file_size) *file_size = file.size;
    *size = used;
    return DOOR_FAT_OK;
}

DoorFatStatus door_fat_read(const DoorFat16 *fs, const char *name, unsigned char *out,
                           size_t capacity, size_t *size) {
    return read_file(fs, name, out, capacity, size, NULL, false);
}

DoorFatStatus door_fat_prefix(const DoorFat16 *fs, const char *name, unsigned char *out,
                              size_t capacity, size_t *copied, uint32_t *file_size) {
    *file_size = 0;
    return read_file(fs, name, out, capacity, copied, file_size, true);
}

DoorFatStatus door_fat_open(const DoorFat16 *fs, const char *path, DoorFatFile *out) {
    if (!out) return DOOR_FAT_FORMAT;
    out->fs = NULL;
    FatEntry file;
    const DoorFatStatus status = lookup(fs, path, &file);
    if (status != DOOR_FAT_OK) return status;
    if (file.directory) return DOOR_FAT_IS_DIR;
    if ((!file.size && file.first) || (file.size && !valid_cluster(fs, file.first)))
        return DOOR_FAT_FORMAT;
    for (size_t i = 0; i < sizeof out->seen; ++i) out->seen[i] = 0;
    out->indexed = file.size ? 1 : 0;
    out->chain[0] = file.first;
    out->seen[file.first / 8u] = (unsigned char)(1u << (file.first % 8u));
    out->size = file.size;
    out->meta = entry_metadata(file);
    out->file_id = file.file_id;
    out->fat_tag = out->data_tag = UINT32_MAX;
    out->fs = fs;
    return DOOR_FAT_OK;
}

static DoorFatStatus cached_sector(const DoorFat16 *fs, uint32_t lba,
                                   uint32_t *tag, unsigned char *bytes) {
    if (lba != *tag) {
        *tag = UINT32_MAX;
        if (!fs->read(fs->context, lba, bytes)) return DOOR_FAT_IO;
        *tag = lba;
    }
    return DOOR_FAT_OK;
}

static DoorFatStatus file_next(DoorFatFile *file, uint16_t from, uint16_t *next) {
    const unsigned at = (unsigned)from * 2;
    const DoorFatStatus st = cached_sector(file->fs, file->fs->fat + at / DOOR_FAT_SECTOR,
                                          &file->fat_tag, file->fat_sector);
    if (st == DOOR_FAT_OK) *next = le16(file->fat_sector + at % DOOR_FAT_SECTOR);
    return st;
}

static DoorFatStatus file_index_to(DoorFatFile *file, uint32_t last) {
    if (last >= DOOR_FAT_RANGE_CLUSTERS) return DOOR_FAT_TOO_BIG;
    while (file->indexed <= last) {
        uint16_t next;
        const DoorFatStatus st = file_next(file, file->chain[file->indexed - 1u], &next);
        if (st != DOOR_FAT_OK) return st;
        if (!valid_cluster(file->fs, next)) return DOOR_FAT_FORMAT;
        const unsigned char flag = (unsigned char)(1u << (next % 8u));
        if (file->seen[next / 8u] & flag) return DOOR_FAT_FORMAT;
        file->seen[next / 8u] |= flag;
        file->chain[file->indexed++] = next;
    }
    return DOOR_FAT_OK;
}

static DoorFatStatus file_end(DoorFatFile *file, uint32_t last) {
    uint16_t end;
    const DoorFatStatus st = file_next(file, file->chain[last], &end);
    if (st != DOOR_FAT_OK) return st;
    return end < 0xfff8 ? DOOR_FAT_FORMAT : DOOR_FAT_OK;
}

DoorFatStatus door_fat_allocation(DoorFatFile *file, uint64_t *bytes) {
    if (!file || !file->fs || !bytes) return DOOR_FAT_FORMAT;
    if (!file->size) {
        *bytes = 0;
        return DOOR_FAT_OK;
    }
    const uint32_t cluster_bytes = file->fs->per_cluster * DOOR_FAT_SECTOR;
    const uint32_t last = (file->size - 1u) / cluster_bytes;
    DoorFatStatus st = file_index_to(file, last);
    if (st != DOOR_FAT_OK) return st;
    st = file_end(file, last);
    if (st != DOOR_FAT_OK) return st;
    *bytes = (uint64_t)(last + 1u) * cluster_bytes;
    return DOOR_FAT_OK;
}

DoorFatStatus door_fat_read_at(DoorFatFile *file, uint32_t offset,
                               unsigned char *out, size_t n) {
    if (!file || !file->fs || (n && !out) || offset > file->size || n > file->size - offset)
        return DOOR_FAT_FORMAT;
    if (!n) return DOOR_FAT_OK;
    const uint32_t cluster_bytes = file->fs->per_cluster * DOOR_FAT_SECTOR;
    const uint32_t last = (offset + (uint32_t)n - 1u) / cluster_bytes;
    const DoorFatStatus indexed = file_index_to(file, last);
    if (indexed != DOOR_FAT_OK) return indexed;
    if (offset + n == file->size) {
        const DoorFatStatus st = file_end(file, last);
        if (st != DOOR_FAT_OK) return st;
    }
    while (n) {
        const unsigned in_sector = offset % DOOR_FAT_SECTOR;
        const uint32_t lba = cluster_start(file->fs, file->chain[offset / cluster_bytes]) +
                             (offset % cluster_bytes) / DOOR_FAT_SECTOR;
        const DoorFatStatus st = cached_sector(file->fs, lba, &file->data_tag, file->data_sector);
        if (st != DOOR_FAT_OK) return st;
        size_t chunk = DOOR_FAT_SECTOR - in_sector;
        if (chunk > n) chunk = n;
        for (size_t i = 0; i < chunk; ++i) out[i] = file->data_sector[in_sector + i];
        n -= chunk;
        offset += (uint32_t)chunk;
        out += chunk;
    }
    return DOOR_FAT_OK;
}
