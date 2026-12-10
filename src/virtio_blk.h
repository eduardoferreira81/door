#ifndef DOOR_VIRTIO_BLK_H
#define DOOR_VIRTIO_BLK_H
#include "page_pool.h"

#define DOOR_SECTOR_BYTES 512u
typedef enum { DOOR_BLOCK_OK, DOOR_BLOCK_UNAVAILABLE, DOOR_BLOCK_RANGE, DOOR_BLOCK_IO } DoorBlockStatus;
/* Read one sector from the first supported PCI virtio read-only disk. */
DoorBlockStatus door_block_read(PagePool *pool, uint64_t sector,
                                unsigned char data[DOOR_SECTOR_BYTES]);
#endif
