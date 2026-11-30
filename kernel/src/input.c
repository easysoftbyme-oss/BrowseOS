#include "input.h"
#include "mouse.h"
#include "ps2m.h"

static bool ps2_mouse_available = false;

void input_init(uint32_t width, uint32_t height) {
    mouse_init(width, height);

    ps2_mouse_available = ps2m_init();

    if (!ps2_mouse_available) {
        mouse_set_connected(false);
    }
}

void input_poll(void) {
    if (ps2_mouse_available) {
        ps2m_poll();
    }
}

MouseState input_mouse_state(void) {
    return mouse_get_state();
}