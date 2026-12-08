#ifndef DOOR_PCI_H
#define DOOR_PCI_H
#include <stdbool.h>
#include <stdint.h>

typedef struct { uint8_t bus, device, function; } DoorPciAddress;
typedef struct {
    DoorPciAddress address;
    uint16_t vendor, device_id;
    uint8_t base_class, sub_class, header;
} DoorPciDevice;

uint32_t door_pci_read32(DoorPciAddress address, uint8_t offset);
void door_pci_write_command(DoorPciAddress address, uint16_t command);
/* Walk bus 0 and reachable PCI-to-PCI bridges. Return early when visit is false. */
void door_pci_scan(bool (*visit)(const DoorPciDevice *, void *), void *context);
#endif
