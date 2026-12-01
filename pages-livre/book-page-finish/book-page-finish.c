#include "book-page-finish.h"

#include <math.h>
#include <stddef.h>
#include <stdlib.h>

enum { TILE_SIZE = 128 };

typedef struct {
    double channel[3];
} Paper;

static unsigned luminance(const uint8_t *pixel)
{
    return (77u * pixel[0] + 150u * pixel[1] + 29u * pixel[2] + 128) / 256;
}

static unsigned quantile(const unsigned hist[256], unsigned rank)
{
    unsigned count = 0;
    for (unsigned i = 0; i < 256; ++i) {
        count += hist[i];
        if (count > rank)
            return i;
    }
    return 255;
}

static Paper paper_color(const uint8_t *rgb, unsigned width, unsigned height,
                         unsigned center_x, unsigned center_y)
{
    unsigned left = center_x > TILE_SIZE ? center_x - TILE_SIZE : 0;
    unsigned right = center_x + TILE_SIZE < width ? center_x + TILE_SIZE : width;
    unsigned top = center_y > TILE_SIZE ? center_y - TILE_SIZE : 0;
    unsigned bottom = center_y + TILE_SIZE < height ? center_y + TILE_SIZE : height;
    unsigned hist[256] = {0}, count = 0;
    for (unsigned y = top; y < bottom; y += 3) {
        for (unsigned x = left; x < right; x += 3) {
            ++hist[luminance(rgb + 3 * ((size_t)y * width + x))];
            ++count;
        }
    }

    /* Use the bright part of a local neighborhood. Exclude ink and the
     * brightest isolated highlights from the estimate of unprinted paper. */
    unsigned low = quantile(hist, count * 76 / 100);
    unsigned high = quantile(hist, count * 95 / 100);
    Paper paper = {{0}};
    unsigned samples = 0;
    for (unsigned y = top; y < bottom; y += 3) {
        for (unsigned x = left; x < right; x += 3) {
            const uint8_t *pixel = rgb + 3 * ((size_t)y * width + x);
            unsigned light = luminance(pixel);
            if (light >= low && light <= high) {
                for (unsigned c = 0; c < 3; ++c)
                    paper.channel[c] += pixel[c];
                ++samples;
            }
        }
    }
    for (unsigned c = 0; c < 3; ++c)
        paper.channel[c] = fmax(100, paper.channel[c] / samples);
    return paper;
}

static unsigned clamped_coordinate(int coordinate, unsigned limit)
{
    if (coordinate < 0)
        return 0;
    return coordinate < (int)limit ? (unsigned)coordinate : limit - 1;
}

static unsigned smooth_line(const uint8_t *pixels, size_t step, unsigned position, unsigned length)
{
    static const unsigned weights[] = {1, 4, 6, 4, 1};
    unsigned sum = 0;
    for (int i = -2; i <= 2; ++i)
        sum += weights[i + 2] * pixels[step * clamped_coordinate((int)position + i, length)];
    return (sum + 8) / 16;
}

static void whiten(uint8_t *pixel, const double paper[3], double detail, BookFinish settings)
{
    double corrected[3];
    for (unsigned c = 0; c < 3; ++c)
        corrected[c] = (pixel[c] + detail) * 255 / paper[c];

    double y = (77 * corrected[0] + 150 * corrected[1] + 29 * corrected[2]) / 256;
    double low = fmin(corrected[0], fmin(corrected[1], corrected[2]));
    double high = fmax(corrected[0], fmax(corrected[1], corrected[2]));
    double level = (y - settings.black) * 255 / (settings.white - settings.black);
    level = fmax(0, fmin(255, level));
    double highlight = fmin(1, fmax(0, (y - 168) / 72));
    level += settings.paper_lift * highlight * highlight * (3 - 2 * highlight) * (255 - level);

    /* Protect saturated ink from clipping as a page highlight or shadow.
     * Scale the chroma uniformly when the requested RGB lies outside gamut. */
    double saturation = fmin(1, fmax(0, (high - low - 10) / 70));
    level += saturation * (fmax(0, fmin(255, y)) - level);
    double chroma = 1;
    if (y > low)
        chroma = fmin(chroma, level / (y - low));
    if (high > y)
        chroma = fmin(chroma, (255 - level) / (high - y));
    for (unsigned c = 0; c < 3; ++c)
        pixel[c] = (uint8_t)lround(fmax(0, fmin(255, level + chroma * (corrected[c] - y))));
}

int book_page_finish(uint8_t *rgb, unsigned width, unsigned height, BookFinish settings)
{
    if (!rgb || !width || !height || width > 20000 || height > 20000 ||
        !(settings.sharpness >= 0 && settings.sharpness <= 2) ||
        !(settings.black >= 0 && settings.black < settings.white && settings.white <= 255) ||
        !(settings.paper_lift >= 0 && settings.paper_lift <= 1))
        return -1;
    unsigned columns = 1 + (width - 1) / TILE_SIZE;
    unsigned rows = 1 + (height - 1) / TILE_SIZE;
    size_t count = (size_t)width * height;
    Paper *map = malloc((size_t)columns * rows * sizeof *map);
    uint8_t *light = malloc(count), *blur = malloc(count);
    if (!map || !light || !blur) {
        free(map);
        free(light);
        free(blur);
        return -1;
    }

    for (unsigned y = 0; y < rows; ++y)
        for (unsigned x = 0; x < columns; ++x)
            map[(size_t)y * columns + x] = paper_color(rgb, width, height, x * TILE_SIZE, y * TILE_SIZE);
    for (size_t i = 0; i < count; ++i)
        light[i] = luminance(rgb + 3 * i);
    for (unsigned y = 0; y < height; ++y)
        for (unsigned x = 0; x < width; ++x)
            blur[(size_t)y * width + x] = smooth_line(light + (size_t)y * width, 1, x, width);

    for (unsigned y = 0; y < height; ++y) {
        unsigned ty = y / TILE_SIZE, by = ty + (ty + 1 < rows);
        double dy = (y % TILE_SIZE) / (double)TILE_SIZE;
        for (unsigned x = 0; x < width; ++x) {
            size_t i = (size_t)y * width + x;
            double edge = (int)light[i] - (int)smooth_line(blur + x, width, y, height);
            double detail = copysign(fmin(24, settings.sharpness * fmax(0, fabs(edge) - 2)), edge);
            unsigned tx = x / TILE_SIZE, bx = tx + (tx + 1 < columns);
            double dx = (x % TILE_SIZE) / (double)TILE_SIZE;
            double paper[3];
            for (unsigned c = 0; c < 3; ++c) {
                double upper = (1 - dx) * map[(size_t)ty * columns + tx].channel[c] +
                               dx * map[(size_t)ty * columns + bx].channel[c];
                double lower = (1 - dx) * map[(size_t)by * columns + tx].channel[c] +
                               dx * map[(size_t)by * columns + bx].channel[c];
                paper[c] = (1 - dy) * upper + dy * lower;
            }
            whiten(rgb + 3 * i, paper, detail, settings);
        }
    }
    free(map);
    free(light);
    free(blur);
    return 0;
}
