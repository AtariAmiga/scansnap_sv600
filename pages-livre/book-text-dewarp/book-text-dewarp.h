#ifndef SV600_BOOK_TEXT_DEWARP_H
#define SV600_BOOK_TEXT_DEWARP_H

#include <stdint.h>

typedef void (*BookTextTrace)(void *context, const double *x, const double *y,
                              unsigned count, double target, int rule);

/* Render an RGB8 page into a separate buffer of the same size.
 * Return the number of baselines used, or -1 on invalid input or allocation failure. */
int book_text_dewarp(const uint8_t *source, uint8_t *destination, unsigned width,
                     unsigned height, int use_rules, BookTextTrace trace, void *context);

#endif
