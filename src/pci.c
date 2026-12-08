/* Legacy PCI configuration access for the single-core QEMU target. */
#include "pci.h"
#include "io.h"

static uint32_t config_address(DoorPciAddress a, uint8_t offset) {
    return (UINT32_C(1) << 31) | ((uint32_t)a.bus << 16) |
           ((uint32_t)a.device << 11) | ((uint32_t)a.function << 8) |
           (offset & 0xfcu);
}

uint32_t door_pci_read32(DoorPciAddress a, uint8_t offset) {
    door_out32(0xcf8, config_address(a, offset));
    return door_in32(0xcfc);
}

void door_pci_write_command(DoorPciAddress a, uint16_t command) {
    door_out32(0xcf8, config_address(a, 4));
    door_out16(0xcfc, command); /* Never write the adjacent PCI status word. */
}

void door_pci_scan(bool (*visit)(const DoorPciDevice *, void *), void *context) {
    uint8_t buses[256];
    uint32_t seen[8] = {1};
    unsigned head = 0, tail = 1;
    buses[0] = 0;
    while (head < tail) {
        const uint8_t bus = buses[head++];
        for (unsigned device = 0; device < 32; ++device) {
            DoorPciAddress a = {bus, (uint8_t)device, 0};
            unsigned functions = 1;
            for (unsigned fn = 0; fn < functions; ++fn) {
                a.function = (uint8_t)fn;
                const uint32_t ids = door_pci_read32(a, 0);
                const uint16_t vendor = (uint16_t)ids;
                if (vendor == 0xffffu) continue;
                const uint8_t header = (uint8_t)(door_pci_read32(a, 0x0c) >> 16);
                if (fn == 0 && (header & 0x80u)) functions = 8;
                const uint32_t kind = door_pci_read32(a, 0x08);
                const DoorPciDevice item = {a, vendor, (uint16_t)(ids >> 16),
                    (uint8_t)(kind >> 24), (uint8_t)(kind >> 16), header};
                if (!visit(&item, context)) return;
                if ((header & 0x7fu) != 1 || item.base_class != 6 || item.sub_class != 4)
                    continue;
                const uint32_t bridge = door_pci_read32(a, 0x18);
                const uint8_t secondary = (uint8_t)(bridge >> 8);
                const uint8_t subordinate = (uint8_t)(bridge >> 16);
                const uint32_t bit = UINT32_C(1) << (secondary % 32);
                if (secondary && subordinate >= secondary && tail < sizeof buses &&
                    !(seen[secondary / 32] & bit)) {
                    seen[secondary / 32] |= bit;
                    buses[tail++] = secondary;
                }
            }
        }
    }
}
