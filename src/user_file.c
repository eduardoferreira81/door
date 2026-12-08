#include "user_file.h"

static uint32_t le32(const unsigned char *b) {
    return (uint32_t)b[0] | (uint32_t)b[1] << 8 |
           (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}

bool door_app_parse(const unsigned char *b, size_t n, DoorApp *app) {
    static const unsigned char magic[] = {'D','O','O','R','A','P','P','1'};
    if (!b || !app || n <= DOOR_APP_HEADER || n > DOOR_APP_MAX_FILE) return false;
    for (unsigned i = 0; i < sizeof magic; ++i) if (b[i] != magic[i]) return false;
    const uint32_t payload = le32(b + 8), entry = le32(b + 12), flags = le32(b + 16);
    if (flags || payload != n - DOOR_APP_HEADER || entry >= payload) return false;
    app->code = b + DOOR_APP_HEADER;
    app->size = payload;
    app->entry = entry;
    return true;
}
