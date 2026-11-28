#ifndef SV600_SCANNER_H
#define SV600_SCANNER_H

#include <signal.h>
#include <stdint.h>

enum {
    SV600_WIDTH = 5572,
    SV600_HEIGHT = 4352,
    SV600_DPI = 300,
    SV600_BLOCK = SV600_WIDTH * 3 * 8
};

int sv600_start(int fd);
int sv600_abort(int fd);

enum { SV600_READ_CANCELLED = 2 };
int sv600_read_block(int fd, uint8_t data[SV600_BLOCK],
                     const volatile sig_atomic_t *cancelled);
int sv600_parameters(int fd, uint8_t data[80]);

#endif
