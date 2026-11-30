
#ifndef BROWSEOS_MOUSE_H
#define BROWSEOS_MOUSE_H

#include <stdint.h>
#include <stdbool.h>

typedef struct {
    int32_t x;
    int32_t y;

    int32_t dx;
    int32_t dy;

    bool left;
    bool right;
    bool middle;

    bool connected;
} MouseState;

void mouse_init(uint32_t width, uint32_t height);
void mouse_set_bounds(uint32_t width, uint32_t height);
void mouse_move(int32_t dx, int32_t dy);
void mouse_set_buttons(uint8_t buttons);
void mouse_set_connected(bool connected);
MouseState mouse_get_state(void);

#endif
