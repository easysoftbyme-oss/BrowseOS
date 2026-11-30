
#include "ps2.h"

#define PS2_DATA       0x60
#define PS2_STATUS     0x64
#define PS2_COMMAND    0x64
#define PS2_TIMEOUT    100000

uint8_t ps2_in(uint16_t port) {
    uint8_t value;

    __asm__ volatile (
        "inb %1, %0"
        : "=a"(value)
        : "Nd"(port)
    );

    return value;
}

void ps2_out(uint16_t port, uint8_t value) {
    __asm__ volatile (
        "outb %0, %1"
        :
        : "a"(value), "Nd"(port)
    );
}

bool ps2_wait_input(void) {
    for (uint32_t i = 0; i < PS2_TIMEOUT; i++) {
        if ((ps2_in(PS2_STATUS) & 2) == 0)
            return true;

        __asm__ volatile ("pause");
    }

    return false;
}

bool ps2_wait_output(void) {
    for (uint32_t i = 0; i < PS2_TIMEOUT; i++) {
        if (ps2_in(PS2_STATUS) & 1)
            return true;

        __asm__ volatile ("pause");
    }

    return false;
}

bool ps2_read(uint8_t *value) {
    if (!value || !ps2_wait_output())
        return false;

    *value = ps2_in(PS2_DATA);

    return true;
}

static bool ps2_read_channel(uint8_t *value, bool auxiliary) {
    if (!value)
        return false;

    for (uint32_t i = 0; i < PS2_TIMEOUT; i++) {
        uint8_t status = ps2_in(PS2_STATUS);

        if (status & 1) {
            uint8_t data = ps2_in(PS2_DATA);
            bool is_auxiliary = (status & 0x20) != 0;

            if (is_auxiliary == auxiliary) {
                *value = data;
                return true;
            }
        }

        __asm__ volatile ("pause");
    }

    return false;
}

bool ps2_read_aux(uint8_t *value) {
    return ps2_read_channel(value, true);
}

bool ps2_read_controller(uint8_t *value) {
    return ps2_read_channel(value, false);
}

bool ps2_write(uint8_t value) {
    if (!ps2_wait_input())
        return false;

    ps2_out(PS2_DATA, value);

    return true;
}

bool ps2_write_mouse(uint8_t value) {
    if (!ps2_wait_input())
        return false;

    ps2_out(PS2_COMMAND, 0xD4);

    if (!ps2_wait_input())
        return false;

    ps2_out(PS2_DATA, value);

    return true;
}
