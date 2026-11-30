#include "book-page-split.h"

#include <limits.h>
#include <stdlib.h>

enum { GRID_WIDTH = 300, GRID_HEIGHT = 280 };

static unsigned luminance(const uint8_t *rgb)
{
    return (77u * rgb[0] + 150u * rgb[1] + 29u * rgb[2]) / 256;
}

static unsigned percentile(const unsigned histogram[256], unsigned target)
{
    unsigned total = 0;
    for (unsigned value = 0; value < 256; ++value) {
        total += histogram[value];
        if (total >= target)
            return value;
    }
    return 255;
}

static int find_spine(const int *bottom, int left, int right)
{
    int width = right - left;
    int middle = (left + right) / 2;
    int shoulder = width / 24;
    int best_x = -1, best_score = 0;
    for (int x = middle - width / 7; x <= middle + width / 7; ++x) {
        if (bottom[x - 1] < 0 || bottom[x] < 0 || bottom[x + 1] < 0)
            continue;
        int l = bottom[x - shoulder], r = bottom[x + shoulder];
        if (l < 0 || r < 0)
            continue;
        int notch = 3 * (l < r ? l : r) - bottom[x - 1] - bottom[x] - bottom[x + 1];
        int score = 10 * notch - abs(x - middle);
        if (score > best_score) {
            best_score = score;
            best_x = x;
        }
    }
    return best_x;
}

static int bound_page(const uint8_t *grid, int threshold, int left, int right,
                      int top, int bottom, int inside_is_right, BookPage *page)
{
    int first_x = right, last_x = left;
    int first_y = bottom, last_y = top;
    int column_min = (bottom - top) / 10;
    int row_min = (right - left) / 12;
    for (int x = left; x < right; ++x) {
        int count = 0;
        for (int y = top; y < bottom; ++y)
            count += grid[y * GRID_WIDTH + x] >= threshold;
        if (count > column_min) {
            if (x < first_x)
                first_x = x;
            last_x = x + 1;
        }
    }
    for (int y = top; y < bottom; ++y) {
        int count = 0;
        for (int x = left; x < right; ++x)
            count += grid[y * GRID_WIDTH + x] >= threshold;
        if (count > row_min) {
            if (y < first_y)
                first_y = y;
            last_y = y + 1;
        }
    }
    if (last_x <= first_x || last_y <= first_y)
        return -1;
    page->left = inside_is_right && first_x > left + 2 ? first_x - 2 : left;
    page->right = !inside_is_right && last_x < right - 2 ? last_x + 2 : right;
    page->top = first_y > top + 2 ? first_y - 2 : top;
    page->bottom = last_y < bottom - 2 ? last_y + 2 : bottom;
    return 0;
}

int book_find_pages(const uint8_t *rgb, unsigned width, unsigned height, BookPage pages[2])
{
    if (!rgb || width < GRID_WIDTH || height < GRID_HEIGHT ||
        width > 20000 || height > 20000)
        return -1;

    uint8_t grid[GRID_WIDTH * GRID_HEIGHT];
    unsigned histogram[256] = {0};
    for (unsigned y = 0; y < GRID_HEIGHT; ++y) {
        for (unsigned x = 0; x < GRID_WIDTH; ++x) {
            unsigned sy = (2 * y + 1) * height / (2 * GRID_HEIGHT);
            unsigned sx = (2 * x + 1) * width / (2 * GRID_WIDTH);
            unsigned light = luminance(rgb + 3 * ((size_t)sy * width + sx));
            grid[y * GRID_WIDTH + x] = light;
            ++histogram[light];
        }
    }

    unsigned dark = percentile(histogram, GRID_WIDTH * GRID_HEIGHT / 10);
    unsigned light = percentile(histogram, GRID_WIDTH * GRID_HEIGHT * 9 / 10);
    if (light - dark < 45)
        return -1;
    int threshold = (dark + light) / 2;
    int top = GRID_HEIGHT, bottom = 0;
    for (int y = 0; y < GRID_HEIGHT; ++y) {
        int count = 0;
        for (int x = GRID_WIDTH / 20; x < GRID_WIDTH * 19 / 20; ++x)
            count += grid[y * GRID_WIDTH + x] >= threshold;
        if (count >= GRID_WIDTH / 5) {
            if (top == GRID_HEIGHT)
                top = y;
            bottom = y + 1;
        }
    }
    if (bottom - top < GRID_HEIGHT / 5)
        return -1;
    top = top > 5 ? top - 5 : 0;
    bottom = bottom < GRID_HEIGHT - 4 ? bottom + 4 : GRID_HEIGHT;

    int contour[GRID_WIDTH];
    int left = GRID_WIDTH, right = 0;
    for (int x = 0; x < GRID_WIDTH; ++x) {
        int count = 0;
        contour[x] = -1;
        for (int y = top; y < bottom; ++y) {
            int bright = grid[y * GRID_WIDTH + x] >= threshold;
            count += bright;
            if (bright && y > top && grid[(y - 1) * GRID_WIDTH + x] >= threshold)
                contour[x] = y;
        }
        if (count > (bottom - top) / 5) {
            if (left == GRID_WIDTH)
                left = x;
            right = x + 1;
        }
    }
    if (right - left < GRID_WIDTH / 3)
        return -1;

    int spine = find_spine(contour, left, right);
    if (spine < 0)
        return -1;
    left = left > 3 ? left - 3 : 0;
    right = right < GRID_WIDTH - 3 ? right + 3 : GRID_WIDTH;
    if (bound_page(grid, threshold, left, spine, top, bottom, 1, &pages[0]) ||
        bound_page(grid, threshold, spine, right, top, bottom, 0, &pages[1]))
        return -1;
    for (int page = 0; page < 2; ++page) {
        pages[page].left = pages[page].left * width / GRID_WIDTH;
        pages[page].right = pages[page].right * width / GRID_WIDTH;
        pages[page].top = pages[page].top * height / GRID_HEIGHT;
        pages[page].bottom = (pages[page].bottom * height + GRID_HEIGHT - 1) / GRID_HEIGHT;
    }
    return 0;
}
