#include "../src/user_file.h"
#include <assert.h>
#include <string.h>

int main(void) {
    DoorApp app;
    unsigned char b[DOOR_APP_MAX_FILE + 1] = "DOORAPP1";
    b[8] = 3;
    b[12] = 1;
    const size_t n = DOOR_APP_HEADER + 3;
    assert(door_app_parse(b, n, &app));
    assert(app.code == b + DOOR_APP_HEADER && app.size == 3 && app.entry == 1);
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
    return 0;
}
