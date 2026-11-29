#ifndef SV600_BOOK_PAGE_DEWARP_H
#define SV600_BOOK_PAGE_DEWARP_H

#include "book-page-split/book-page-split.h"

typedef struct {
    uint8_t *pixels;
    unsigned width, height, spine;
} BookSpread;

/* Render both sides into one packed RGB raster. Bounds and spine are initial
 * estimates in the source image. On success the caller owns spread->pixels.
 * Return 1 on success, 0 if contours are insufficient, or -1 on error. */
int book_spread_dewarp(const uint8_t *source, unsigned width, unsigned height,
                       const BookPage bounds[2], BookSpread *spread);

#endif
