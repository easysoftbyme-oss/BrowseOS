
#include "ps2m.h"
#include "ps2.h"
#include "mouse.h"

#define PS2_STATUS 0x64
#define PS2_DATA   0x60
#define PS2_COMMAND 0x64

#define PS2_TIMEOUT 100000

static uint8_t packet[3];
static uint8_t packet_index = 0;

static bool controller_command(uint8_t command) {
    if (!ps2_wait_input())
        return false;

    ps2_out(PS2_COMMAND, command);
    return true;
}

static bool mouse_command(uint8_t command) {
    for (uint32_t attempt = 0; attempt < 3; attempt++) {
        if (!ps2_write_mouse(command))
            return false;

        uint8_t response;

        if (!ps2_read(&response))
            return false;

        if (response == 0xFA)
            return true;

        if (response != 0xFE)
            return false;
    }

    return false;
}

bool ps2m_init(void) {
    packet_index = 0;

    /* Enable auxiliary device */

    if (!controller_command(0xA8))
        return false;

    /* Read controller configuration */

    if (!controller_command(0x20))
        return false;

    uint8_t config;

    if (!ps2_read(&config))
        return false;

    /* Enable auxiliary port, disable auxiliary IRQ for polling */

    config &= ~(1 << 5);
    config &= ~(1 << 1);

    if (!controller_command(0x60))
        return false;

    if (!ps2_write(config))
        return false;

    /* Reset mouse to default settings */

    if (!mouse_command(0xF6))
        return false;

    /* Enable mouse data streaming */

    if (!mouse_command(0xF4))
        return false;

    mouse_set_connected(true);

    return true;
}

void ps2m_poll(void) {
    for (uint32_t i = 0; i < 32; i++) {
        uint8_t status = ps2_in(PS2_STATUS);

        if ((status & 1) == 0)
            break;

        uint8_t value = ps2_in(PS2_DATA);

        /* Ignore keyboard data for now */

        if ((status & 0x20) == 0)
            continue;

        if (packet_index == 0) {
            /* First byte must have synchronization bit */

            if ((value & 0x08) == 0)
                continue;

            packet[0] = value;
            packet_index = 1;
            continue;
        }

        packet[packet_index++] = value;

        if (packet_index < 3)
            continue;

        packet_index = 0;

        /* Ignore overflow packets */

        if (packet[0] & 0xC0)
            continue;

        int16_t dx = (int8_t)packet[1];
        int16_t dy = (int8_t)packet[2];

        /* PS/2 Y direction is inverted */

        mouse_move(dx, -dy);
        mouse_set_buttons(packet[0] & 0x07);
    }
}
