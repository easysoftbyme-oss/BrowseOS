
#include "mouse.h"

static MouseState state;

static uint32_t screen_width;
static uint32_t screen_height;

void mouse_init(uint32_t width, uint32_t height) {
    screen_width = width;
    screen_height = height;

    state.x = (int32_t)(width / 2);
    state.y = (int32_t)(height / 2);

    state.dx = 0;
    state.dy = 0;

    state.left = false;
    state.right = false;
    state.middle = false;

    state.connected = false;
}

void mouse_set_bounds(uint32_t width, uint32_t height) {
    screen_width = width;
    screen_height = height;

    if (screen_width == 0 || screen_height == 0)
        return;

    if (state.x >= (int32_t)screen_width)
        state.x = (int32_t)screen_width - 1;

    if (state.y >= (int32_t)screen_height)
        state.y = (int32_t)screen_height - 1;
}

void mouse_move(int32_t dx, int32_t dy) {
    state.dx = dx;
    state.dy = dy;

    state.x += dx;
    state.y += dy;

    if (state.x < 0)
        state.x = 0;

    if (state.y < 0)
        state.y = 0;

    if (screen_width > 0 &&
        state.x >= (int32_t)screen_width)
        state.x = (int32_t)screen_width - 1;

    if (screen_height > 0 &&
        state.y >= (int32_t)screen_height)
        state.y = (int32_t)screen_height - 1;
}

void mouse_set_buttons(uint8_t buttons) {
    state.left = (buttons & 1) != 0;
    state.right = (buttons & 2) != 0;
    state.middle = (buttons & 4) != 0;
}

void mouse_set_connected(bool connected) {
    state.connected = connected;
}

MouseState mouse_get_state(void) {
    return state;
}
