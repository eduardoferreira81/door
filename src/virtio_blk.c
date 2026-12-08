/* Polled, read-only legacy virtio-blk for a disposable QEMU guest. */
#include "virtio_blk.h"
#include "paging.h"
#include "pci.h"
#include "io.h"

enum {
    R_DEV_FEATURES = 0, R_DRV_FEATURES = 4, R_QUEUE_PFN = 8, R_QUEUE_SIZE = 12,
    R_QUEUE_SELECT = 14, R_QUEUE_NOTIFY = 16, R_STATUS = 18, R_ISR = 19,
    R_CAPACITY = 20,
    VIRTIO_RO = 1 << 5, ST_ACK = 1, ST_DRIVER = 2, ST_DRIVER_OK = 4,
    PCI_IO = 1, PCI_MASTER = 4, PCI_NO_INTX = 1 << 10,
    DESC_NEXT = 1, DESC_WRITE = 2, BUFFER_PAGES = 4,
    SPIN_LIMIT = 2000000
};

typedef struct { uint64_t addr; uint32_t size; uint16_t flags, next; } Descriptor;
typedef struct { uint32_t type, reserved; uint64_t sector; } RequestHeader;
_Static_assert(sizeof(Descriptor) == 16 && sizeof(RequestHeader) == 16, "virtio layout");

typedef struct { DoorPciAddress address; bool found; } Search;

static bool find_device(const DoorPciDevice *dev, void *context) {
    if (dev->vendor != 0x1af4 || dev->device_id != 0x1001 ||
        (dev->header & 0x7f) != 0 ||
        (door_pci_read32(dev->address, 0x2c) >> 16) != 2)
        return true;
    Search *result = context;
    result->address = dev->address;
    result->found = true;
    return false;
}

static bool interrupts_are_legacy(DoorPciAddress a, uint32_t pci_status_command) {
    if (!(pci_status_command & (UINT32_C(1) << 20))) return true;
    uint8_t cap = (uint8_t)door_pci_read32(a, 0x34);
    for (unsigned limit = 0; cap && limit < 48; ++limit) {
        if (cap < 0x40 || (cap & 3)) return false;
        const uint32_t head = door_pci_read32(a, cap);
        const uint8_t type = (uint8_t)head;
        /* An enabled MSI-X capability changes the legacy config offset. */
        if ((type == 0x11 && (head >> 31)) ||
            (type == 0x05 && ((head >> 16) & 1))) return false;
        cap = (uint8_t)(head >> 8);
    }
    return !cap;
}

static void io_barrier(void) {
    __asm__ volatile("mfence" ::: "memory");
}

static bool reset_device(uint16_t base) {
    door_out8(base + R_STATUS, 0);
    for (unsigned spin = 0; spin < SPIN_LIMIT; ++spin) {
        if (!door_in8(base + R_STATUS)) return true;
        __asm__ volatile("pause");
    }
    return false;
}

DoorBlockStatus door_block_read(PagePool *pool, uint64_t sector,
                                unsigned char data[DOOR_SECTOR_BYTES]) {
    if (!pool || !data) return DOOR_BLOCK_IO;
    Search device = {{0, 0, 0}, false};
    door_pci_scan(find_device, &device);
    if (!device.found) return DOOR_BLOCK_UNAVAILABLE;
    const DoorPciAddress a = device.address;
    const uint32_t bar = door_pci_read32(a, 0x10);
    const uint32_t base_address = bar & ~UINT32_C(3);
    if (!(bar & 1) || !base_address || base_address > UINT16_MAX - (R_CAPACITY + 7))
        return DOOR_BLOCK_UNAVAILABLE;
    const uint16_t base = (uint16_t)base_address;
    const uint32_t command_status = door_pci_read32(a, 4);
    if (!interrupts_are_legacy(a, command_status)) return DOOR_BLOCK_UNAVAILABLE;
    const uint16_t command = (uint16_t)command_status;
    door_pci_write_command(a, command | PCI_IO);
    if (!(door_in32(base + R_DEV_FEATURES) & VIRTIO_RO)) {
        door_pci_write_command(a, command);
        return DOOR_BLOCK_UNAVAILABLE;
    }
    door_pci_write_command(a, (command & ~PCI_MASTER) | PCI_IO | PCI_NO_INTX);

    uintptr_t frames[BUFFER_PAGES];
    unsigned allocated = 0;
    bool online = false, release = true, buffers_live = false;
    DoorBlockStatus result = DOOR_BLOCK_IO;
    if (!reset_device(base)) goto done;
    door_out8(base + R_STATUS, ST_ACK | ST_DRIVER);
    if (!(door_in32(base + R_DEV_FEATURES) & VIRTIO_RO)) {
        result = DOOR_BLOCK_UNAVAILABLE;
        goto done;
    }
    door_out32(base + R_DRV_FEATURES, VIRTIO_RO);
    const uint64_t capacity_low = door_in32(base + R_CAPACITY);
    const uint64_t capacity = capacity_low | ((uint64_t)door_in32(base + R_CAPACITY + 4) << 32);
    if (sector >= capacity) {
        result = DOOR_BLOCK_RANGE;
        goto done;
    }

    door_out16(base + R_QUEUE_SELECT, 0);
    const unsigned size = door_in16(base + R_QUEUE_SIZE);
    if (size < 4 || size > 256 || (size & (size - 1)) || door_in32(base + R_QUEUE_PFN))
        goto done;
    while (allocated < BUFFER_PAGES) {
        const uintptr_t frame = pool_alloc(pool);
        if (!frame) goto done;
        frames[allocated++] = frame;
        if (frame != frames[0] + (allocated - 1u) * DOOR_PAGE_SIZE) goto done;
    }
    const uintptr_t ring = frames[0];
    if (!door_writable_identity_range(ring, BUFFER_PAGES) || ring >> 32) goto done;
    buffers_live = true;
    volatile unsigned char *bytes = (volatile unsigned char *)ring;
    for (unsigned i = 0; i < BUFFER_PAGES * DOOR_PAGE_SIZE; ++i) bytes[i] = 0;

    const unsigned avail_offset = size * sizeof(Descriptor);
    const unsigned used_offset = (avail_offset + 6u + size * 2u + DOOR_PAGE_SIZE - 1u) &
                                 ~(DOOR_PAGE_SIZE - 1u);
    if (used_offset + 6u + 8u * size > 3u * DOOR_PAGE_SIZE) goto done;
    volatile Descriptor *desc = (volatile Descriptor *)ring;
    volatile uint16_t *avail = (volatile uint16_t *)(ring + avail_offset);
    volatile uint16_t *used = (volatile uint16_t *)(ring + used_offset);
    const uintptr_t request = frames[3];
    volatile RequestHeader *header = (volatile RequestHeader *)request;
    volatile unsigned char *payload = (volatile unsigned char *)(request + sizeof(*header));
    volatile unsigned char *status = payload + DOOR_SECTOR_BYTES;
    header->type = 0; /* VIRTIO_BLK_T_IN; this driver has no write request. */
    header->sector = sector;
    *status = 0xff;
    desc[0] = (Descriptor){request, sizeof(*header), DESC_NEXT, 1};
    desc[1] = (Descriptor){(uintptr_t)payload, DOOR_SECTOR_BYTES, DESC_NEXT | DESC_WRITE, 2};
    desc[2] = (Descriptor){(uintptr_t)status, 1, DESC_WRITE, 0};
    avail[0] = 1; /* VIRTQ_AVAIL_F_NO_INTERRUPT */
    avail[2] = 0;

    door_out32(base + R_QUEUE_PFN, (uint32_t)(ring / DOOR_PAGE_SIZE));
    door_pci_write_command(a, command | PCI_IO | PCI_NO_INTX | PCI_MASTER);
    online = true;
    door_out8(base + R_STATUS, ST_ACK | ST_DRIVER | ST_DRIVER_OK);
    io_barrier();
    avail[1] = 1;
    io_barrier();
    door_out16(base + R_QUEUE_NOTIFY, 0);
    for (unsigned spin = 0; spin < SPIN_LIMIT && used[1] == 0; ++spin)
        __asm__ volatile("pause");
    io_barrier();
    if (used[1] == 1 && used[2] == 0 && used[3] == 0 && *status == 0 &&
        ((uint32_t)used[4] | ((uint32_t)used[5] << 16)) == DOOR_SECTOR_BYTES + 1u) {
        for (unsigned i = 0; i < DOOR_SECTOR_BYTES; ++i) data[i] = payload[i];
        result = DOOR_BLOCK_OK;
    }
    (void)door_in8(base + R_ISR);
done:
    if (!reset_device(base)) {
        /* A device that didn't acknowledge reset might still own DMA memory. */
        release = !online;
        result = DOOR_BLOCK_IO;
    }
    door_pci_write_command(a, release ? command : (command & ~PCI_MASTER));
    if (release) {
        io_barrier();
        if (buffers_live)
            for (unsigned i = 0; i < BUFFER_PAGES * DOOR_PAGE_SIZE; ++i)
                ((volatile unsigned char *)frames[0])[i] = 0;
        while (allocated)
            if (!pool_free(pool, frames[--allocated])) result = DOOR_BLOCK_IO;
    }
    return result;
}
