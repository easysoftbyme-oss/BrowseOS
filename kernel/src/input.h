#ifndef BROWSEOS_INPUT_H
#define BROWSEOS_INPUT_H

#include <stdbool.h>
#include <stdint.h>
#include "mouse.h"

void input_init(uint32_t width, uint32_t height);
void input_poll(void);
MouseState input_mouse_state(void);

#endif