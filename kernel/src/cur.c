#include "cur.h"

static const char *cursor_shape[18] = {
    "X...........",
    "XX..........",
    "XOX.........",
    "XOOX........",
    "XOOOX.......",
    "XOOOOX......",
    "XOOOOOX.....",
    "XOOOOOOX....",
    "XOOOOOOOX...",
    "XOOOOXXXXX..",
    "XOOXOX......",
    "XOX.XOX.....",
    "XX..XOX.....",
    "X....XOX....",
    ".....XOX....",
    "......XOX...",
    "......XX....",
    "............"
};

static uint32_t channel_value(uint8_t size, uint8_t shift, uint8_t value) {
    if (size == 0 || size > 8 || shift >= 32) {
        return 0;
    }

    uint32_t maximum = (1u << size) - 1u;
    return (((uint32_t)value * maximum) / 255u) << shift;
}

static uint32_t make_color(
    uint8_t r,
    uint8_t g,
    uint8_t b,
    uint8_t red_size,
    uint8_t red_shift,
    uint8_t green_size,
    uint8_t green_shift,
    uint8_t blue_size,
    uint8_t blue_shift
) {
    return
        channel_value(red_size, red_shift, r) |
        channel_value(green_size, green_shift, g) |
        channel_value(blue_size, blue_shift, b);
}

static void draw_pixel(
    uint8_t *buffer,
    uint32_t width,
    uint32_t height,
    uint64_t pitch,
    uint16_t bpp,
    int32_t x,
    int32_t y,
    uint32_t color
) {
    if (!buffer || x < 0 || y < 0 ||
        (uint32_t)x >= width || (uint32_t)y >= height) {
        return;
    }

    uint32_t bytes_per_pixel = (bpp + 7u) / 8u;

    if (bytes_per_pixel < 2 || bytes_per_pixel > 4) {
        return;
    }

    uint8_t *pixel = buffer + ((uint64_t)y * pitch) +
                     ((uint64_t)x * bytes_per_pixel);

    for (uint32_t i = 0; i < bytes_per_pixel; i++) {
        pixel[i] = (uint8_t)(color >> (i * 8));
    }
}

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
) {
    if (!buffer || !mouse.connected) {
        return;
    }

    uint32_t black = make_color(
        0, 0, 0,
        red_size, red_shift,
        green_size, green_shift,
        blue_size, blue_shift
    );

    uint32_t white = make_color(
        255, 255, 255,
        red_size, red_shift,
        green_size, green_shift,
        blue_size, blue_shift
    );

    for (int32_t y = 0; y < 18; y++) {
        for (int32_t x = 0; x < 12; x++) {
            char pixel = cursor_shape[y][x];

            if (pixel == 'X') {
                draw_pixel(
                    buffer, width, height, pitch, bpp,
                    mouse.x + x, mouse.y + y, black
                );
            } else if (pixel == 'O') {
                draw_pixel(
                    buffer, width, height, pitch, bpp,
                    mouse.x + x, mouse.y + y, white
                );
            }
        }
    }
}