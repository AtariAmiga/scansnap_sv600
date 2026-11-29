#include "book-page-dewarp.h"

#include <math.h>
#include <stddef.h>
#include <stdlib.h>

enum { COLUMNS = 129, ROWS = 256 };

typedef struct {
    const uint8_t *pixels;
    unsigned width, height, stride;
} PageView;

typedef struct {
    double upper[COLUMNS], lower[COLUMNS];
    double left[COLUMNS], right[COLUMNS];
    unsigned width, height;
} PageCurves;

static unsigned light(const uint8_t *pixel)
{
    return (77u * pixel[0] + 150u * pixel[1] + 29u * pixel[2]) / 256;
}

static int median(unsigned histogram[256], unsigned count)
{
    unsigned cumulative = 0;
    for (int i = 0; i < 256; ++i) {
        cumulative += histogram[i];
        if (cumulative > count / 2)
            return i;
    }
    return 255;
}

static int paper_threshold(PageView view)
{
    unsigned histogram[256] = {0};
    for (unsigned y = 1; y <= 15; ++y)
        for (unsigned x = 1; x <= 15; ++x)
            ++histogram[light(view.pixels + 3 * ((size_t)(view.height * y / 16) * view.stride +
                                               view.width * x / 16))];
    int paper = median(histogram, 225);
    return paper - 64;
}

/* Require a sustained transition so individual letters and grid lines do not
 * become page contours. Each sampled column covers a narrow strip. */
static void contours(PageView view, int threshold, int top[COLUMNS], int bottom[COLUMNS])
{
    unsigned width = view.width, height = view.height;
    for (unsigned i = 0; i < COLUMNS; ++i) {
        unsigned x = i * (width - 1) / (COLUMNS - 1);
        unsigned dx = width / (2 * COLUMNS);
        unsigned left = x > dx ? x - dx : 0;
        unsigned right = x + dx < width ? x + dx : width - 1;
        int first = -1, last = -1;
        int run = 0;
        for (int row = 0; row < ROWS; ++row) {
            unsigned y = row * (height - 1) / (ROWS - 1);
            const uint8_t *line = view.pixels + 3 * (size_t)y * view.stride;
            int paper = (light(line + 3 * left) >= (unsigned)threshold) +
                        (light(line + 3 * x) >= (unsigned)threshold) +
                        (light(line + 3 * right) >= (unsigned)threshold);
            run = paper >= 2 ? run + 1 : 0;
            if (run >= 5) {
                if (first < 0)
                    first = row - 4;
                last = row;
            }
        }
        top[i] = first;
        bottom[i] = last;
    }
}

static double smoothed(const int edge[COLUMNS], int x, int first, int last)
{
    if (x < first)
        x = first;
    if (x > last)
        x = last;
    double total = 0, weights = 0;
    for (int offset = -10; offset <= 10; ++offset) {
        int index = x + offset;
        if (index < first || index > last)
            continue;
        int weight = 11 - (offset < 0 ? -offset : offset);
        total += edge[index] * weight;
        weights += weight;
    }
    return total / weights;
}

/* Cubic Hermite interpolation through the smoothed contour samples. */
static double spline(const double curve[COLUMNS], double coordinate)
{
    double x = fmin(COLUMNS - 1, fmax(0, coordinate));
    int i = (int)x;
    if (i == COLUMNS - 1)
        return curve[i];
    double t = x - i;
    double a = curve[i], b = curve[i + 1];
    double da = (b - curve[i > 0 ? i - 1 : i]) / 2;
    double db = (curve[i + 2 < COLUMNS ? i + 2 : i + 1] - a) / 2;
    return a + t * (da + t * (3 * (b - a) - 2 * da - db +
                              t * (2 * (a - b) + da + db)));
}

static double ruled_y(const double upper[COLUMNS], const double lower[COLUMNS],
                       double column, double fraction)
{
    return (1 - fraction) * spline(upper, column) + fraction * spline(lower, column);
}

static int side(PageView view, int threshold,
                const double upper[COLUMNS], const double lower[COLUMNS],
                double fraction, int middle, int direction)
{
    unsigned width = view.width, height = view.height;
    int last = middle, dark = 0;
    for (int col = middle; col >= 0 && col < COLUMNS; col += direction) {
        unsigned x = col * (width - 1) / (COLUMNS - 1);
        unsigned y = lround(ruled_y(upper, lower, col, fraction));
        unsigned step = height / 150;
        unsigned votes = 0;
        for (int offset = -1; offset <= 1; ++offset) {
            int sample = (int)y + offset * (int)step;
            if (sample >= 0 && sample < (int)height)
                votes += light(view.pixels + 3 * ((size_t)sample * view.stride + x)) >= (unsigned)threshold;
        }
        if (votes >= 2) {
            last = col;
            dark = 0;
        } else if (++dark == 4) {
            break;
        }
    }
    return last;
}

static void sample_rgb(const uint8_t *source, unsigned width, unsigned height,
                       double x, double y, uint8_t *pixel)
{
    x = fmin(width - 1, fmax(0, x));
    y = fmin(height - 1, fmax(0, y));
    unsigned x0 = (unsigned)x, y0 = (unsigned)y;
    unsigned x1 = x0 + (x0 < width - 1), y1 = y0 + (y0 < height - 1);
    double dx = x - x0, dy = y - y0;
    for (unsigned c = 0; c < 3; ++c) {
        double a = (1 - dx) * source[3 * ((size_t)y0 * width + x0) + c] +
                   dx * source[3 * ((size_t)y0 * width + x1) + c];
        double b = (1 - dx) * source[3 * ((size_t)y1 * width + x0) + c] +
                   dx * source[3 * ((size_t)y1 * width + x1) + c];
        pixel[c] = (uint8_t)((1 - dy) * a + dy * b + 0.5);
    }
}

static int find_curves(PageView view, PageCurves *curves)
{
    unsigned width = view.width, height = view.height;
    if (width < COLUMNS || height < ROWS)
        return 0;
    int threshold = paper_threshold(view);
    if (threshold < 80)
        return 0;
    int top[COLUMNS], bottom[COLUMNS];
    contours(view, threshold, top, bottom);

    int longest = 0;
    for (int i = 0; i < COLUMNS; ++i)
        if (bottom[i] - top[i] > longest)
            longest = bottom[i] - top[i];
    if (top[0] == 0 && bottom[0] == ROWS - 1 &&
        top[COLUMNS / 2] == 0 && bottom[COLUMNS / 2] == ROWS - 1 &&
        top[COLUMNS - 1] == 0 && bottom[COLUMNS - 1] == ROWS - 1)
        return 0;
    if (longest < ROWS / 2)
        return 0;
    int first = 0, last = -1;
    for (int i = 0, start = 0; i < COLUMNS; ++i) {
        if (bottom[i] - top[i] < longest * 4 / 5)
            start = i + 1;
        else if (i - start > last - first) {
            first = start;
            last = i;
        }
    }
    if (last - first < COLUMNS / 3)
        return 0;

    double *upper = curves->upper, *lower = curves->lower;
    double sy = (height - 1.0) / (ROWS - 1);
    double sx = (width - 1.0) / (COLUMNS - 1);
    double total_height = 0;
    for (int i = 0; i < COLUMNS; ++i) {
        upper[i] = smoothed(top, i, first, last) * sy;
        lower[i] = smoothed(bottom, i, first, last) * sy;
        if (i >= first && i <= last)
            total_height += lower[i] - upper[i];
    }

    /* Trace the lateral edges across curves lying inside the page. Keep their
     * nearest reliable position at the top and bottom where corners can curl. */
    enum { BORDER_SKIP = 10 };
    int left[COLUMNS], right[COLUMNS];
    int middle = (first + last) / 2;
    for (int i = BORDER_SKIP; i < COLUMNS - BORDER_SKIP; ++i) {
        double v = (double)i / (COLUMNS - 1);
        left[i] = side(view, threshold, upper, lower, v, middle, -1);
        right[i] = side(view, threshold, upper, lower, v, middle, 1);
        if (right[i] - left[i] < (last - first) * 3 / 4) {
            left[i] = -1;
            right[i] = -1;
        }
    }
    int start = BORDER_SKIP, end = COLUMNS - 1 - BORDER_SKIP;
    while (start <= end && left[start] < 0)
        ++start;
    while (end >= start && left[end] < 0)
        --end;
    if (end - start < COLUMNS / 2)
        return 0;
    for (int previous = start, next = start + 1; next <= end; ++next) {
        if (left[next] < 0)
            continue;
        if (next - previous > COLUMNS / 5)
            return 0;
        for (int j = previous + 1; j < next; ++j) {
            left[j] = left[previous] + (left[next] - left[previous]) * (j - previous) / (next - previous);
            right[j] = right[previous] + (right[next] - right[previous]) * (j - previous) / (next - previous);
        }
        previous = next;
    }
    double total_width = 0;
    for (int i = 0; i < COLUMNS; ++i) {
        curves->left[i] = smoothed(left, i, start, end);
        curves->right[i] = smoothed(right, i, start, end);
        total_width += curves->right[i] - curves->left[i];
    }
    curves->width = 1 + lround(total_width * sx / COLUMNS);
    curves->height = 1 + lround(total_height / (last - first + 1));
    return 1;
}

/* Find a gutter near the notch using the narrow ridge or shadow through the
 * page interior. Restrict the fit to lines ending near the detected notch. */
static double spine_offset(const uint8_t *source, unsigned width, unsigned seam,
                           double top, double bottom, unsigned radius)
{
    int step = (int)radius / 12 + 1;
    int flank = (int)radius / 8 + 2;
    double best = 0, offset = 0;
    for (int shift = -((int)radius / step) * step; shift <= (int)radius; shift += step) {
        double score = 0;
        for (int row = 2; row <= 14; ++row) {
            double v = row / 16.0;
            unsigned y = lround(top + v * (bottom - top));
            int x = lround(seam + (1 - v) * shift);
            const uint8_t *pixel = source + 3 * ((size_t)y * width + x);
            int contrast = abs(2 * (int)light(pixel) -
                               (int)light(pixel - 3 * flank) -
                               (int)light(pixel + 3 * flank));
            score += contrast < 24 ? contrast : 24;
        }
        score -= 25.0 * abs(shift) / radius;
        if (score > best) {
            best = score;
            offset = shift;
        }
    }
    return offset;
}

static void render_half(const uint8_t *source, unsigned width, unsigned height,
                        const PageCurves *curves, BookPage bounds, int right,
                        double v, double spine_x,
                        uint8_t *row, unsigned columns)
{
    double sx = (bounds.right - bounds.left - 1.0) / (COLUMNS - 1);
    double outer = spline(right ? curves->right : curves->left, v * (COLUMNS - 1));
    double outer_x = bounds.left + outer * sx;
    double xs[COLUMNS], ys[COLUMNS], arc[COLUMNS];
    arc[0] = 0;
    for (int i = 0; i < COLUMNS; ++i) {
        double t = (double)i / (COLUMNS - 1);
        double inner_weight = right ? 1 - t : t;
        xs[i] = outer_x + inner_weight * (spine_x - outer_x);
        double u = (xs[i] - bounds.left) / sx;
        /* Each side keeps its source height at the cut. The gutter only
         * shares an x coordinate between the two curves. */
        ys[i] = bounds.top + ruled_y(curves->upper, curves->lower, u, v);
        if (i)
            arc[i] = arc[i - 1] + hypot(xs[i] - xs[i - 1], ys[i] - ys[i - 1]);
    }
    for (unsigned x = 0, segment = 0; x < columns; ++x) {
        /* Pixel centers on either side of the cut avoid duplicating a gutter column. */
        double distance = arc[COLUMNS - 1] * (x + 0.5) / columns;
        while (segment < COLUMNS - 2 && arc[segment + 1] < distance)
            ++segment;
        double t = (distance - arc[segment]) / (arc[segment + 1] - arc[segment]);
        sample_rgb(source, width, height,
                   xs[segment] + t * (xs[segment + 1] - xs[segment]),
                   ys[segment] + t * (ys[segment + 1] - ys[segment]), row + 3 * x);
    }
}

int book_spread_dewarp(const uint8_t *source, unsigned width, unsigned height,
                       const BookPage bounds[2], BookSpread *spread)
{
    if (!source || !bounds || !spread || width > 20000 || height > 20000 ||
        bounds[0].right != bounds[1].left)
        return -1;

    PageCurves curves[2];
    for (unsigned i = 0; i < 2; ++i) {
        BookPage page = bounds[i];
        if (page.right > width || page.bottom > height ||
            page.left >= page.right || page.top >= page.bottom)
            return -1;
        PageView view = {
            source + 3 * ((size_t)page.top * width + page.left),
            page.right - page.left, page.bottom - page.top, width
        };
        if (!find_curves(view, &curves[i]))
            return 0;
    }

    unsigned seam = bounds[1].left;
    double top = (bounds[0].top + curves[0].upper[COLUMNS - 1] +
                  bounds[1].top + curves[1].upper[0]) / 2;
    double bottom = (bounds[0].top + curves[0].lower[COLUMNS - 1] +
                     bounds[1].top + curves[1].lower[0]) / 2;
    unsigned radius = (unsigned)fmin(seam - bounds[0].left, bounds[1].right - seam) / 12;
    double offset = spine_offset(source, width, seam, top, bottom, radius);
    unsigned left = curves[0].width, columns = left + curves[1].width;
    unsigned rows = (curves[0].height + curves[1].height) / 2;
    uint8_t *result = malloc((size_t)columns * rows * 3);
    if (!result)
        return -1;
    for (unsigned y = 0; y < rows; ++y) {
        double v = (double)y / (rows - 1);
        double spine_x = seam - 0.5 + (1 - v) * offset;
        uint8_t *row = result + 3 * (size_t)y * columns;
        render_half(source, width, height, &curves[0], bounds[0], 0,
                    v, spine_x, row, left);
        render_half(source, width, height, &curves[1], bounds[1], 1,
                    v, spine_x, row + 3 * left, columns - left);
    }
    *spread = (BookSpread){result, columns, rows, left};
    return 1;
}
