#ifndef SV600_BOOK_HEADER_DEWARP_H
#define SV600_BOOK_HEADER_DEWARP_H

#include <stdint.h>

typedef void (*BookHeaderTrace)(void *context, const double *x, const double *y,
                                unsigned count, double target);

/* Correct a long header rule locally. Render into a separate RGB8 buffer.
 * Return 1 when a rule was used, 0 when copied as-is, or -1 on failure. */
int book_header_dewarp(const uint8_t *source, uint8_t *output, unsigned width,
                       unsigned height, BookHeaderTrace trace, void *context);

/* Detect long page rules. Isolated rules in the body require corroboration. */
int book_page_rules(const uint8_t *source, unsigned width, unsigned height,
                    BookHeaderTrace trace, void *context);

#endif
