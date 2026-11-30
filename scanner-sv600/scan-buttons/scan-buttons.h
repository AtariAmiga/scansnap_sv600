#ifndef SV600_PANEL_H
#define SV600_PANEL_H

#include <stdint.h>

int sv600_panel_read(int fd, uint8_t status[32]);
int sv600_button(int fd);

#endif
