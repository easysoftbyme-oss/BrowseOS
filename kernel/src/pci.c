
#include "pci.h"

#include <stdint.h>
#include <stdbool.h>

#define PCI_CONFIG_ADDRESS 0xCF8
#define PCI_CONFIG_DATA    0xCFC

#define PCI_COMMAND_OFFSET 0x04
#define PCI_BAR0_OFFSET    0x10

#define PCI_COMMAND_IO_SPACE      (1u << 0)
#define PCI_COMMAND_MEMORY_SPACE  (1u << 1)
#define PCI_COMMAND_BUS_MASTER    (1u << 2)

static inline void pci_outl(uint16_t port, uint32_t value) {
    __asm__ volatile (
        "outl %0, %1"
        :
        : "a"(value), "Nd"(port)
    );
}

static inline uint32_t pci_inl(uint16_t port) {
    uint32_t value;

    __asm__ volatile (
        "inl %1, %0"
        : "=a"(value)
        : "Nd"(port)
    );

    return value;
}

uint32_t pci_read32(
    uint8_t bus,
    uint8_t device,
    uint8_t function,
    uint8_t offset
) {
    uint32_t address =
        (1u << 31) |
        ((uint32_t)bus << 16) |
        ((uint32_t)device << 11) |
        ((uint32_t)function << 8) |
        (offset & 0xFC);

    pci_outl(PCI_CONFIG_ADDRESS, address);

    return pci_inl(PCI_CONFIG_DATA);
}

void pci_write32(
    uint8_t bus,
    uint8_t device,
    uint8_t function,
    uint8_t offset,
    uint32_t value
) {
    uint32_t address =
        (1u << 31) |
        ((uint32_t)bus << 16) |
        ((uint32_t)device << 11) |
        ((uint32_t)function << 8) |
        (offset & 0xFC);

    pci_outl(PCI_CONFIG_ADDRESS, address);
    pci_outl(PCI_CONFIG_DATA, value);
}

static uint16_t pci_read16(
    uint8_t bus,
    uint8_t device,
    uint8_t function,
    uint8_t offset
) {
    uint32_t value = pci_read32(
        bus, device, function, offset
    );

    return (uint16_t)(value >> ((offset & 2) * 8));
}

static uint8_t pci_read8(
    uint8_t bus,
    uint8_t device,
    uint8_t function,
    uint8_t offset
) {
    uint32_t value = pci_read32(
        bus, device, function, offset
    );

    return (uint8_t)(value >> ((offset & 3) * 8));
}

static void pci_write_command(
    const PCIDeviceInfo *device,
    uint16_t command
) {
    /*
     * PCI Status registerindeki W1C bitlerine
     * yanlışlıkla yazmamak için üst 16 bit sıfır.
     */
    pci_write32(
        device->bus,
        device->device,
        device->function,
        PCI_COMMAND_OFFSET,
        (uint32_t)command
    );
}

static void pci_read_bars(PCIDeviceInfo *info) {
    for (uint8_t i = 0; i < 6; i++) {
        uint8_t offset =
            (uint8_t)(PCI_BAR0_OFFSET + i * 4);

        uint32_t low = pci_read32(
            info->bus,
            info->device,
            info->function,
            offset
        );

        info->bar[i] = 0;

        if (low & 1) {
            info->bar[i] = low & ~3u;
            continue;
        }

        uint8_t type = (uint8_t)((low >> 1) & 3);

        if (type == 2 && i < 5) {
            uint32_t high = pci_read32(
                info->bus,
                info->device,
                info->function,
                (uint8_t)(offset + 4)
            );

            info->bar[i] =
                ((uint64_t)high << 32) |
                (uint64_t)(low & ~0xFULL);

            i++;
        } else {
            info->bar[i] = low & ~0xFULL;
        }
    }
}

bool pci_find_class(
    uint8_t class_code,
    uint8_t subclass,
    uint8_t programming_interface,
    PCIDeviceInfo *result
) {
    if (!result)
        return false;

    for (uint16_t bus = 0; bus < 256; bus++) {
        for (uint8_t device = 0; device < 32; device++) {
            uint16_t vendor = pci_read16(
                (uint8_t)bus,
                device,
                0,
                0x00
            );

            if (vendor == 0xFFFF)
                continue;

            uint8_t header = pci_read8(
                (uint8_t)bus,
                device,
                0,
                0x0E
            );

            uint8_t function_count =
                (header & 0x80) ? 8 : 1;

            for (uint8_t function = 0;
                 function < function_count;
                 function++) {

                vendor = pci_read16(
                    (uint8_t)bus,
                    device,
                    function,
                    0x00
                );

                if (vendor == 0xFFFF)
                    continue;

                uint32_t class_info = pci_read32(
                    (uint8_t)bus,
                    device,
                    function,
                    0x08
                );

                uint8_t found_class =
                    (uint8_t)(class_info >> 24);

                uint8_t found_subclass =
                    (uint8_t)(class_info >> 16);

                uint8_t found_interface =
                    (uint8_t)(class_info >> 8);

                if (found_class != class_code ||
                    found_subclass != subclass ||
                    found_interface != programming_interface)
                    continue;

                result->bus = (uint8_t)bus;
                result->device = device;
                result->function = function;

                result->vendor_id = vendor;

                result->device_id = pci_read16(
                    (uint8_t)bus,
                    device,
                    function,
                    0x02
                );

                result->class_code = found_class;
                result->subclass = found_subclass;

                result->programming_interface =
                    found_interface;

                result->header_type = pci_read8(
                    (uint8_t)bus,
                    device,
                    function,
                    0x0E
                );

                pci_read_bars(result);

                return true;
            }
        }
    }

    return false;
}

bool pci_get_bar_info(
    const PCIDeviceInfo *device,
    uint8_t bar_index,
    PCIBARInfo *result
) {
    if (!device || !result)
        return false;

    if (bar_index >= 6)
        return false;

    /* Sadece standart Type 0 PCI cihaz başlığı. */
    if ((device->header_type & 0x7F) != 0)
        return false;

    uint8_t offset =
        (uint8_t)(PCI_BAR0_OFFSET + bar_index * 4);

    uint32_t original_low = pci_read32(
        device->bus,
        device->device,
        device->function,
        offset
    );

    if (original_low == 0 ||
        original_low == 0xFFFFFFFF)
        return false;

    bool is_io = (original_low & 1) != 0;
    bool is_64bit = false;
    bool prefetchable = false;

    uint32_t original_high = 0;

    if (!is_io) {
        uint8_t type =
            (uint8_t)((original_low >> 1) & 3);

        if (type == 3)
            return false;

        is_64bit = (type == 2);

        prefetchable =
            (original_low & (1u << 3)) != 0;

        if (is_64bit) {
            if (bar_index >= 5)
                return false;

            /*
             * Önceki BAR 64-bit ise bu BAR,
             * onun üst 32-bit parçasıdır.
             */
            if (bar_index > 0) {
                uint32_t previous = pci_read32(
                    device->bus,
                    device->device,
                    device->function,
                    (uint8_t)(offset - 4)
                );

                if (!(previous & 1) &&
                    (((previous >> 1) & 3) == 2))
                    return false;
            }

            original_high = pci_read32(
                device->bus,
                device->device,
                device->function,
                (uint8_t)(offset + 4)
            );
        }
    }

    /*
     * BAR ölçümü sırasında cihazın I/O ve MMIO
     * decode özelliklerini geçici olarak kapat.
     */
    uint16_t original_command = pci_read16(
        device->bus,
        device->device,
        device->function,
        PCI_COMMAND_OFFSET
    );

    pci_write_command(
        device,
        (uint16_t)(
            original_command &
            ~(PCI_COMMAND_IO_SPACE |
              PCI_COMMAND_MEMORY_SPACE)
        )
    );

    uint32_t mask_low;
    uint32_t mask_high = 0;

    if (is_64bit) {
        pci_write32(
            device->bus,
            device->device,
            device->function,
            offset + 4,
            0xFFFFFFFF
        );

        pci_write32(
            device->bus,
            device->device,
            device->function,
            offset,
            0xFFFFFFFF
        );

        mask_low = pci_read32(
            device->bus,
            device->device,
            device->function,
            offset
        );

        mask_high = pci_read32(
            device->bus,
            device->device,
            device->function,
            offset + 4
        );

        /* Orijinal BAR değerlerini geri yükle. */
        pci_write32(
            device->bus,
            device->device,
            device->function,
            offset + 4,
            original_high
        );

        pci_write32(
            device->bus,
            device->device,
            device->function,
            offset,
            original_low
        );
    } else {
        pci_write32(
            device->bus,
            device->device,
            device->function,
            offset,
            0xFFFFFFFF
        );

        mask_low = pci_read32(
            device->bus,
            device->device,
            device->function,
            offset
        );

        pci_write32(
            device->bus,
            device->device,
            device->function,
            offset,
            original_low
        );
    }

    /* PCI komut kaydını geri yükle. */
    pci_write_command(device, original_command);

    uint64_t base;
    uint64_t size;

    if (is_io) {
        uint32_t mask = mask_low & ~3u;

        if (mask == 0)
            return false;

        base = original_low & ~3u;
        size = (uint32_t)(~mask + 1u);
    } else if (is_64bit) {
        uint64_t mask =
            ((uint64_t)mask_high << 32) |
            (uint64_t)(mask_low & ~0xFULL);

        if (mask == 0)
            return false;

        base =
            ((uint64_t)original_high << 32) |
            (uint64_t)(original_low & ~0xFULL);

        size = ~mask + 1ULL;
    } else {
        uint32_t mask = mask_low & ~0xFULL;

        if (mask == 0)
            return false;

        base = original_low & ~0xFULL;
        size = (uint32_t)(~mask + 1u);
    }

    if (size == 0)
        return false;

    /* Boyutun 2'nin kuvveti olduğunu doğrula. */
    if ((size & (size - 1)) != 0)
        return false;

    result->base = base;
    result->size = size;
    result->is_io = is_io;
    result->is_64bit = is_64bit;
    result->prefetchable = prefetchable;

    return true;
}

bool pci_enable_memory_space(
    const PCIDeviceInfo *device
) {
    if (!device)
        return false;

    uint16_t command = pci_read16(
        device->bus,
        device->device,
        device->function,
        PCI_COMMAND_OFFSET
    );

    command |= PCI_COMMAND_MEMORY_SPACE;

    pci_write_command(device, command);

    uint16_t verify = pci_read16(
        device->bus,
        device->device,
        device->function,
        PCI_COMMAND_OFFSET
    );

    return (verify & PCI_COMMAND_MEMORY_SPACE) != 0;
}

bool pci_enable_bus_master(
    const PCIDeviceInfo *device
) {
    if (!device)
        return false;

    uint16_t command = pci_read16(
        device->bus,
        device->device,
        device->function,
        PCI_COMMAND_OFFSET
    );

    command |= PCI_COMMAND_BUS_MASTER;

    pci_write_command(device, command);

    uint16_t verify = pci_read16(
        device->bus,
        device->device,
        device->function,
        PCI_COMMAND_OFFSET
    );

    return (verify & PCI_COMMAND_BUS_MASTER) != 0;
}

bool pci_enable_device(
    const PCIDeviceInfo *device
) {
    if (!device)
        return false;

    if (!pci_enable_memory_space(device))
        return false;

    return pci_enable_bus_master(device);
}
