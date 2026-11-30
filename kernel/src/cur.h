#ifndef BROWSEOS_CUR_H
#define BROWSEOS_CUR_H

#include <stdint.h>
#include "mouse.h"

void cur_draw(
    uint8_t *buffer,
    uint32_t width,
    uint32_t height,
    uint64_t pitch,
    uint16_t bpp,
    uint8_t red_size,
    uint8_t red_shift,
    uint8_t green_size,
    uint8_t green_shift,
    uint8_t blue_size,
    uint8_t blue_shift,
    MouseState mouse
);

#endif