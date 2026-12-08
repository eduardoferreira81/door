#ifndef DOOR_SEGMENTS_H
#define DOOR_SEGMENTS_H
#define DOOR_KERNEL_CODE 0x08
#define DOOR_KERNEL_DATA 0x10
#define DOOR_USER_DATA 0x1b
#define DOOR_USER_CODE 0x23
#define DOOR_TASK_SELECTOR 0x28
#define DOOR_EMERGENCY_STACK_SIZE 16384
#ifndef __ASSEMBLER__
#include <stdbool.h>
bool door_segments_init(void);
#endif
#endif
