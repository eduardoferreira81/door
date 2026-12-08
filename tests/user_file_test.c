#include "../src/user_file.h"
#include <assert.h>
#include <string.h>

int main(void) {
    DoorApp app;
    unsigned char b[DOOR_APP_MAX_FILE + 1] = "DOORAPP1";
    b[8] = 3;
    b[12] = 1;
    const size_t n = DOOR_APP_HEADER_V1 + 3;
    assert(door_app_parse(b, n, &app));
    assert(app.code == b + DOOR_APP_HEADER_V1 && app.size == 3 && app.entry == 1);
    for (size_t i = 0; i < n; ++i) assert(!door_app_parse(b, i, &app));
    assert(!door_app_parse(b, sizeof b, &app));
    b[12] = 3;
    assert(!door_app_parse(b, n, &app));
    b[12] = 0;
    b[19] = 1;
    assert(!door_app_parse(b, n, &app));
    b[19] = 0;
    b[11] = 0x80;
    assert(!door_app_parse(b, n, &app));
    b[11] = 0;
    memcpy(b, "NOTDOOR1", 8);
    assert(!door_app_parse(b, n, &app));
    memset(b, 0, sizeof b);
    memcpy(b, "DOORAPP2", 8);
    const size_t v2 = DOOR_APP_HEADER_V2 + 3 + 2;
    b[8] = 3; b[12] = 1; b[20] = 2;
    b[24] = 0xfe; b[25] = 0x0f; /* 4094 zero bytes + 2 from disk. */
    assert(door_app_parse(b, v2, &app));
    assert(app.code == b + DOOR_APP_HEADER_V2 && app.size == 3 && app.entry == 1);
    assert(app.data == b + DOOR_APP_HEADER_V2 + 3 && app.data_size == 2 && app.bss_size == 4094);
    for (size_t i = 0; i < v2; ++i) assert(!door_app_parse(b, i, &app));
    b[24] = 0xff; /* Declared data would exceed one page. */
    assert(!door_app_parse(b, v2, &app));
    b[24] = 0xfe; b[20] = 3; /* Input is short despite segment declarations. */
    assert(!door_app_parse(b, v2, &app));
    b[25] = 0; b[24] = 0; b[20] = 0;
    assert(!door_app_parse(b, DOOR_APP_HEADER_V2 + 3, &app));
    b[24] = 1; /* BSS-only image. */
    assert(door_app_parse(b, DOOR_APP_HEADER_V2 + 3, &app) && !app.data_size && app.bss_size == 1);
    return 0;
}
