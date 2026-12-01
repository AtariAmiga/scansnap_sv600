#include "book-page-clean-border.h"

#include <stddef.h>
#include <string.h>

int book_page_clean_border(uint8_t *rgb, unsigned width, unsigned height, unsigned margin)
{
    if (!rgb || !width || !height || width > 20000 || height > 20000 ||
        margin > (width - 1) / 2 || margin > (height - 1) / 2)
        return -1;

    size_t stride = (size_t)width * 3;
    size_t band = (size_t)margin * 3;
    memset(rgb, 255, margin * stride);
    memset(rgb + (height - margin) * stride, 255, margin * stride);
    for (unsigned y = margin; y < height - margin; ++y) {
        uint8_t *row = rgb + y * stride;
        memset(row, 255, band);
        memset(row + stride - band, 255, band);
    }
    return 0;
}
