#ifndef SV600_CHROMATIC_PATTERN_TEST_H
#define SV600_CHROMATIC_PATTERN_TEST_H

#include "scanner-protocol/scanner-protocol.h"
#include <stddef.h>

/* Generated ink strokes with a known channel offset at the pixel level. */
static inline uint8_t sv600_test_chromatic_pixel(size_t offset)
{
    size_t pixel = offset / 3;
    unsigned channel = offset % 3;
    int x = (int)(pixel % SV600_WIDTH) + (int)channel - 1;
    int y = (int)(pixel / SV600_WIDTH) + 4 * ((int)channel - 1);
    int horizontal = y % 31 >= 10 && y % 31 <= 11 &&
                     x % 211 > 11 && x % 211 < 175;
    int vertical = x % 47 >= 0 && x % 47 < 3 && y % 19 > 4;
    return horizontal || vertical ? 16 : 234;
}

#endif
