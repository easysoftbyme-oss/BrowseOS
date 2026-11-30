
#ifndef BROWSEOS_PCI_H
#define BROWSEOS_PCI_H

#include <stdint.h>
#include <stdbool.h>

typedef struct {
    uint8_t bus;
    uint8_t device;
    uint8_t function;

    uint16_t vendor_id;
    uint16_t device_id;

    uint8_t class_code;
    uint8_t subclass;
    uint8_t programming_interface;

    uint8_t header_type;

    uint64_t bar[6];
} PCIDeviceInfo;

typedef struct {
    uint64_t base;
    uint64_t size;

    bool is_io;
    bool is_64bit;
    bool prefetchable;
} PCIBARInfo;

uint32_t pci_read32(
    uint8_t bus,
    uint8_t device,
    uint8_t function,
    uint8_t offset
);

void pci_write32(
    uint8_t bus,
    uint8_t device,
    uint8_t function,
    uint8_t offset,
    uint32_t value
);

bool pci_find_class(
    uint8_t class_code,
    uint8_t subclass,
    uint8_t programming_interface,
    PCIDeviceInfo *result
);

bool pci_get_bar_info(
    const PCIDeviceInfo *device,
    uint8_t bar_index,
    PCIBARInfo *result
);

bool pci_enable_memory_space(
    const PCIDeviceInfo *device
);

bool pci_enable_bus_master(
    const PCIDeviceInfo *device
);

bool pci_enable_device(
    const PCIDeviceInfo *device
);

#endif
