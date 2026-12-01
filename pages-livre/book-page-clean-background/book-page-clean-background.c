#include "book-page-clean-background.h"

#include <stddef.h>
#include <stdlib.h>

static unsigned light(const uint8_t *rgb)
{
    return (77u * rgb[0] + 150u * rgb[1] + 29u * rgb[2] + 128) / 256;
}

static unsigned color_span(const uint8_t *rgb)
{
    unsigned low = rgb[0], high = rgb[0];
    for (unsigned c = 1; c < 3; ++c) {
        if (rgb[c] < low)
            low = rgb[c];
        if (rgb[c] > high)
            high = rgb[c];
    }
    return high - low;
}

/* The monotone queue keeps the extreme of a sliding window in linear time. */
static void morph_line(const uint8_t *source, uint8_t *result, unsigned length,
                       size_t step, unsigned radius, int maximum, unsigned *queue)
{
    unsigned head = 0, tail = 0, next = 0;
    for (unsigned i = 0; i < length; ++i) {
        unsigned left = i > radius ? i - radius : 0;
        unsigned right = i + radius < length ? i + radius : length - 1;
        while (head < tail && queue[head] < left)
            ++head;
        while (next <= right) {
            uint8_t value = source[next * step];
            while (head < tail) {
                uint8_t previous = source[queue[tail - 1] * step];
                if (maximum ? previous > value : previous < value)
                    break;
                --tail;
            }
            queue[tail++] = next++;
        }
        result[i * step] = source[queue[head] * step];
    }
}

static void morph_square(uint8_t *image, uint8_t *scratch, unsigned width, unsigned height,
                         unsigned radius, int maximum, unsigned *queue)
{
    for (unsigned y = 0; y < height; ++y) {
        size_t row = (size_t)y * width;
        morph_line(image + row, scratch + row, width, 1, radius, maximum, queue);
    }
    for (unsigned x = 0; x < width; ++x)
        morph_line(scratch + x, image + x, height, width, radius, maximum, queue);
}

static double transition(double x)
{
    if (x <= 0)
        return 0;
    if (x >= 1)
        return 1;
    return x * x * (3 - 2 * x);
}

int book_page_clean_background(uint8_t *rgb, unsigned width, unsigned height, unsigned radius)
{
    if (!rgb || !width || !height || width > 20000 || height > 20000 || radius > 128)
        return -1;
    if (!radius)
        return 0;

    size_t size = (size_t)width * height;
    unsigned *queue = malloc((size_t)(width > height ? width : height) * sizeof *queue);
    uint8_t *luma = malloc(size), *background = malloc(size);
    uint8_t *scratch = malloc(size), *protect = malloc(size);
    int failed = !queue || !luma || !background || !scratch || !protect;
    if (!failed) {
        for (size_t i = 0; i < size; ++i)
            background[i] = luma[i] = light(rgb + 3 * i);

        /* Closing estimates the paper, but is never applied to the RGB output. */
        morph_square(background, scratch, width, height, radius, 1, queue);
        morph_square(background, scratch, width, height, radius, 0, queue);

        for (size_t i = 0; i < size; ++i) {
            unsigned chroma = color_span(rgb + 3 * i);
            int difference = (int)background[i] - luma[i];
            protect[i] = luma[i] < 189 || chroma >= 20 || (difference >= 28 && luma[i] < 219);
        }
        morph_square(protect, scratch, width, height, 2, 1, queue);

        for (size_t i = 0; i < size; ++i) {
            if (protect[i])
                continue;
            uint8_t *pixel = rgb + 3 * i;
            int difference = (int)background[i] - luma[i];
            double strength = transition((luma[i] - 199.0) / 38) *
                              transition((39.0 - difference) / 26) *
                              transition((19.0 - color_span(pixel)) / 11);
            for (unsigned c = 0; c < 3; ++c)
                pixel[c] += (uint8_t)((255 - pixel[c]) * strength + 0.5);
        }
    }
    free(protect);
    free(scratch);
    free(background);
    free(luma);
    free(queue);
    return failed ? -1 : 0;
}
