
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <limine.h>

#include "input.h"
#include "mouse.h"
#include "cur.h"
#include "mem.h"

/* Limine requests */

__attribute__((used, section(".limine_requests_start")))
static volatile uint64_t requests_start_marker[4] = {
    0xf6b8f4b39de7d1ae,
    0xfab91a6940fcb9cf,
    0,
    0
};

__attribute__((used, section(".limine_requests")))
static volatile uint64_t base_revision[3] = {
    0xf9562b2d5c95a6c8,
    0x6a7b384944536bdc,
    6
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_framebuffer_request framebuffer_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST_ID,
    .revision = 0
};

__attribute__((used, section(".limine_requests_end")))
static volatile uint64_t requests_end_marker[2] = {
    0xadc0e0531bb10d03,
    0x9572709f31764c62
};

/* Configuration */

#define FIXED_ONE 1024
#define ANGLE_PERIOD 4096
#define BACK_BUFFER_SIZE (16ULL * 1024ULL * 1024ULL)

typedef struct {
    int32_t x;
    int32_t y;
    int32_t z;
} Vec3;

typedef struct {
    uint8_t r;
    uint8_t g;
    uint8_t b;
} Color;

static uint8_t *back_buffer;

static uint32_t bytes_per_pixel;
static uint64_t buffer_pitch;
static uint64_t buffer_size;

/* Math */

static int32_t sine(int32_t angle)
{
    angle %= ANGLE_PERIOD;

    if (angle < 0)
        angle += ANGLE_PERIOD;

    bool negative = false;

    if (angle >= ANGLE_PERIOD / 2) {
        angle -= ANGLE_PERIOD / 2;
        negative = true;
    }

    int64_t x = angle;

    int64_t result =
        (4LL * x * (2048 - x) * FIXED_ONE) /
        (2048LL * 2048LL);

    return negative ? -(int32_t)result : (int32_t)result;
}

static int32_t cosine(int32_t angle)
{
    return sine(angle + ANGLE_PERIOD / 4);
}

static uint32_t integer_sqrt(uint32_t value)
{
    uint32_t result = 0;
    uint32_t bit = 1u << 30;

    while (bit > value)
        bit >>= 2;

    while (bit != 0) {
        if (value >= result + bit) {
            value -= result + bit;
            result = (result >> 1) + bit;
        } else {
            result >>= 1;
        }

        bit >>= 2;
    }

    return result;
}

/* Color */

static uint32_t channel_value(
    uint8_t value,
    uint8_t mask_size,
    uint8_t mask_shift
)
{
    if (mask_size == 0)
        return 0;

    uint32_t maximum =
        mask_size >= 32 ? 0xFFFFFFFFu :
        ((1u << mask_size) - 1u);

    return ((uint32_t)value * maximum / 255u)
           << mask_shift;
}

static uint32_t pack_color(
    struct limine_framebuffer *fb,
    Color color
)
{
    return
        channel_value(color.r, fb->red_mask_size,
                      fb->red_mask_shift) |
        channel_value(color.g, fb->green_mask_size,
                      fb->green_mask_shift) |
        channel_value(color.b, fb->blue_mask_size,
                      fb->blue_mask_shift);
}

/* Pixel */

static void put_pixel(
    struct limine_framebuffer *fb,
    int32_t x,
    int32_t y,
    Color color
)
{
    if (x < 0 || y < 0 ||
        (uint32_t)x >= fb->width ||
        (uint32_t)y >= fb->height)
        return;

    uint64_t offset =
        (uint64_t)y * buffer_pitch +
        (uint64_t)x * bytes_per_pixel;

    uint32_t packed = pack_color(fb, color);

    for (uint32_t i = 0; i < bytes_per_pixel; i++) {
        back_buffer[offset + i] =
            (uint8_t)(packed >> (i * 8));
    }
}

static void clear_buffer(void)
{
    for (uint64_t i = 0; i < buffer_size; i++)
        back_buffer[i] = 0;
}

/* Framebuffer */

static void present_frame(struct limine_framebuffer *fb)
{
    volatile uint8_t *destination = fb->address;

    uint64_t row_bytes =
        (uint64_t)fb->width * bytes_per_pixel;

    for (uint32_t y = 0; y < fb->height; y++) {
        uint64_t source_offset =
            (uint64_t)y * buffer_pitch;

        uint64_t destination_offset =
            (uint64_t)y * fb->pitch;

        for (uint64_t x = 0; x < row_bytes; x++) {
            destination[destination_offset + x] =
                back_buffer[source_offset + x];
        }
    }
}

/* Background stars */

static uint32_t random_value(uint32_t value)
{
    value ^= value >> 16;
    value *= 0x7feb352d;
    value ^= value >> 15;
    value *= 0x846ca68b;
    value ^= value >> 16;

    return value;
}

static void draw_stars(struct limine_framebuffer *fb)
{
    uint32_t count = (fb->width * fb->height) / 18000;

    if (count > 500)
        count = 500;

    for (uint32_t i = 0; i < count; i++) {
        uint32_t seed = random_value(i + 37);

        int32_t x = seed % fb->width;
        int32_t y = random_value(seed) % fb->height;

        uint8_t brightness =
            100 + (uint8_t)(random_value(seed + 1) % 156);

        Color star = {
            brightness,
            brightness,
            brightness
        };

        put_pixel(fb, x, y, star);
    }
}

/* Continent regions */

typedef struct {
    int16_t x;
    int16_t y;
    int16_t z;
    uint16_t threshold;
} LandRegion;

static const LandRegion land_regions[] = {
    {-650,  420,  560, 850},
    {-720,  170,  430, 860},
    {-470,  620,  620, 880},

    {-350, -250,  920, 900},
    {-270, -650,  690, 900},

    { 100,  650,  750, 890},

    { 120,  100, 1000, 870},
    { 240, -420,  880, 900},

    { 550,  580,  600, 850},
    { 800,  350,  450, 860},
    { 700,  100,  720, 870},

    { 550, -180,  840, 900},
    { 750, -400,  650, 900},

    { 650, -650,  480, 900}
};

static bool is_land(Vec3 p)
{
    for (uint32_t i = 0;
         i < sizeof(land_regions) / sizeof(land_regions[0]);
         i++)
    {
        const LandRegion *region = &land_regions[i];

        int32_t dot =
            (p.x * region->x +
             p.y * region->y +
             p.z * region->z) / FIXED_ONE;

        if (dot > region->threshold)
            return true;
    }

    return false;
}

/* Ocean and land colors */

static Color get_earth_color(Vec3 p)
{
    int32_t light =
        (p.x * -250 + p.y * 150 + p.z * 900)
        / FIXED_ONE;

    if (light < 100)
        light = 100;

    if (light > 1024)
        light = 1024;

    if (is_land(p)) {
        bool forest = p.y < 300 && p.y > -600;

        Color land;

        if (forest) {
            land.r = 35;
            land.g = 125;
            land.b = 65;
        } else {
            land.r = 115;
            land.g = 145;
            land.b = 75;
        }

        land.r = land.r * light / 1024;
        land.g = land.g * light / 1024;
        land.b = land.b * light / 1024;

        return land;
    }

    Color ocean = {
        15,
        75,
        170
    };

    ocean.r = ocean.r * light / 1024;
    ocean.g = ocean.g * light / 1024;
    ocean.b = ocean.b * light / 1024;

    return ocean;
}

/* Earth */

static void draw_earth(
    struct limine_framebuffer *fb,
    uint32_t frame
)
{
    int32_t screen_size =
        fb->width < fb->height ?
        (int32_t)fb->width :
        (int32_t)fb->height;

    int32_t radius = screen_size * 36 / 100;

    if (radius < 20)
        radius = 20;

    int32_t center_x = (int32_t)fb->width / 2;
    int32_t center_y = (int32_t)fb->height / 2;

    int32_t angle = (int32_t)(frame / 2);

    int32_t c = cosine(angle);
    int32_t s = sine(angle);

    int32_t atmosphere_radius = radius + 5;

    for (int32_t y = -atmosphere_radius;
         y <= atmosphere_radius;
         y++)
    {
        for (int32_t x = -atmosphere_radius;
             x <= atmosphere_radius;
             x++)
        {
            int32_t distance = x * x + y * y;
            int32_t outer = atmosphere_radius * atmosphere_radius;
            int32_t inner = radius * radius;

            if (distance <= outer && distance >= inner) {
                Color atmosphere = {15, 85, 190};

                put_pixel(
                    fb,
                    center_x + x,
                    center_y + y,
                    atmosphere
                );
            }
        }
    }

    for (int32_t y = -radius; y <= radius; y++) {
        for (int32_t x = -radius; x <= radius; x++) {
            int64_t nx = (int64_t)x * FIXED_ONE / radius;
            int64_t ny = (int64_t)y * FIXED_ONE / radius;

            int64_t square = nx * nx + ny * ny;

            if (square > FIXED_ONE * FIXED_ONE)
                continue;

            uint32_t remaining =
                (uint32_t)(FIXED_ONE * FIXED_ONE - square);

            int32_t nz = (int32_t)integer_sqrt(remaining);

            Vec3 point = {
                (int32_t)nx,
                (int32_t)ny,
                nz
            };

            Vec3 rotated = {
                (point.x * c + point.z * s) / FIXED_ONE,
                point.y,
                (-point.x * s + point.z * c) / FIXED_ONE
            };

            Color color = get_earth_color(rotated);

            if (point.y > 880 || point.y < -920) {
                color.r = 205;
                color.g = 225;
                color.b = 240;
            }

            put_pixel(
                fb,
                center_x + x,
                center_y + y,
                color
            );
        }
    }
}

/* Cursor */

static void draw_cursor(struct limine_framebuffer *fb)
{
    MouseState mouse = input_mouse_state();

    cur_draw(
        back_buffer,
        fb->width,
        fb->height,
        buffer_pitch,
        fb->bpp,
        fb->red_mask_size,
        fb->red_mask_shift,
        fb->green_mask_size,
        fb->green_mask_shift,
        fb->blue_mask_size,
        fb->blue_mask_shift,
        mouse
    );
}

/* Render */

static void draw_frame(
    struct limine_framebuffer *fb,
    uint32_t frame
)
{
    clear_buffer();

    draw_stars(fb);
    draw_earth(fb, frame);

    draw_cursor(fb);

    present_frame(fb);
}

/* Kernel */

void kmain(void)
{
    if (framebuffer_request.response == NULL)
        for (;;)
            __asm__ volatile ("hlt");

    if (framebuffer_request.response->framebuffer_count == 0)
        for (;;)
            __asm__ volatile ("hlt");

    struct limine_framebuffer *fb =
        framebuffer_request.response->framebuffers[0];

    if (fb == NULL || fb->address == NULL ||
        (fb->bpp != 16 && fb->bpp != 24 && fb->bpp != 32) ||
        fb->red_mask_size == 0 ||
        fb->green_mask_size == 0 ||
        fb->blue_mask_size == 0)
    {
        for (;;)
            __asm__ volatile ("hlt");
    }

    bytes_per_pixel = fb->bpp / 8;

    buffer_pitch =
        (uint64_t)fb->width * bytes_per_pixel;

    buffer_size =
        buffer_pitch * fb->height;

    if (fb->pitch < buffer_pitch ||
        buffer_size > BACK_BUFFER_SIZE)
    {
        for (;;)
            __asm__ volatile ("hlt");
    }

    static uint8_t framebuffer_memory[BACK_BUFFER_SIZE]
        __attribute__((aligned(16)));

    back_buffer = framebuffer_memory;

    /* Memory */

    (void)mem_init();

    /* Input */

    input_init(fb->width, fb->height);

    /* Main loop */

    uint32_t frame = 0;

    while (true) {
        input_poll();

        draw_frame(fb, frame);

        frame++;

        for (volatile uint32_t delay = 0;
             delay < 80000;
             delay++)
        {
            __asm__ volatile ("pause");
        }
    }
}
