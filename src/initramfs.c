#include "initramfs.h"
#include <stdint.h>

static uint32_t little(const unsigned char *p, unsigned n) {
    uint32_t value = 0;
    for (unsigned i = 0; i < n; ++i) value |= (uint32_t)p[i] << (i * 8);
    return value;
}

static bool plain(unsigned char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
           (c >= 'A' && c <= 'Z') || c == '-' || c == '_';
}

static bool scan(DoorArchive archive, unsigned index, const char *needle,
                 DoorBootFile *file) {
    static const unsigned char magic[8] = {'D','O','O','R','F','S','1',0};
    if (!archive.data || archive.size < 12) return false;
    for (unsigned i = 0; i < 8; ++i)
        if (archive.data[i] != magic[i]) return false;
    const uint32_t count = little(archive.data + 8, 4);
    if (!count || count > 16) return false;
    const unsigned char *names[16];
    uint32_t lengths[16];
    size_t pos = 12, found_at = 0;
    uint32_t found_name = 0, found_size = 0;
    for (uint32_t i = 0; i < count; ++i) {
        if (archive.size - pos < 6) return false;
        const uint32_t n = little(archive.data + pos, 2);
        const uint32_t contents = little(archive.data + pos + 2, 4);
        pos += 6;
        if (!n || n > 31 || contents > 8192 || n > archive.size - pos ||
            contents > archive.size - pos - n)
            return false;
        const unsigned char *name = archive.data + pos;
        bool same = needle != 0;
        for (uint32_t j = 0; j < n; ++j) {
            if (!plain(name[j]) && (!j || name[j] != '.')) return false;
            if (same && (unsigned char)needle[j] != name[j]) same = false;
        }
        if (same && needle[n]) same = false;
        for (uint32_t prior = 0; prior < i; ++prior) {
            if (lengths[prior] != n) continue;
            uint32_t j = 0;
            while (j < n && names[prior][j] == name[j]) ++j;
            if (j == n) return false;
        }
        names[i] = name;
        lengths[i] = n;
        if (same || (!needle && i == index)) {
            found_at = pos;
            found_name = n;
            found_size = contents;
        }
        pos += n + contents;
    }
    if (pos != archive.size) return false;
    if (!file) return true;
    if (!found_name) return false;
    for (uint32_t j = 0; j < found_name; ++j)
        file->name[j] = (char)archive.data[found_at + j];
    file->name[found_name] = 0;
    file->data = archive.data + found_at + found_name;
    file->size = found_size;
    return true;
}

bool door_archive_valid(DoorArchive archive) {
    return scan(archive, 0, 0, 0);
}

bool door_archive_at(DoorArchive archive, unsigned index, DoorBootFile *file) {
    return file && scan(archive, index, 0, file);
}

bool door_archive_find(DoorArchive archive, const char *name, DoorBootFile *file) {
    return name && file && scan(archive, 0, name, file);
}
