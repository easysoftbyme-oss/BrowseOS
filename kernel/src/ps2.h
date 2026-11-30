
#ifndef BROWSEOS_PS2_H
#define BROWSEOS_PS2_H

#include <stdint.h>
#include <stdbool.h>

uint8_t ps2_in(uint16_t port);
void ps2_out(uint16_t port, uint8_t value);

bool ps2_wait_input(void);
bool ps2_wait_output(void);

bool ps2_read(uint8_t *value);
bool ps2_read_aux(uint8_t *value);
bool ps2_read_controller(uint8_t *value);

bool ps2_write(uint8_t value);
bool ps2_write_mouse(uint8_t value);

#endif
