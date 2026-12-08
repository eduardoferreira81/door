#include "door_sdk.h"

static volatile unsigned initial = 7;
static volatile unsigned zero_initial;

int door_main(void) {
    if (initial != 7 || zero_initial != 0) return 1;
    zero_initial = 6;
    initial *= zero_initial;
    if (door_print("OLA DOOR, DE UM PROGRAMA EM C\n") != 0) return 2;
    return (int)initial;
}
