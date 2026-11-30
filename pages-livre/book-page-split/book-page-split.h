#ifndef SV600_BOOK_H
#define SV600_BOOK_H

#include <stdint.h>

typedef struct {
    unsigned left, top, right, bottom;
} BookPage;

/* Find two light pages of a vertically oriented spread on a darker surface. */
int book_find_pages(const uint8_t *rgb, unsigned width, unsigned height, BookPage pages[2]);

#endif
