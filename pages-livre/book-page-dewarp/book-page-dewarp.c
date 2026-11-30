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
    double intercept, slope;
    int nested;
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

typedef struct {
    BookPoint point;
    void *context;
    BookPage bounds;
    unsigned side;
} Observations;

static void emit_point(Observations observations, BookEdge edge, double x, double y, int retained)
{
    if (observations.point)
        observations.point(observations.context, observations.side, edge,
                           observations.bounds.left + x, observations.bounds.top + y, retained);
}

static int fit_outer_edge(PageCurves *curves, const int edge[COLUMNS], int start, int end,
                          int used[COLUMNS])
{
    for (int pass = 0; pass < 2; ++pass) {
        double sx = 0, sy = 0, syy = 0, sxy = 0;
        unsigned points = 0;
        int included[COLUMNS] = {0};
        for (int i = start; i <= end; ++i) {
            double x = edge[i];
            double y = ruled_y(curves->upper, curves->lower, x, (double)i / (COLUMNS - 1));
            if (pass && fabs(x - curves->intercept - curves->slope * y) > 2.5)
                continue;
            sx += x;
            sy += y;
            syy += y * y;
            sxy += x * y;
            ++points;
            included[i] = 1;
        }
        double variance = points * syy - sy * sy;
        if (points < 2 || variance <= 0)
            return pass != 0;
        for (int i = start; i <= end; ++i)
            used[i] = included[i];
        curves->slope = (points * sxy - sx * sy) / variance;
        curves->intercept = (sx - curves->slope * sy) / points;
    }
    return 1;
}


/* Page edges between light sheets appear as a narrow dark rule with paper
 * on both sides. Score a line across the page height, not isolated marks. */
enum { EDGE_ROWS = 48, EDGE_DEPTH = 48, EDGE_BANDS = 4 };

static int edge_shadow(PageView view, int x, unsigned y, int flank, int threshold)
{
    if (x < flank || x + flank >= (int)view.width)
        return 0;
    const uint8_t *row = view.pixels + 3 * (size_t)y * view.stride;
    int left = light(row + 3 * (x - flank));
    int right = light(row + 3 * (x + flank));
    if (left < threshold || right < threshold)
        return 0;
    int middle = light(row + 3 * x);
    int contrast = (left < right ? left : right) - middle;
    return contrast > 0 ? contrast : 0;
}

static double find_inner_edge(PageView view, PageCurves *curves, int right, int threshold,
                              Observations observations)
{
    double sx = (view.width - 1.0) / (COLUMNS - 1);
    int direction = right ? -1 : 1;
    double step = sx / 2;
    int flank = (int)fmax(3, sx * 0.9);
    double rows[EDGE_ROWS];
    int shadows[EDGE_ROWS][EDGE_DEPTH];
    int shadow_x[EDGE_ROWS][EDGE_DEPTH];
    double outer = fmin(COLUMNS - 1, fmax(0, curves->intercept));
    for (int i = 0; i < EDGE_ROWS; ++i) {
        double v = (0.07 + 0.86 * i / (EDGE_ROWS - 1));
        rows[i] = ruled_y(curves->upper, curves->lower, outer + direction * 8, v);
        unsigned y = lround(rows[i]);
        double edge = sx * (curves->intercept + curves->slope * y);
        for (int j = 0; j < EDGE_DEPTH; ++j) {
            int center = lround(edge + direction * step * j);
            int peak = 0;
            int position = center;
            int radius = (int)fmax(1, step / 2);
            for (int x = center - radius; x <= center + radius; ++x) {
                int contrast = edge_shadow(view, x, y, flank, threshold);
                if (contrast > peak) {
                    peak = contrast;
                    position = x;
                }
            }
            shadows[i][j] = peak;
            shadow_x[i][j] = position;
        }
    }

    double best = 0, best_depth = 0;
    int best_top = 0, best_bottom = 0;
    for (int a = 4; a < EDGE_DEPTH - 3; ++a) {
        for (int b = 4; b < EDGE_DEPTH - 3; ++b) {
            int votes[EDGE_BANDS] = {0};
            double score = 0;
            for (int i = 0; i < EDGE_ROWS; ++i) {
                int j = (a * (EDGE_ROWS - 1 - i) + b * i + EDGE_ROWS / 2) / (EDGE_ROWS - 1);
                int contrast = 0;
                for (int d = -2; d <= 2; ++d) {
                    int strength = shadows[i][j + d] - 3 * abs(d);
                    if (strength > contrast)
                        contrast = strength;
                }
                votes[i / (EDGE_ROWS / EDGE_BANDS)] += contrast >= 8;
                score += fmin(contrast, 32);
            }
            int covered = 0;
            for (int band = 0; band < EDGE_BANDS; ++band)
                covered += votes[band] >= EDGE_ROWS / EDGE_BANDS / 2;
            double depth = (a + b) / 2.0;
            /* A slight preference for interior lines with comparable evidence. */
            score += 2 * depth;
            if (covered == EDGE_BANDS && score > best) {
                best = score;
                best_top = a;
                best_bottom = b;
                best_depth = depth;
            }
        }
    }
    if (best == 0)
        return 0;

    /* Refit the detected peaks rather than keeping the coarse search grid. */
    double sum_x = 0, sum_y = 0, sum_yy = 0, sum_xy = 0;
    int peaks[EDGE_ROWS];
    unsigned points = 0;
    for (int i = 0; i < EDGE_ROWS; ++i) {
        int j = (best_top * (EDGE_ROWS - 1 - i) + best_bottom * i +
                 EDGE_ROWS / 2) / (EDGE_ROWS - 1);
        int peak = j, score = 0;
        for (int d = -2; d <= 2; ++d) {
            int strength = shadows[i][j + d] - 3 * abs(d);
            if (strength > score) {
                score = strength;
                peak = j + d;
            }
        }
        peaks[i] = score >= 8 ? peak : -1;
        if (score < 8)
            continue;
        double y = rows[i], x = direction * peak / 2.0;
        sum_x += x;
        sum_y += y;
        sum_xy += x * y;
        sum_yy += y * y;
        ++points;
    }
    double variance = points * sum_yy - sum_y * sum_y;
    if (points < 2 || variance <= 0)
        return 0;
    if (observations.point) {
        for (int i = 0; i < EDGE_ROWS; ++i) {
            double y = lround(rows[i]);
            if (peaks[i] >= 0)
                emit_point(observations, BOOK_EDGE_OUTER, shadow_x[i][peaks[i]], y, 1);
            int other = -1, strength = 0;
            for (int j = 0; j < EDGE_DEPTH; ++j) {
                if ((peaks[i] < 0 || abs(j - peaks[i]) > 2) &&
                    shadows[i][j] >= 8 && shadows[i][j] > strength) {
                    other = j;
                    strength = shadows[i][j];
                }
            }
            if (other >= 0)
                emit_point(observations, BOOK_EDGE_OUTER, shadow_x[i][other], y, 0);
        }
    }
    double slope = (points * sum_xy - sum_x * sum_y) / variance;
    const double trim = 0.85;
    curves->intercept += (sum_x - slope * sum_y) / points + direction * trim;
    curves->slope += slope;
    return best_depth * step + trim * sx;
}
static int find_curves(PageView view, PageCurves *curves, int outer_is_right,
                       int use_arc, Observations observations)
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

    if (observations.point && !use_arc) {
        for (int i = 0; i < COLUMNS; ++i) {
            unsigned x = i * (width - 1) / (COLUMNS - 1);
            int retained = i >= first && i <= last;
            if (top[i] >= 0)
                emit_point(observations, BOOK_EDGE_TOP, x, top[i] * (height - 1) / (ROWS - 1), retained);
            if (bottom[i] >= 0)
                emit_point(observations, BOOK_EDGE_BOTTOM, x, bottom[i] * (height - 1) / (ROWS - 1), retained);
        }
    }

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
    int left[COLUMNS], right[COLUMNS], detected[COLUMNS], eligible[COLUMNS];
    int middle = (first + last) / 2;
    for (int i = BORDER_SKIP; i < COLUMNS - BORDER_SKIP; ++i) {
        double v = (double)i / (COLUMNS - 1);
        left[i] = side(view, threshold, upper, lower, v, middle, -1);
        right[i] = side(view, threshold, upper, lower, v, middle, 1);
        detected[i] = outer_is_right ? right[i] : left[i];
        eligible[i] = right[i] - left[i] >= (last - first) * 3 / 4;
        if (!eligible[i]) {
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
        total_width += smoothed(right, i, start, end) - smoothed(left, i, start, end);
    }
    int used[COLUMNS] = {0};
    if (!fit_outer_edge(curves, outer_is_right ? right : left, start, end, used))
        return 0;
    double inset = find_inner_edge(view, curves, outer_is_right, threshold, observations);
    curves->nested = inset > 0;
    if (observations.point) {
        for (int i = BORDER_SKIP; i < COLUMNS - BORDER_SKIP; ++i) {
            double x = detected[i];
            double y = ruled_y(upper, lower, x, (double)i / (COLUMNS - 1));
            emit_point(observations, BOOK_EDGE_OUTER, floor(x * sx), lround(y),
                       !curves->nested && used[i] && eligible[i]);
        }
    }
    curves->width = 1 + lround(total_width * sx / COLUMNS - inset);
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


typedef struct {
    double value, slope;
    int valid;
} EdgeAnchor;

typedef struct {
    EdgeAnchor outer[2], inner[2];
} PageAnchors;


/* The lower notch provides the bottom of the fold. Near the top, follow the
 * narrow gutter instead of letting the broad shadow through the book vote. */
static double refine_spine_top(const uint8_t *source, unsigned width, double seam,
                               double top, double bottom, double rough, unsigned radius)
{
    int search = radius / 3;
    double best = 0, refined = rough;
    for (int shift = -search; shift <= search; shift += 2) {
        double dark = 0;
        unsigned dark_rows = 0;
        for (int i = 1; i <= 18; ++i) {
            double v = i / 100.0;
            unsigned y = lround(top + (bottom - top) * v);
            unsigned x = lround(seam + (rough + shift) * (1 - v));
            const uint8_t *center = source + 3 * ((size_t)y * width + x);
            int left = light(center - 24), right = light(center + 24);
            int level = light(center);
            int shadow = (left < right ? left : right) - level;
            if (shadow >= 3) {
                dark += fmin(20, shadow);
                ++dark_rows;
            }
        }
        double score = dark_rows >= 10 ? dark : 0;
        score -= 0.45 * abs(shift);
        if (score > best) {
            best = score;
            refined = rough + shift;
        }
    }
    return best >= 140 ? refined : rough;
}

static double find_gutter_start(const uint8_t *source, unsigned width, unsigned height,
                                double seam, double top, double bottom, double offset)
{
    int start = (int)fmax(0, top - height / 45.0);
    int end = (int)fmin(height - 1, top + height / 80.0);
    unsigned run = 0;
    for (int y = start; y <= end; ++y) {
        double v = (y - top) / (bottom - top);
        unsigned x = lround(seam + offset * (1 - v));
        const uint8_t *row = source + 3 * (size_t)y * width;
        int strong = 0;
        for (int d = -4; d <= 4; ++d) {
            const uint8_t *pixel = row + 3 * ((int)x + d);
            int left = light(pixel - 24), right = light(pixel + 24);
            int contrast = (left < right ? left : right) - (int)light(pixel);
            strong |= contrast >= 15 && left >= 112 && right >= 112;
        }
        run = strong ? run + 1 : 0;
        if (run == 12)
            return y - 11;
    }
    return -1;
}
static int row_light(PageView view, unsigned x, unsigned y)
{
    return light(view.pixels + 3 * ((size_t)y * view.stride + x));
}

/* Refine the broad luminance mask with the actual transition into the paper. */
static int paper_transition(PageView view, unsigned x, double estimate, int bottom,
                            unsigned radius, int inner)
{
    enum { HALF = 5 };
    int center = lround(estimate);
    int begin = center - (int)radius;
    int end = center + (int)radius;
    if (begin < HALF)
        begin = HALF;
    if (end >= (int)view.height - HALF)
        end = (int)view.height - HALF - 1;
    double best = 0;
    int position = -1;
    for (int y = begin; y <= end; ++y) {
        int before = 0, after = 0;
        for (int d = 1; d <= HALF; ++d) {
            before += row_light(view, x, y - d);
            after += row_light(view, x, y + d);
        }
        if (inner && !bottom && after < HALF * 170)
            continue;
        int contrast = bottom ? before - after : after - before;
        double score = contrast - 0.12 * abs(y - center);
        if (contrast >= 80 && score > best && (bottom ? before : after) >= 5 * 115) {
            best = score;
            position = y;
        }
    }
    return position;
}

static EdgeAnchor refine_anchor(PageView view, const double edge[COLUMNS],
                                double corner, int inward, int bottom, int outer, double gutter_top)
{
    double unit = (view.width - 1.0) / (COLUMNS - 1);
    double estimate = spline(edge, corner / unit);
    unsigned radius = (unsigned)fmax(10, view.height / 32);
    double sum_x = 0, sum_y = 0, sum_xy = 0, sum_xx = 0;
    unsigned points = 0;
    for (int i = 1; i <= 7; ++i) {
        double x = corner + inward * unit * (i + 0.5) / (outer ? 1 : 3);
        if (x < 0 || x > view.width - 1)
            continue;
        double expected = gutter_top >= 0 ? gutter_top : spline(edge, x / unit);
        unsigned window = gutter_top >= 0 ? 20 : radius;
        int y = paper_transition(view, lround(x), expected, bottom, window, !outer && gutter_top < 0);
        if (y < 0)
            continue;
        x -= corner;
        sum_x += x;
        sum_y += y;
        sum_xy += x * y;
        sum_xx += x * x;
        ++points;
    }
    double variance = points * sum_xx - sum_x * sum_x;
    if (points < 4 || variance <= 0)
        return (EdgeAnchor){0};
    double slope = (points * sum_xy - sum_x * sum_y) / variance;
    double value = (sum_y - slope * sum_x) / points;
    if (fabs(slope) > 1 || fabs(value - estimate) > 1.15 * radius)
        return (EdgeAnchor){0};
    return (EdgeAnchor){value, slope, 1};
}


/* Continue the same side shadow from the middle of a nested sheet. Near
 * the top it can become a paper-to-background transition. */
static double follow_leaf_end(PageView view, const PageCurves *curves, int inward,
                              double estimate, int bottom, unsigned extra_top)
{
    if (!curves->nested)
        return -HUGE_VAL;
    double unit = (view.width - 1.0) / (COLUMNS - 1);
    int step = (int)fmax(1, view.height / 600);
    int flank = (int)fmax(3, unit);
    int range = (int)ceil(2.5 * unit);
    int direction = bottom ? 1 : -1;
    int first = view.height / 2;
    int last = (int)fmin(view.height - 1, fmax(-(double)extra_top,
                           estimate + direction * (view.height / 18.0)));
    PageView extended = view;
    extended.pixels -= 3 * (size_t)extra_top * view.stride;
    extended.height += extra_top;
    double displacement = 0;
    int latest = first, strong_shadow = 0;
    unsigned present = 0, absent = 0;
    for (int y = first; direction * (last - y) >= 0; y += direction * step) {
        double predicted = unit * (curves->intercept + curves->slope * y - inward * 0.85);
        int center = lround(predicted + displacement);
        int radius = (int)fmax(3, !present ? range : unit * 0.65);
        int peak = 0, best = 0, position = center;
        for (int x = center - radius; x <= center + radius; ++x) {
            if (x < flank || x + flank >= (int)view.width)
                continue;
            unsigned sample_y = y + (int)extra_top;
            int strength = edge_shadow(extended, x, sample_y, flank, 105);
            if (!bottom && y < estimate + view.height / 15.0) {
                int inside = row_light(extended, x + inward * flank, sample_y);
                int outside = row_light(extended, x - inward * flank, sample_y);
                if (inside >= 115 && outside < 105)
                    strength = (int)fmax(strength, inside - outside);
            }
            int score = strength - abs(x - center);
            if (fabs(x - predicted) <= range && score > best) {
                best = score;
                peak = strength;
                position = x;
            }
        }
        if (abs(y - first) < (int)view.height / 8 && peak > strong_shadow)
            strong_shadow = peak;
        int minimum = (int)fmax(9, 0.36 * strong_shadow);
        if (peak >= minimum) {
            latest = y;
            ++present;
            absent = 0;
            displacement = position - predicted;
        } else if (++absent * step > view.height / 42 && present) {
            break;
        }
    }
    if (present * step < view.height / 5 || !present ||
        fabs(estimate - latest) > view.height / 10.0)
        return -HUGE_VAL;
    return latest;
}

static EdgeAnchor refine_nested_end(PageView view, const PageCurves *curves, int inward,
                                     double corner, const double edge[COLUMNS], int bottom,
                                     unsigned available_above)
{
    double unit = (view.width - 1.0) / (COLUMNS - 1);
    double estimate = spline(edge, corner / unit);
    unsigned extra_top = bottom ? 0 : (unsigned)fmin(available_above, view.height / 18);
    double endpoint = follow_leaf_end(view, curves, inward, estimate, bottom, extra_top);
    if (!isfinite(endpoint) || fabs(endpoint - estimate) < view.height / 100.0)
        return (EdgeAnchor){0};
    double near_x = corner + inward * view.width / 5.0;
    double near_y = spline(edge, near_x / unit);
    return (EdgeAnchor){endpoint, (near_y - endpoint) / (near_x - corner), 1};
}

static double smooth_weight(double x)
{
    x = fmax(0, fmin(1, x));
    return x * x * (3 - 2 * x);
}

static double anchored_y(const PageCurves *curves, const PageAnchors *anchors,
                         double u, double v, double from_outer,
                         double outer_x, double inner_x, double unit)
{
    double y[2];
    for (unsigned i = 0; i < 2; ++i) {
        const double *edge = i ? curves->lower : curves->upper;
        y[i] = spline(edge, u);
        if (anchors->outer[i].valid) {
            double blend = smooth_weight(1 - from_outer / 0.20);
            double target = anchors->outer[i].value + (u * unit - outer_x) * anchors->outer[i].slope;
            y[i] += blend * (target - y[i]);
        }
        if (anchors->inner[i].valid) {
            double blend = smooth_weight(1 - (1 - from_outer) / 0.10);
            double adjustment = anchors->inner[i].value - spline(edge, inner_x / unit);
            y[i] += blend * adjustment;
        }
    }
    return (1 - v) * y[0] + v * y[1];
}
static double outer_column(const PageCurves *curves, const PageAnchors *anchors,
                            double unit, double spine_x, double v)
{
    /* Intersect the lateral line x(y) with this height of the page. */
    double outer = curves->intercept +
                   curves->slope * ruled_y(curves->upper, curves->lower, COLUMNS / 2, v);
    for (unsigned i = 0; i < 12; ++i)
        outer = curves->intercept + curves->slope *
                anchored_y(curves, anchors, outer, v, 0, outer * unit, spine_x, unit);
    return outer;
}

typedef struct {
    double side_y, spine_y, amplitude, reach, order;
} SingleArc;

/* Curvature has one sign until reach, then the arc stays straight.
 * Subtracting the chord makes the shape zero at both anchors. */
static double arc_shape(double t, double reach, double order)
{
    double remaining = fmax(0, 1 - t / reach);
    return (1 - pow(remaining, order)) - t;
}

typedef struct {
    int y;
    double strength;
} ArcEdge;

/* Look for the dark line or the light transition into the same leaf.
 * Keep the search close to its previously detected contour. */
static ArcEdge arc_edge(PageView view, int x, double estimate, int bottom, ArcEdge *other)
{
    int direction = bottom ? -1 : 1;
    int radius = (int)fmax(5, view.height / 85.0);
    int depth = (int)fmax(2, view.height / 540.0);
    if (x < 1 || x >= (int)view.width - 1)
        return (ArcEdge){0};
    int first = (int)fmax(5 * depth, ceil(estimate - radius));
    int last = (int)fmin(view.height - 1 - 5 * depth, floor(estimate + radius));
    ArcEdge peak = {0}, adjacent = {0};
    for (int y = bottom ? last : first; y >= first && y <= last; y += direction) {
        int inside = 0, outside = 0, center = 0;
        for (int offset = -1; offset <= 1; ++offset) {
            inside += row_light(view, x + offset, y + direction * depth);
            outside += row_light(view, x + offset, y - direction * depth);
            center += row_light(view, x + offset, y);
        }
        if (inside < 3 * 115)
            continue;
        /* On a stack, several dark lines precede the topmost sheet.
         * Its paper stays light beyond the transition. */
        int paper = 255;
        for (int distance = 2; distance <= 5; ++distance) {
            int sample = row_light(view, x, y + direction * distance * depth);
            if (sample < paper)
                paper = sample;
        }
        if (paper < 115 || paper < inside / 3 - 38)
            continue;
        double transition = (inside - outside) / 3.0;
        double shadow = (fmin(inside, outside) - center) / 3.0;
        double score = fmax(transition - fmax(0, center - outside) / 6.0, 1.4 * shadow) -
                       0.75 * fabs(y - estimate);
        if (score > peak.strength)
            peak = (ArcEdge){y, score};
        /* Favor the last credible transition into the page when multiple
         * sheets give parallel marks inside the search band. */
        if (score >= 25 && (!adjacent.strength ||
            direction * (y - adjacent.y) > depth || score > adjacent.strength))
            adjacent = (ArcEdge){y, score};
    }
    if (direction * (adjacent.y - peak.y) > depth &&
        adjacent.strength >= 0.42 * peak.strength) {
        *other = peak;
        return adjacent;
    }
    if (abs(adjacent.y - peak.y) > depth)
        *other = adjacent;
    return peak;
}


typedef struct {
    double chord;
    ArcEdge candidates[2];
    int usable[2];
} ArcSample;

static int nearest_edge(const ArcSample *sample, double y, double tolerance)
{
    int best = -1;
    for (int j = 0; j < 2; ++j) {
        double distance = fabs(sample->candidates[j].y - y);
        if (sample->usable[j] && distance <= tolerance) {
            tolerance = distance;
            best = j;
        }
    }
    return best;
}

static int arc_neighbor(const ArcSample *sample, int y, double tolerance)
{
    for (unsigned j = 0; j < 2; ++j)
        if (sample->candidates[j].strength >= 14 &&
            abs(sample->candidates[j].y - y) <= tolerance)
            return 1;
    return 0;
}

static double consensus_score(const ArcSample samples[COLUMNS], const double shape[COLUMNS],
                              double amplitude, double tolerance)
{
    enum { BANDS = 8 };
    double support[BANDS] = {0};
    for (unsigned i = 1; i + 1 < COLUMNS; ++i) {
        double y = samples[i].chord + shape[i] * amplitude;
        int choice = nearest_edge(&samples[i], y, tolerance);
        if (choice >= 0) {
            double residual = (samples[i].candidates[choice].y - y) / tolerance;
            support[i * BANDS / COLUMNS] += 1 - 0.5 * residual * residual;
        }
    }
    double score = 0;
    unsigned covered = 0;
    for (unsigned band = 0; band < BANDS; ++band) {
        covered += support[band] >= 2.5;
        score += sqrt(support[band]);
    }
    return covered >= BANDS / 2 ? score : 0;
}

static int compare_residuals(const void *a, const void *b)
{
    double left = *(const double *)a, right = *(const double *)b;
    return (left > right) - (left < right);
}

/* Find a single arc supported across the page, then fit it again using
 * only observations near that consensus. */
static void robust_arc(const ArcSample samples[COLUMNS], double tolerance, SingleArc *arc,
                       int selected[COLUMNS])
{
    double best = 0;
    SingleArc match = *arc;
    const double orders[] = {1.25, 1.5, 2, 3, 4, 6};
    for (unsigned k = 5; k <= 17; ++k) {
        double reach = k / 20.0;
        for (unsigned order = 0; order < sizeof orders / sizeof orders[0]; ++order) {
            double shape[COLUMNS];
            for (unsigned i = 0; i < COLUMNS; ++i)
                shape[i] = arc_shape((double)i / (COLUMNS - 1), reach, orders[order]);
            for (unsigned i = 10; i < COLUMNS - 10; i += 4) {
                for (unsigned j = 0; j < 2; ++j) {
                    if (!samples[i].usable[j])
                        continue;
                    double amplitude = (samples[i].candidates[j].y - samples[i].chord) / shape[i];
                    double score = consensus_score(samples, shape, amplitude, tolerance);
                    if (score > best) {
                        best = score;
                        match.amplitude = amplitude;
                        match.reach = reach;
                        match.order = orders[order];
                    }
                }
            }
        }
    }
    if (best == 0)
        return;

    double shape[COLUMNS], distances[COLUMNS];
    unsigned count = 0;
    for (unsigned i = 1; i + 1 < COLUMNS; ++i) {
        shape[i] = arc_shape((double)i / (COLUMNS - 1), match.reach, match.order);
        double y = samples[i].chord + match.amplitude * shape[i];
        int choice = nearest_edge(&samples[i], y, tolerance);
        if (choice >= 0)
            distances[count++] = fabs(samples[i].candidates[choice].y - y);
    }
    qsort(distances, count, sizeof *distances, compare_residuals);
    double limit = fmin(tolerance, fmax(0.55 * tolerance, 3 * distances[count / 2]));
    double sy = 0, ss = 0;
    for (unsigned i = 1; i + 1 < COLUMNS; ++i) {
        double y = samples[i].chord + match.amplitude * shape[i];
        int choice = nearest_edge(&samples[i], y, limit);
        selected[i] = choice;
        if (choice < 0)
            continue;
        ArcEdge edge = samples[i].candidates[choice];
        double weight = fmin(4, edge.strength / 18);
        sy += weight * shape[i] * (edge.y - samples[i].chord);
        ss += weight * shape[i] * shape[i];
    }
    if (ss > 0)
        match.amplitude = sy / ss;
    *arc = match;
}
static SingleArc fit_single_arc(const PageCurves *curves, const PageAnchors *anchors,
                                PageView view,
                                BookPage bounds, double spine_x, double v, Observations observations)
{
    double unit = (bounds.right - bounds.left - 1.0) / (COLUMNS - 1);
    double inner = spine_x - bounds.left;
    double outer = outer_column(curves, anchors, unit, inner, v);
    double outer_x = outer * unit;
    double inner_y = anchored_y(curves, anchors, inner / unit, v, 1, outer_x, inner, unit);
    double outer_y = anchored_y(curves, anchors, outer, v, 0, outer_x, inner, unit);
    SingleArc arc = {outer_y, inner_y, 0, 1, 2};
    double best = HUGE_VAL;
    double observed[COLUMNS], weights[COLUMNS];
    ArcSample samples[COLUMNS] = {0};
    int selected[COLUMNS];
    for (unsigned i = 0; i < COLUMNS; ++i) {
        double t = (double)i / (COLUMNS - 1);
        double x = inner + (outer_x - inner) * t;
        double y = anchored_y(curves, anchors, x / unit, v, 1 - t, outer_x, inner, unit);
        samples[i].candidates[0] = arc_edge(view, lround(x), y, v != 0, &samples[i].candidates[1]);
        samples[i].chord = inner_y + t * (outer_y - inner_y);
        observed[i] = y - samples[i].chord;
        weights[i] = 1;
        selected[i] = -1;
    }
    for (unsigned i = 1; i + 1 < COLUMNS; ++i) {
        ArcEdge left = samples[i - 1].candidates[0];
        ArcEdge edge = samples[i].candidates[0], right = samples[i + 1].candidates[0];
        /* Isolated strokes should not pull the fit away from the contour. */
        int accepted = left.strength >= 14 && edge.strength >= 14 && right.strength >= 14 &&
                       fabs(edge.y - (left.y + right.y) / 2.0) <= fmax(3, view.height / 320.0);
        for (unsigned j = 0; j < 2; ++j) {
            ArcEdge candidate = samples[i].candidates[j];
            double step = fmax(4, view.height / 200.0);
            samples[i].usable[j] = candidate.strength >= 14 &&
                arc_neighbor(&samples[i - 1], candidate.y, step) &&
                arc_neighbor(&samples[i + 1], candidate.y, step);
        }
        if (!accepted)
            continue;
        double confidence = fmin(4, fmin(left.strength, fmin(edge.strength, right.strength)) / 18);
        double residual = edge.y - samples[i].chord;
        observed[i] = (observed[i] + confidence * residual) / (1 + confidence);
        weights[i] += confidence;
        selected[i] = 0;
    }
    for (unsigned k = 5; k <= 17; ++k) {
        double reach = k / 20.0;
        const double orders[] = {1.25, 1.5, 2, 3, 4, 6};
        for (unsigned o = 0; o < sizeof orders / sizeof orders[0]; ++o) {
            double sy = 0, ss = 0, error = 0;
            for (unsigned i = 1; i < COLUMNS - 1; ++i) {
                double t = (double)i / (COLUMNS - 1);
                double s = arc_shape(t, reach, orders[o]);
                sy += weights[i] * s * observed[i];
                ss += weights[i] * s * s;
            }
            double amplitude = sy / ss;
            for (unsigned i = 1; i < COLUMNS - 1; ++i) {
                double t = (double)i / (COLUMNS - 1);
                double residual = observed[i] - amplitude * arc_shape(t, reach, orders[o]);
                error += weights[i] * residual * residual;
            }
            if (error < best) {
                best = error;
                arc.amplitude = amplitude;
                arc.reach = reach;
                arc.order = orders[o];
            }
        }
    }
    robust_arc(samples, fmax(4, view.height / 330.0), &arc, selected);
    if (observations.point) {
        BookEdge border = v == 0 ? BOOK_EDGE_TOP : BOOK_EDGE_BOTTOM;
        for (unsigned i = 1; i + 1 < COLUMNS; ++i) {
            double t = (double)i / (COLUMNS - 1);
            int x = lround(inner + (outer_x - inner) * t);
            for (int j = 0; j < 2; ++j) {
                ArcEdge edge = samples[i].candidates[j];
                if (edge.strength >= 14)
                    emit_point(observations, border, x, edge.y, j == selected[i]);
            }
        }
    }
    return arc;
}

static double single_arc_y(const SingleArc *arc, double t)
{
    return arc->spine_y + t * (arc->side_y - arc->spine_y) +
           arc->amplitude * arc_shape(t, arc->reach, arc->order);
}
static void render_half(const uint8_t *source, unsigned width, unsigned height,
                        const PageCurves *curves, const PageAnchors *anchors, BookPage bounds, int right,
                        double v, double spine_x, const SingleArc *arcs,
                        uint8_t *row, unsigned columns, BookTrace trace, void *context, unsigned level)
{
    double sx = (bounds.right - bounds.left - 1.0) / (COLUMNS - 1);
    double outer = outer_column(curves, anchors, sx, spine_x - bounds.left, v);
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
        double y = arcs ? (1 - v) * single_arc_y(&arcs[0], 1 - inner_weight) +
                            v * single_arc_y(&arcs[1], 1 - inner_weight)
                        : anchored_y(curves, anchors, u, v, inner_weight,
                                     outer * sx, spine_x - bounds.left, sx);
        ys[i] = bounds.top + y;
        if (i)
            arc[i] = arc[i - 1] + hypot(xs[i] - xs[i - 1], ys[i] - ys[i - 1]);
    }
    if (trace)
        trace(context, (unsigned)right, level, xs, ys, COLUMNS);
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
                       const BookPage bounds[2], BookSpread *spread, unsigned arc_sides,
                       BookTrace trace, BookPoint point, void *context)
{
    if (!source || !bounds || !spread || width > 20000 || height > 20000 ||
        bounds[0].right != bounds[1].left)
        return -1;

    PageCurves curves[2] = {0};
    PageView views[2];
    for (unsigned i = 0; i < 2; ++i) {
        BookPage page = bounds[i];
        if (page.right > width || page.bottom > height ||
            page.left >= page.right || page.top >= page.bottom)
            return -1;
        views[i] = (PageView){
            source + 3 * ((size_t)page.top * width + page.left),
            page.right - page.left, page.bottom - page.top, width
        };
        int use_arc = (arc_sides & (BOOK_ARC_LEFT << i)) != 0;
        if (!find_curves(views[i], &curves[i], i == 1, use_arc,
                         (Observations){point, context, page, i}))
            return 0;
    }

    unsigned seam = bounds[1].left;
    double top = (bounds[0].top + curves[0].upper[COLUMNS - 1] +
                  bounds[1].top + curves[1].upper[0]) / 2;
    double bottom = (bounds[0].top + curves[0].lower[COLUMNS - 1] +
                     bounds[1].top + curves[1].lower[0]) / 2;
    unsigned radius = (unsigned)fmin(seam - bounds[0].left, bounds[1].right - seam) / 12;
    double offset = spine_offset(source, width, seam, top, bottom, radius);
    offset = refine_spine_top(source, width, seam - 0.5, top, bottom, offset, radius);
    double gutter_start = find_gutter_start(source, width, height, seam - 0.5, top, bottom, offset);
    PageAnchors anchors[2] = {0};
    for (unsigned i = 0; i < 2; ++i) {
        double unit = (views[i].width - 1.0) / (COLUMNS - 1);
        for (unsigned end = 0; end < 2; ++end) {
            const double *edge = end ? curves[i].lower : curves[i].upper;
            double y = spline(edge, i ? COLUMNS - 1 : 0);
            double x = unit * (curves[i].intercept + curves[i].slope * y);
            anchors[i].outer[end] = refine_anchor(views[i], edge, x, i ? -1 : 1, end, 1, -1);
            EdgeAnchor nested = refine_nested_end(views[i], &curves[i], i ? -1 : 1, x, edge, end, bounds[i].top);
            EdgeAnchor corner = anchors[i].outer[end];
            if (nested.valid && (end || !corner.valid || nested.value < corner.value ||
                                 nested.value - corner.value > views[i].height / 60.0))
                anchors[i].outer[end] = nested;
            double fold = seam - 0.5 + (end ? 0 : offset) - bounds[i].left;
            anchors[i].inner[end] = refine_anchor(views[i], edge, fold, i ? 1 : -1, end, 0, end || gutter_start < 0 ? -1 : gutter_start - bounds[i].top);
        }
    }
    SingleArc arcs[2][2];
    const SingleArc *selected[2] = {NULL, NULL};
    for (unsigned side = 0; side < 2; ++side) {
        if (arc_sides & (BOOK_ARC_LEFT << side)) {
            Observations observations = {point, context, bounds[side], side};
            arcs[side][0] = fit_single_arc(&curves[side], &anchors[side], views[side], bounds[side],
                                           seam - 0.5 + offset, 0, observations);
            arcs[side][1] = fit_single_arc(&curves[side], &anchors[side], views[side], bounds[side],
                                           seam - 0.5, 1, observations);
            selected[side] = arcs[side];
        }
    }
    unsigned left = curves[0].width, columns = left + curves[1].width;
    unsigned rows = (curves[0].height + curves[1].height) / 2;
    uint8_t *result = malloc((size_t)columns * rows * 3);
    if (!result)
        return -1;
    for (unsigned y = 0; y < rows; ++y) {
        double v = (double)y / (rows - 1);
        double spine_x = seam - 0.5 + (1 - v) * offset;
        uint8_t *row = result + 3 * (size_t)y * columns;
        unsigned level = lround(v * BOOK_TRACE_STEPS);
        BookTrace trace_row = y == (unsigned)lround((rows - 1) * level / (double)BOOK_TRACE_STEPS) ? trace : NULL;
        render_half(source, width, height, &curves[0], &anchors[0], bounds[0], 0,
                    v, spine_x, selected[0], row, left, trace_row, context, level);
        render_half(source, width, height, &curves[1], &anchors[1], bounds[1], 1,
                    v, spine_x, selected[1], row + 3 * left, columns - left, trace_row, context, level);
    }
    *spread = (BookSpread){result, columns, rows, left};
    return 1;
}
