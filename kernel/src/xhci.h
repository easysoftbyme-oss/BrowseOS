#ifndef BROWSEOS_XHCI_H
#define BROWSEOS_XHCI_H

#include <stdint.h>
#include <stdbool.h>

#define XHCI_MAX_PORTS 255

typedef struct {
    uint16_t vendor_id;
    uint16_t device_id;

    uint64_t mmio_base;

    uint8_t version_major;
    uint8_t version_minor;

    uint8_t max_slots;
    uint16_t max_ports;

    bool supports_64bit;
    bool available;
} XHCIInfo;

typedef struct {
    uint8_t port_number;

    bool connected;
    bool enabled;
    bool over_current;
    bool powered;

    uint8_t speed;

    bool connection_changed;
    bool enabled_changed;
    bool reset_changed;
    bool link_changed;

    uint32_t raw_status;
} XHciPortInfo;

bool xhci_init(void);
bool xhci_is_available(void);
bool xhci_reset(void);
bool xhci_is_running(void);

uint64_t xhci_get_mmio_base(void);

uint8_t xhci_get_version_major(void);
uint8_t xhci_get_version_minor(void);

bool xhci_get_info(XHCIInfo *info);

void xhci_get_status_text(char *buffer, uint32_t size);

/* USB port operations */

bool xhci_scan_ports(void);
bool xhci_get_port_info(uint8_t port, XHciPortInfo *info);
uint16_t xhci_get_port_count(void);

/* Event Ring */

uint32_t xhci_poll_events(void);
uint32_t xhci_get_event_count(void);
uint32_t xhci_get_port_event_count(void);

#endif