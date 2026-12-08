#include "initramfs.h"
#include "initramfs_data.h"

const DoorArchive door_boot_archive = {initramfs_bytes, sizeof initramfs_bytes};
