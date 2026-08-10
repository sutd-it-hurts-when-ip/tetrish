#ifndef INPUT_H
#define INPUT_H

#include "tetrisbrain.h"

tb_input_t tetrisu_map_key(int ch);
// Reads one user action from ncurses input.
// Returns 1 while game should continue.
// Returns 0 when caller should terminate (quit key).
int tetrisu_read_input(tb_input_t *out);

#endif
