#ifndef INPUT_H
#define INPUT_H

#include "tetrisbrain.h"

tb_input_t tetrisu_map_key(int ch);
// Reads one user action from ncurses input.
// out --> mapped gameplay intent
// should_quit --> set to 1 when quit key is pressed
// returns 1 on successful poll, 0 on invalid args / poll failure
int tetrisu_read_input(tb_input_t *out, int *should_quit);

#endif
