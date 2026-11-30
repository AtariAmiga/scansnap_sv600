#include "rgb-alignment.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_X = 2, MAX_Y = 10, MARGIN = MAX_Y + 2 };
typedef struct { int x, y, dx, dy; } Edge;

static const uint8_t *pixel(const uint8_t *rgb, unsigned width, int x, int y)
{
    return rgb + 3 * ((size_t)y * width + x);
}

static size_t find_edges(const uint8_t *rgb, unsigned width, unsigned height,
                         unsigned band, Edge *edges)
{
    int top = (int)(band * height / CHROMATIC_BANDS);
    int bottom = (int)((band + 1) * height / CHROMATIC_BANDS);
    if (top < MARGIN)
        top = MARGIN;
    if (bottom > (int)height - MARGIN)
        bottom = (int)height - MARGIN;
    size_t count = 0;
    for (int y = top; y < bottom; y += 3) {
        for (int x = MARGIN + (int)(width / 10); x < (int)(9 * width / 10) - MARGIN; x += 4) {
            int dx = pixel(rgb, width, x + 1, y)[1] - pixel(rgb, width, x - 1, y)[1];
            int dy = pixel(rgb, width, x, y + 1)[1] - pixel(rgb, width, x, y - 1)[1];
            if (abs(dx) + abs(dy) >= 32)
                edges[count++] = (Edge){x, y, dx, dy};
        }
    }
    return count;
}

static double score_offset(const uint8_t *rgb, unsigned width, unsigned channel,
                           const Edge *edges, size_t count, int dx, int dy)
{
    double cross = 0, reference = 0, shifted = 0;
    for (size_t i = 0; i < count; ++i) {
        int x = edges[i].x + dx, y = edges[i].y + dy;
        int gx = pixel(rgb, width, x + 1, y)[channel] - pixel(rgb, width, x - 1, y)[channel];
        int gy = pixel(rgb, width, x, y + 1)[channel] - pixel(rgb, width, x, y - 1)[channel];
        cross += gx * edges[i].dx + gy * edges[i].dy;
        reference += edges[i].dx * edges[i].dx + edges[i].dy * edges[i].dy;
        shifted += gx * gx + gy * gy;
    }
    return shifted ? cross / sqrt(reference * shifted) : 0;
}

static double peak_offset(double previous, double peak, double next)
{
    double curvature = previous - 2 * peak + next;
    return curvature < -0.001 ? 0.5 * (previous - next) / curvature : 0;
}

static int estimate(const uint8_t *rgb, unsigned width, unsigned channel,
                    const Edge *edges, size_t count, double *x_shift, double *y_shift)
{
    if (count < 30)
        return 0;
    double scores[2 * MAX_Y + 1][2 * MAX_X + 1];
    int bx = MAX_X, by = MAX_Y;
    double best = -1;
    for (int y = 0; y <= 2 * MAX_Y; ++y) {
        for (int x = 0; x <= 2 * MAX_X; ++x) {
            double score = score_offset(rgb, width, channel, edges, count, x - MAX_X, y - MAX_Y);
            scores[y][x] = score;
            if (score > best) {
                best = score;
                bx = x;
                by = y;
            }
        }
    }
    if (best < 0.5 || by == 0 || by == 2 * MAX_Y)
        return 0;
    *x_shift = bx - MAX_X;
    *y_shift = by - MAX_Y + peak_offset(scores[by - 1][bx], best, scores[by + 1][bx]);
    if (bx > 0 && bx < 2 * MAX_X)
        *x_shift += peak_offset(scores[by][bx - 1], best, scores[by][bx + 1]);
    return 1;
}

static double interpolate(double a, double b, double fraction)
{
    return a + (b - a) * fraction;
}

static void fill_unmeasured(double values[CHROMATIC_BANDS], const int valid[CHROMATIC_BANDS])
{
    for (int i = 0; i < CHROMATIC_BANDS; ++i) {
        if (valid[i])
            continue;
        int a = i - 1, b = i + 1;
        while (a >= 0 && !valid[a])
            --a;
        while (b < CHROMATIC_BANDS && !valid[b])
            ++b;
        if (a >= 0 && b < CHROMATIC_BANDS)
            values[i] = interpolate(values[a], values[b], (double)(i - a) / (b - a));
        else if (a >= 0)
            values[i] = values[a];
        else if (b < CHROMATIC_BANDS)
            values[i] = values[b];
    }
}

static double band_shift(const double values[CHROMATIC_BANDS], unsigned y, unsigned height)
{
    double position = (y + 0.5) * CHROMATIC_BANDS / height - 0.5;
    if (position <= 0)
        return values[0];
    if (position >= CHROMATIC_BANDS - 1)
        return values[CHROMATIC_BANDS - 1];
    int band = (int)position;
    return interpolate(values[band], values[band + 1], position - band);
}

static uint8_t sample(const uint8_t *rgb, unsigned width, unsigned height, double x, double y,
                      unsigned channel)
{
    x = fmax(0, fmin(x, width - 1.0));
    y = fmax(0, fmin(y, height - 1.0));
    int ix = (int)x, iy = (int)y;
    int right = ix + 1 < (int)width ? ix + 1 : ix;
    int bottom = iy + 1 < (int)height ? iy + 1 : iy;
    double a = interpolate(pixel(rgb, width, ix, iy)[channel],
                           pixel(rgb, width, right, iy)[channel], x - ix);
    double b = interpolate(pixel(rgb, width, ix, bottom)[channel],
                           pixel(rgb, width, right, bottom)[channel], x - ix);
    return (uint8_t)lround(interpolate(a, b, y - iy));
}

int chromatic_align(uint8_t *rgb, unsigned width, unsigned height, ChromaticAlignment *alignment)
{
    *alignment = (ChromaticAlignment){0};
    if (!rgb || width < 64 || height < 64 || width > 20000 || height > 20000)
        return -1;

    size_t samples = ((width + 3) / 4) * ((height / CHROMATIC_BANDS + 5) / 3);
    Edge *edges = malloc(samples * sizeof *edges);
    if (!edges)
        return -1;
    int valid[2][CHROMATIC_BANDS] = {{0}};
    for (unsigned band = 0; band < CHROMATIC_BANDS; ++band) {
        size_t count = find_edges(rgb, width, height, band, edges);
        for (unsigned c = 0; c < 2; ++c) {
            valid[c][band] = estimate(rgb, width, c * 2, edges, count,
                                      &alignment->dx[c][band], &alignment->dy[c][band]);
            alignment->measured[c] += valid[c][band];
        }
    }
    free(edges);
    if (!alignment->measured[0] && !alignment->measured[1])
        return 0;
    for (unsigned c = 0; c < 2; ++c) {
        fill_unmeasured(alignment->dx[c], valid[c]);
        fill_unmeasured(alignment->dy[c], valid[c]);
    }

    size_t bytes = (size_t)width * height * 3;
    uint8_t *source = malloc(bytes);
    if (!source)
        return -1;
    memcpy(source, rgb, bytes);
    for (unsigned y = 0; y < height; ++y) {
        for (unsigned c = 0; c < 2; ++c) {
            if (!alignment->measured[c])
                continue;
            double dx = band_shift(alignment->dx[c], y, height);
            double dy = band_shift(alignment->dy[c], y, height);
            for (unsigned x = 0; x < width; ++x)
                rgb[3 * ((size_t)y * width + x) + c * 2] =
                    sample(source, width, height, x + dx, y + dy, c * 2);
        }
    }
    free(source);
    return 0;
}
