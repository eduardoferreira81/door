#include "user_file.h"

static uint32_t le32(const unsigned char *b) {
    return (uint32_t)b[0] | (uint32_t)b[1] << 8 |
           (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}

bool door_app_parse(const unsigned char *b, size_t n, DoorApp *app) {
    static const unsigned char magic[] = {'D','O','O','R','A','P','P'};
    if (!b || !app || n <= DOOR_APP_HEADER_V1 || n > DOOR_APP_MAX_FILE) return false;
    for (unsigned i = 0; i < sizeof magic; ++i) if (b[i] != magic[i]) return false;
    size_t header, data_size = 0, bss_size = 0;
    if (b[7] == '1') {
        header = DOOR_APP_HEADER_V1;
    } else if (b[7] == '2') {
        header = DOOR_APP_HEADER_V2;
        if (n <= header) return false;
        data_size = le32(b + 20);
        bss_size = le32(b + 24);
        if (data_size > DOOR_APP_DATA_MAX || bss_size > DOOR_APP_DATA_MAX - data_size ||
            !(data_size || bss_size)) return false;
    } else {
        return false;
    }
    const uint32_t payload = le32(b + 8), entry = le32(b + 12), flags = le32(b + 16);
    if (flags || entry >= payload || payload > n - header ||
        data_size != n - header - payload) return false;
    app->code = b + header;
    app->size = payload;
    app->entry = entry;
    app->data = b + header + payload;
    app->data_size = data_size;
    app->bss_size = bss_size;
    return true;
}
