
#include "xhci.h"
#include "pci.h"
#include "mem.h"

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define XHCI_CLASS       0x0C
#define XHCI_SUBCLASS    0x03
#define XHCI_INTERFACE   0x30

#define XHCI_USBCMD      0x00
#define XHCI_USBSTS      0x04
#define XHCI_PAGESIZE    0x08
#define XHCI_CONFIG      0x38

#define XHCI_CMD_RUN     (1u << 0)
#define XHCI_CMD_RESET   (1u << 1)

#define XHCI_STS_HALTED  (1u << 0)
#define XHCI_STS_CNR     (1u << 11)

#define XHCI_TRB_COUNT   256
#define XHCI_TRB_SIZE    16

#define XHCI_ERST_COUNT  1

#define XHCI_TRB_TYPE_LINK       6
#define XHCI_TRB_CYCLE           (1u << 0)
#define XHCI_TRB_TOGGLE_CYCLE    (1u << 1)

#define XHCI_TRB_TYPE_SHIFT      10

#define XHCI_COMMAND_RING_SIZE   4096
#define XHCI_EVENT_RING_SIZE    4096

#define XHCI_WAIT_LIMIT         10000000ULL

#define DMA_LIMIT_32BIT         0xFFFFFFFFULL

typedef struct __attribute__((aligned(16))) {
    uint64_t parameter;
    uint32_t status;
    uint32_t control;
} XHCI_TRB;

typedef struct __attribute__((aligned(16))) {
    uint64_t ring_address;
    uint32_t ring_size;
    uint32_t reserved;
} XHCI_ERST_ENTRY;

/* -------------------------------------------------- */
/* Controller state                                   */
/* -------------------------------------------------- */

static bool xhci_available = false;
static bool xhci_running = false;
static bool xhci_rings_ready = false;

static uint64_t xhci_physical_base = 0;
static uint64_t xhci_virtual_base = 0;
static uint64_t xhci_mapped_size = 0;

static uint16_t xhci_vendor = 0;
static uint16_t xhci_device = 0;

static uint8_t xhci_major = 0;
static uint8_t xhci_minor = 0;

static uint8_t xhci_max_slots = 0;
static uint16_t xhci_max_ports = 0;

static bool xhci_64bit = false;

static uint32_t xhci_cap_length = 0;
static uint32_t xhci_runtime_offset = 0;
static uint32_t xhci_doorbell_offset = 0;

static volatile uint8_t *xhci_mmio = NULL;

static PCIDeviceInfo xhci_pci_device;

/* -------------------------------------------------- */
/* DMA memory                                         */
/* -------------------------------------------------- */

static XHCI_TRB *command_ring = NULL;
static XHCI_TRB *event_ring = NULL;

static uint64_t command_ring_physical = 0;
static uint64_t event_ring_physical = 0;

static uint64_t dcbaa_physical = 0;
static uint64_t erst_physical = 0;

static uint64_t *dcbaa = NULL;
static XHCI_ERST_ENTRY *erst = NULL;

/* -------------------------------------------------- */
/* MMIO helpers                                       */
/* -------------------------------------------------- */

static uint32_t xhci_read32(uint64_t offset) {
    if (!xhci_mmio || offset > xhci_mapped_size ||
        xhci_mapped_size - offset < 4)
        return 0;

    volatile uint32_t *reg =
        (volatile uint32_t *)(xhci_mmio + offset);

    return *reg;
}

static void xhci_write32(uint64_t offset, uint32_t value) {
    if (!xhci_mmio || offset > xhci_mapped_size ||
        xhci_mapped_size - offset < 4)
        return;

    volatile uint32_t *reg =
        (volatile uint32_t *)(xhci_mmio + offset);

    *reg = value;
}

static uint64_t xhci_read64(uint64_t offset) {
    if (!xhci_mmio || offset > xhci_mapped_size ||
        xhci_mapped_size - offset < 8)
        return 0;

    volatile uint64_t *reg =
        (volatile uint64_t *)(xhci_mmio + offset);

    return *reg;
}

static void xhci_write64(uint64_t offset, uint64_t value) {
    if (!xhci_mmio || offset > xhci_mapped_size ||
        xhci_mapped_size - offset < 8)
        return;

    volatile uint64_t *reg =
        (volatile uint64_t *)(xhci_mmio + offset);

    *reg = value;
}

/* -------------------------------------------------- */
/* Memory helpers                                     */
/* -------------------------------------------------- */

static void xhci_clear_memory(void *memory, uint64_t size) {
    if (!memory)
        return;

    uint8_t *bytes = memory;

    for (uint64_t i = 0; i < size; i++)
        bytes[i] = 0;
}

static bool xhci_valid_dma_address(uint64_t address) {
    if (address == 0)
        return false;

    if (address & 0xFFFULL)
        return false;

    if (!xhci_64bit && address > DMA_LIMIT_32BIT)
        return false;

    return true;
}

static void *xhci_allocate_dma(
    uint64_t pages,
    uint64_t *physical
) {
    uint64_t limit = xhci_64bit
        ? UINT64_MAX
        : DMA_LIMIT_32BIT;

    void *memory = mem_alloc_dma_pages(
        pages,
        limit,
        physical
    );

    if (!memory)
        return NULL;

    if (!xhci_valid_dma_address(*physical))
        return NULL;

    return memory;
}

/* -------------------------------------------------- */
/* PCI and MMIO initialization                        */
/* -------------------------------------------------- */

bool xhci_init(void) {
    xhci_available = false;
    xhci_running = false;
    xhci_rings_ready = false;

    xhci_mmio = NULL;

    command_ring = NULL;
    event_ring = NULL;
    dcbaa = NULL;
    erst = NULL;

    command_ring_physical = 0;
    event_ring_physical = 0;
    dcbaa_physical = 0;
    erst_physical = 0;

    if (!mem_is_ready())
        return false;

    if (!pci_find_class(
            XHCI_CLASS,
            XHCI_SUBCLASS,
            XHCI_INTERFACE,
            &xhci_pci_device
        ))
        return false;

    PCIBARInfo bar;

    if (!pci_get_bar_info(
            &xhci_pci_device,
            0,
            &bar
        ))
        return false;

    if (bar.is_io || bar.base == 0 || bar.size == 0)
        return false;

    if (bar.size < 0x40)
        return false;

    if (!pci_enable_memory_space(&xhci_pci_device))
        return false;

    /*
     * Map the complete BAR so all required registers
     * can be checked against its actual size.
     */
    uint64_t virtual_address = 0;

    if (!mem_map_mmio(
            bar.base,
            bar.size,
            &virtual_address
        ))
        return false;

    xhci_physical_base = bar.base;
    xhci_virtual_base = virtual_address;
    xhci_mapped_size = bar.size;

    xhci_mmio = (volatile uint8_t *)virtual_address;

    uint8_t cap_length = xhci_mmio[0];

    uint16_t version =
        *(volatile uint16_t *)(xhci_mmio + 2);

    uint32_t hcsparams1 =
        xhci_read32(0x04);

    uint32_t hcsparams2 =
        xhci_read32(0x08);

    uint32_t hccparams1 =
        xhci_read32(0x10);

    uint32_t dboff =
        xhci_read32(0x14);

    uint32_t rtsoff =
        xhci_read32(0x18);

    if (cap_length < 0x20 || cap_length > bar.size)
        return false;

    uint64_t operational_end =
        (uint64_t)cap_length + 0x40;

    if (operational_end > bar.size)
        return false;

    uint64_t doorbell_offset = dboff & ~3u;
    uint64_t runtime_offset = rtsoff & ~0x1Fu;

    if (doorbell_offset < 0x20 ||
        runtime_offset < 0x20)
        return false;

    uint8_t max_slots =
        (uint8_t)(hcsparams1 & 0xFF);

    uint16_t max_ports =
        (uint16_t)((hcsparams1 >> 24) & 0xFF);

    if (max_slots == 0 || max_ports == 0)
        return false;

    uint64_t doorbell_end =
        doorbell_offset +
        ((uint64_t)max_slots + 1ULL) * 4ULL;

    uint64_t runtime_end =
        runtime_offset + 0x20ULL;

    if (doorbell_end < doorbell_offset ||
        runtime_end < runtime_offset)
        return false;

    if (doorbell_end > bar.size ||
        runtime_end > bar.size)
        return false;

    /*
     * Scratchpad buffer count:
     * HCSParams2 bits 31:27 and 25:21.
     *
     * Scratchpad support is not implemented yet.
     * Refuse controllers that require scratchpads.
     */
    uint32_t scratchpads =
        (((hcsparams2 >> 27) & 0x1F) << 5) |
        ((hcsparams2 >> 21) & 0x1F);

    if (scratchpads != 0)
        return false;

    xhci_cap_length = cap_length;
    xhci_runtime_offset = (uint32_t)runtime_offset;
    xhci_doorbell_offset = (uint32_t)doorbell_offset;

    xhci_vendor = xhci_pci_device.vendor_id;
    xhci_device = xhci_pci_device.device_id;

    xhci_major = (uint8_t)(version >> 8);
    xhci_minor = (uint8_t)(version & 0xFF);

    xhci_max_slots = max_slots;
    xhci_max_ports = max_ports;

    xhci_64bit = (hccparams1 & 1u) != 0;

    xhci_available = true;

    return true;
}

/* -------------------------------------------------- */
/* Controller halt                                    */
/* -------------------------------------------------- */

static bool xhci_halt(void) {
    uint32_t command = xhci_read32(
        xhci_cap_length + XHCI_USBCMD
    );

    command &= ~XHCI_CMD_RUN;

    xhci_write32(
        xhci_cap_length + XHCI_USBCMD,
        command
    );

    for (uint64_t i = 0; i < XHCI_WAIT_LIMIT; i++) {
        uint32_t status = xhci_read32(
            xhci_cap_length + XHCI_USBSTS
        );

        if (status & XHCI_STS_HALTED)
            return true;
    }

    return false;
}

/* -------------------------------------------------- */
/* Controller reset                                   */
/* -------------------------------------------------- */

static bool xhci_controller_reset(void) {
    if (!xhci_halt())
        return false;

    uint32_t command = xhci_read32(
        xhci_cap_length + XHCI_USBCMD
    );

    command |= XHCI_CMD_RESET;

    xhci_write32(
        xhci_cap_length + XHCI_USBCMD,
        command
    );

    bool reset_finished = false;

    for (uint64_t i = 0; i < XHCI_WAIT_LIMIT; i++) {
        uint32_t current = xhci_read32(
            xhci_cap_length + XHCI_USBCMD
        );

        if (!(current & XHCI_CMD_RESET)) {
            reset_finished = true;
            break;
        }
    }

    if (!reset_finished)
        return false;

    for (uint64_t i = 0; i < XHCI_WAIT_LIMIT; i++) {
        uint32_t status = xhci_read32(
            xhci_cap_length + XHCI_USBSTS
        );

        if (!(status & XHCI_STS_CNR))
            return true;
    }

    return false;
}

/* -------------------------------------------------- */
/* DMA ring initialization                            */
/* -------------------------------------------------- */

static bool xhci_allocate_rings(void) {
    if (xhci_rings_ready)
        return true;

    command_ring = xhci_allocate_dma(
        1,
        &command_ring_physical
    );

    if (!command_ring)
        return false;

    event_ring = xhci_allocate_dma(
        1,
        &event_ring_physical
    );

    if (!event_ring)
        return false;

    dcbaa = xhci_allocate_dma(
        1,
        &dcbaa_physical
    );

    if (!dcbaa)
        return false;

    erst = xhci_allocate_dma(
        1,
        &erst_physical
    );

    if (!erst)
        return false;

    if (!xhci_valid_dma_address(command_ring_physical) ||
        !xhci_valid_dma_address(event_ring_physical) ||
        !xhci_valid_dma_address(dcbaa_physical) ||
        !xhci_valid_dma_address(erst_physical))
        return false;

    /*
     * The allocator already zeroes these pages.
     * Clear explicitly before building the rings.
     */
    xhci_clear_memory(command_ring, 4096);
    xhci_clear_memory(event_ring, 4096);
    xhci_clear_memory(dcbaa, 4096);
    xhci_clear_memory(erst, 4096);

    /*
     * Command Ring Link TRB.
     * The final TRB points back to the beginning.
     */
    XHCI_TRB *link =
        &command_ring[XHCI_TRB_COUNT - 1];

    link->parameter = command_ring_physical;
    link->status = 0;

    link->control =
        (XHCI_TRB_TYPE_LINK << XHCI_TRB_TYPE_SHIFT) |
        XHCI_TRB_CYCLE |
        XHCI_TRB_TOGGLE_CYCLE;

    /*
     * One Event Ring Segment, 256 TRBs.
     */
    erst[0].ring_address = event_ring_physical;
    erst[0].ring_size = XHCI_TRB_COUNT;
    erst[0].reserved = 0;

    xhci_rings_ready = true;

    return true;
}

/* -------------------------------------------------- */
/* Configure controller registers                     */
/* -------------------------------------------------- */

static bool xhci_configure_rings(void) {
    uint64_t operational =
        xhci_cap_length;

    uint64_t runtime =
        xhci_runtime_offset;

    /*
     * MaxSlotsEn.
     */
    xhci_write32(
        operational + XHCI_CONFIG,
        xhci_max_slots
    );

    /*
     * Device Context Base Address Array.
     */
    xhci_write64(
        operational + 0x30,
        dcbaa_physical
    );

    /*
     * Command Ring Control Register.
     * RCS = 1.
     */
    xhci_write64(
        operational + 0x18,
        command_ring_physical | 1ULL
    );

    /*
     * Interrupter 0.
     * Polling mode: interrupts disabled.
     */
    xhci_write32(runtime + 0x20, 0);

    /*
     * Clear pending interrupt status.
     * IMAN.IP is write-one-to-clear.
     */
    xhci_write32(runtime + 0x20, 1);

    /*
     * Interrupt Moderation.
     */
    xhci_write32(runtime + 0x24, 0);

    /*
     * Event Ring Segment Table Size.
     */
    xhci_write32(runtime + 0x28, XHCI_ERST_COUNT);

    /*
     * Event Ring Segment Table Base Address.
     */
    xhci_write64(
        runtime + 0x30,
        erst_physical
    );

    /*
     * Event Ring Dequeue Pointer.
     */
    xhci_write64(
        runtime + 0x38,
        event_ring_physical
    );

    /*
     * Ensure memory writes become visible before
     * the controller starts DMA.
     */
    __asm__ volatile ("mfence" ::: "memory");

    /*
     * Bus Master is enabled only now, after the
     * DMA structures have been prepared.
     */
    if (!pci_enable_bus_master(&xhci_pci_device))
        return false;

    return true;
}

/* -------------------------------------------------- */
/* Start controller                                   */
/* -------------------------------------------------- */

static bool xhci_start_controller(void) {
    uint64_t operational =
        xhci_cap_length;

    uint32_t command = xhci_read32(
        operational + XHCI_USBCMD
    );

    command |= XHCI_CMD_RUN;

    xhci_write32(
        operational + XHCI_USBCMD,
        command
    );

    for (uint64_t i = 0; i < XHCI_WAIT_LIMIT; i++) {
        uint32_t status = xhci_read32(
            operational + XHCI_USBSTS
        );

        if (!(status & XHCI_STS_HALTED)) {
            xhci_running = true;
            return true;
        }
    }

    return false;
}

/* -------------------------------------------------- */
/* Public controller reset / startup                  */
/* -------------------------------------------------- */

bool xhci_reset(void) {
    if (!xhci_available)
        return false;

    if (xhci_running)
        return true;

    if (!xhci_controller_reset())
        return false;

    if (!xhci_allocate_rings())
        return false;

    if (!xhci_configure_rings())
        return false;

    if (!xhci_start_controller())
        return false;

    return true;
}

/* -------------------------------------------------- */
/* Public state                                       */
/* -------------------------------------------------- */

bool xhci_is_available(void) {
    return xhci_available;
}

bool xhci_is_running(void) {
    return xhci_running;
}

uint64_t xhci_get_mmio_base(void) {
    return xhci_physical_base;
}

uint8_t xhci_get_version_major(void) {
    return xhci_major;
}

uint8_t xhci_get_version_minor(void) {
    return xhci_minor;
}

bool xhci_get_info(XHCIInfo *info) {
    if (!info || !xhci_available)
        return false;

    info->vendor_id = xhci_vendor;
    info->device_id = xhci_device;

    info->mmio_base = xhci_physical_base;

    info->version_major = xhci_major;
    info->version_minor = xhci_minor;

    info->max_slots = xhci_max_slots;
    info->max_ports = xhci_max_ports;

    info->supports_64bit = xhci_64bit;
    info->available = xhci_available;

    return true;
}

/* -------------------------------------------------- */
/* Text helpers                                       */
/* -------------------------------------------------- */

static void text_append(
    char *buffer,
    uint32_t size,
    uint32_t *position,
    const char *text
) {
    while (*text && *position + 1 < size) {
        buffer[*position] = *text;
        (*position)++;
        text++;
    }

    if (size > 0)
        buffer[*position] = '\0';
}

static void text_decimal(
    char *buffer,
    uint32_t size,
    uint32_t *position,
    uint64_t value
) {
    char digits[21];
    uint32_t count = 0;

    if (value == 0) {
        text_append(buffer, size, position, "0");
        return;
    }

    while (value && count < sizeof(digits)) {
        digits[count++] =
            (char)('0' + (value % 10));

        value /= 10;
    }

    while (count > 0 && *position + 1 < size)
        buffer[(*position)++] = digits[--count];

    if (size > 0)
        buffer[*position] = '\0';
}

static void text_hex(
    char *buffer,
    uint32_t size,
    uint32_t *position,
    uint64_t value
) {
    static const char hex[] = "0123456789ABCDEF";

    text_append(buffer, size, position, "0x");

    bool started = false;

    for (int i = 15; i >= 0; i--) {
        uint8_t digit =
            (uint8_t)((value >> (i * 4)) & 0xF);

        if (digit || started || i == 0) {
            started = true;

            if (*position + 1 < size)
                buffer[(*position)++] = hex[digit];
        }
    }

    if (size > 0)
        buffer[*position] = '\0';
}

/* -------------------------------------------------- */
/* Status text                                        */
/* -------------------------------------------------- */

void xhci_get_status_text(
    char *buffer,
    uint32_t size
) {
    if (!buffer || size == 0)
        return;

    buffer[0] = '\0';

    uint32_t position = 0;

    if (!xhci_available) {
        text_append(
            buffer, size, &position,
            "xHCI: Not available"
        );
        return;
    }

    text_append(
        buffer, size, &position,
        "xHCI: Available\nVendor: "
    );

    text_hex(buffer, size, &position, xhci_vendor);

    text_append(
        buffer, size, &position,
        "\nDevice: "
    );

    text_hex(buffer, size, &position, xhci_device);

    text_append(
        buffer, size, &position,
        "\nVersion: "
    );

    text_decimal(buffer, size, &position, xhci_major);

    text_append(buffer, size, &position, ".");

    text_decimal(buffer, size, &position, xhci_minor);

    text_append(
        buffer, size, &position,
        "\nMMIO: "
    );

    text_hex(
        buffer, size, &position,
        xhci_physical_base
    );

    text_append(
        buffer, size, &position,
        "\nBAR size: "
    );

    text_decimal(
        buffer, size, &position,
        xhci_mapped_size
    );

    text_append(
        buffer, size, &position,
        " bytes\nMax slots: "
    );

    text_decimal(
        buffer, size, &position,
        xhci_max_slots
    );

    text_append(
        buffer, size, &position,
        "\nMax ports: "
    );

    text_decimal(
        buffer, size, &position,
        xhci_max_ports
    );

    text_append(
        buffer, size, &position,
        "\n64-bit DMA: "
    );

    text_append(
        buffer, size, &position,
        xhci_64bit ? "Yes" : "No"
    );

    text_append(
        buffer, size, &position,
        "\nDMA rings: "
    );

    text_append(
        buffer, size, &position,
        xhci_rings_ready ? "Ready" : "Not ready"
    );

    text_append(
        buffer, size, &position,
        "\nController: "
    );

    text_append(
        buffer, size, &position,
        xhci_running ? "Running" : "Stopped"
    );
}
