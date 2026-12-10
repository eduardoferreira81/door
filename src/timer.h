#ifndef DOOR_TIMER_H
#define DOOR_TIMER_H
#include <stdbool.h>
enum { DOOR_TIMER_VECTOR = 0x40, DOOR_SPURIOUS_VECTOR = 0xff };
bool door_timer_begin_slice(void);
void door_timer_end_slice(void);
#endif
