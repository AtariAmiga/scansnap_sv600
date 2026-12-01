#ifndef SV600_BOOK_PAGE_CLEAN_BACKGROUND_H
#define SV600_BOOK_PAGE_CLEAN_BACKGROUND_H

#include <stdint.h>

/* Clean light paper in an RGB8 page in place, protecting printed details. */
int book_page_clean_background(uint8_t *rgb, unsigned width, unsigned height, unsigned radius);

#endif
