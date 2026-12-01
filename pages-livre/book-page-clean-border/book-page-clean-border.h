#ifndef SV600_BOOK_PAGE_CLEAN_BORDER_H
#define SV600_BOOK_PAGE_CLEAN_BORDER_H

#include <stdint.h>

/* Paint the four sides of a packed RGB8 image white, leaving the center intact. */
int book_page_clean_border(uint8_t *rgb, unsigned width, unsigned height, unsigned margin);

#endif
