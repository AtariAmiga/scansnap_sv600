#ifndef SV600_BOOK_PAGE_DEWARP_H
#define SV600_BOOK_PAGE_DEWARP_H

#include "book-page-split/book-page-split.h"

enum { BOOK_TRACE_STEPS = 6 };
enum { BOOK_ARC_LEFT = 1, BOOK_ARC_RIGHT = 2 };

/* A sampled source curve for level 0 (top) through BOOK_TRACE_STEPS (bottom). */
typedef void (*BookTrace)(void *context, unsigned side, unsigned level,
                          const double *x, const double *y, unsigned count);
typedef enum { BOOK_EDGE_TOP, BOOK_EDGE_BOTTOM, BOOK_EDGE_OUTER } BookEdge;
typedef void (*BookPoint)(void *context, unsigned side, BookEdge edge,
                          double x, double y, int retained);

typedef struct {
    uint8_t *pixels;
    unsigned width, height, spine;
} BookSpread;

/* Render both sides into one packed RGB raster. Bounds and spine are initial
 * estimates in the source image. On success the caller owns spread->pixels.
 * arc_sides selects the sides using single arcs instead of the contour splines.
 * Return 1 on success, 0 if contours are insufficient, or -1 on error. */
int book_spread_dewarp(const uint8_t *source, unsigned width, unsigned height,
                       const BookPage bounds[2], BookSpread *spread, unsigned arc_sides,
                       BookTrace trace, BookPoint point, void *context);

#endif
