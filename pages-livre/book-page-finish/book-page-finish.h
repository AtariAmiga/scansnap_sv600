#ifndef SV600_BOOK_PAGE_FINISH_H
#define SV600_BOOK_PAGE_FINISH_H

#include <stdint.h>

typedef struct {
    double sharpness;
    double black, white, paper_lift;
} BookFinish;

/* Adjust an RGB8 page in place. Return -1 on invalid input or allocation failure. */
int book_page_finish(uint8_t *rgb, unsigned width, unsigned height, BookFinish settings);

#endif
