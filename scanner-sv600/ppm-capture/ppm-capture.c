#include "ppm-capture.h"
#include "scanner-protocol/scanner-protocol.h"

static volatile sig_atomic_t cancelled;

int sv600_capture(int fd, FILE *output)
{
    uint8_t block[SV600_BLOCK];
    if (sv600_start(fd) || fprintf(output, "P6\n%d %d\n255\n", SV600_WIDTH, SV600_HEIGHT) < 0)
        return 1;
    for (size_t size = (size_t)SV600_WIDTH * SV600_HEIGHT * 3; size; size -= sizeof block) {
        int result = sv600_read_block(fd, block, &cancelled);
        if (result == SV600_READ_CANCELLED)
            return result;
        if (result ||
            fwrite(block, 1, sizeof block, output) != sizeof block)
            return 1;
    }
    return fflush(output) == EOF;
}
