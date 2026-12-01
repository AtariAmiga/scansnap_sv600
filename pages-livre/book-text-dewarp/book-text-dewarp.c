#include "book-text-dewarp.h"
#include "book-header-dewarp/book-header-dewarp.h"

#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

enum { STRIPES = 16, MAX_LINES = 160 };

typedef struct {
    double y[STRIPES];
    double target;
    unsigned first, last, support;
    int rule;
} Baseline;

static int is_ink(const uint8_t *rgb)
{
    return 77u * rgb[0] + 150u * rgb[1] + 29u * rgb[2] < 105u * 256;
}

/* Vote with glyph bottoms rather than with horizontal edges. Long connected
 * marks such as table rules and large drawing strokes fail the size bounds. */
static void glyph_votes(const uint8_t *source, unsigned width, unsigned height,
                        uint8_t *mask, unsigned *queue, unsigned *votes, uint8_t *excluded)
{
    size_t size = (size_t)width * height;
    for (size_t i = 0; i < size; ++i)
        mask[i] = is_ink(source + 3 * i);

    unsigned minimum = height / 420;
    unsigned maximum = height / 47;
    for (size_t i = 0; i < size; ++i) {
        if (!mask[i])
            continue;
        unsigned head = 0, tail = 0;
        unsigned left = width, right = 0, top = height, bottom = 0;
        queue[tail++] = (unsigned)i;
        mask[i] = 0;
        while (head < tail) {
            unsigned pixel = queue[head++];
            unsigned x = pixel % width, y = pixel / width;
            if (x < left) left = x;
            if (x > right) right = x;
            if (y < top) top = y;
            if (y > bottom) bottom = y;
            unsigned neighbors[] = {pixel - (x > 0), pixel + (x + 1 < width),
                                    pixel - (y > 0 ? width : 0),
                                    pixel + (y + 1 < height ? width : 0)};
            for (unsigned j = 0; j < 4; ++j) {
                unsigned next = neighbors[j];
                if (mask[next]) {
                    mask[next] = 0;
                    queue[tail++] = next;
                }
            }
        }
        unsigned h = bottom - top + 1, w = right - left + 1;
        /* Reserve the interior of a large connected rectangular drawing.
         * Its labels can otherwise look like a long line of ordinary text. */
        if (w >= width / 5 && h >= height / 30 && tail < (size_t)w * h / 3) {
            unsigned first = left * STRIPES / width;
            unsigned last = right * STRIPES / width;
            for (unsigned stripe = first; stripe <= last; ++stripe)
                memset(excluded + (size_t)stripe * height + top, 1, h);
        }
        if (h < minimum || h > maximum || w < 2 || w > 2 * h ||
            tail < h || tail * 12 < w * h || tail * 10 > 9 * w * h)
            continue;
        unsigned center = (left + right) / 2;
        unsigned stripe = center * STRIPES / width;
        ++votes[(size_t)stripe * height + bottom];
    }
    for (size_t i = 0; i < (size_t)STRIPES * height; ++i)
        if (excluded[i])
            votes[i] = 0;
}

/* Peaks must be supported by more than one glyph. Smooth over variation
 * between bottoms of letters, descenders and scanning noise. */
static void find_peaks(const unsigned *votes, unsigned *peaks, unsigned height)
{
    unsigned radius = height / 500;
    for (unsigned stripe = 0; stripe < STRIPES; ++stripe) {
        const unsigned *column = votes + (size_t)stripe * height;
        unsigned *result = peaks + (size_t)stripe * height;
        for (unsigned y = radius; y + radius < height; ++y) {
            unsigned sum = 0;
            for (unsigned d = 0; d <= 2 * radius; ++d)
                sum += column[y + d - radius] * (radius + 1 - abs((int)d - (int)radius));
            result[y] = sum;
        }
    }
}

static int strongest_peak(const unsigned *score, unsigned height, double center,
                          unsigned limit, unsigned minimum)
{
    int first = (int)fmax(1, floor(center - limit));
    int last = (int)fmin(height - 2, ceil(center + limit));
    double best = 0;
    int position = -1;
    for (int y = first; y <= last; ++y) {
        if (score[y] < minimum || score[y] <= score[y - 1] || score[y] < score[y + 1])
            continue;
        double weight = score[y] / (1 + 0.075 * fabs(y - center));
        if (weight > best) {
            best = weight;
            position = y;
        }
    }
    return position;
}

static void follow_line(const unsigned *peaks, unsigned height, int stripe, int y,
                        int direction, Baseline *line)
{
    unsigned limit = height / 117;
    unsigned minimum = 2 * (height / 500) + 2;
    double estimate = y;
    double slope = 0;
    int gaps = 0;
    for (int x = stripe + direction; x >= 0 && x < STRIPES; x += direction) {
        estimate += slope;
        int candidate = strongest_peak(peaks + (size_t)x * height, height, estimate, limit, minimum);
        if (candidate < 0 || abs(candidate - y) > (int)height / 43) {
            if (++gaps == 2)
                break;
            continue;
        }
        slope = (slope + (candidate - estimate)) * 0.5;
        estimate = candidate;
        gaps = 0;
        line->y[x] = candidate;
        if ((unsigned)x < line->first)
            line->first = x;
        if ((unsigned)x > line->last)
            line->last = x;
        ++line->support;
    }
}

static void smooth_line(Baseline *line)
{
    double smooth[STRIPES];
    double sum = 0;
    for (unsigned x = line->first; x <= line->last; ++x) {
        double local = 0, weight = 0;
        for (int d = -2; d <= 2; ++d) {
            int neighbor = (int)x + d;
            if (neighbor < (int)line->first || neighbor > (int)line->last ||
                line->y[neighbor] < 0)
                continue;
            local += (3 - abs(d)) * line->y[neighbor];
            weight += 3 - abs(d);
        }
        smooth[x] = local / weight;
        sum += smooth[x];
    }
    line->target = sum / (line->last - line->first + 1);
    for (unsigned x = line->first; x <= line->last; ++x)
        line->y[x] = smooth[x];
}

static int compare_baselines(const void *a, const void *b)
{
    double x = ((const Baseline *)a)->target, y = ((const Baseline *)b)->target;
    return (x > y) - (x < y);
}

static unsigned detect_baselines(const unsigned *peaks, unsigned height, Baseline lines[MAX_LINES])
{
    unsigned count = 0;
    static const int seeds[] = {STRIPES / 2, STRIPES / 2 - 2, STRIPES / 2 + 2};
    for (unsigned seed = 0; seed < sizeof seeds / sizeof seeds[0]; ++seed) {
        int stripe = seeds[seed];
        const unsigned *score = peaks + (size_t)stripe * height;
        unsigned minimum = 3 * (height / 500) + 2;
        for (unsigned y = height / 45; y < height - height / 45 && count < MAX_LINES; ++y) {
            if (score[y] < minimum || score[y] <= score[y - 1] || score[y] < score[y + 1])
                continue;
            Baseline line = {.first = (unsigned)stripe, .last = (unsigned)stripe, .support = 1};
            for (unsigned x = 0; x < STRIPES; ++x)
                line.y[x] = -1;
            line.y[stripe] = y;
            follow_line(peaks, height, stripe, y, -1, &line);
            follow_line(peaks, height, stripe, y, 1, &line);
            if (line.support < STRIPES / 2 + 1)
                continue;
            smooth_line(&line);
            unsigned duplicate = 0;
            while (duplicate < count &&
                   fabs(lines[duplicate].target - line.target) > height / 105.0)
                ++duplicate;
            if (duplicate == count)
                lines[count++] = line;
            else if (line.support > lines[duplicate].support)
                lines[duplicate] = line;
        }
    }
    qsort(lines, count, sizeof *lines, compare_baselines);
    return count;
}

static double line_displacement(const Baseline *line, double x)
{
    double distance = fmax(line->first - x, x - line->last);
    if (distance >= 2)
        return 0;
    double position = fmin(line->last, fmax(line->first, x));
    unsigned left = (unsigned)position;
    unsigned right = left + (left < line->last);
    double y = line->y[left] + (position - left) * (line->y[right] - line->y[left]);
    return (y - line->target) * (1 - 0.5 * fmax(0, distance));
}

static int corroborated_text(const Baseline *lines, unsigned count, unsigned index,
                             unsigned height)
{
    const Baseline *line = &lines[index];
    for (unsigned i = 0; i < count; ++i) {
        const Baseline *other = &lines[i];
        if (i == index || fabs(line->target - other->target) > height / 17.0)
            continue;
        unsigned first = line->first > other->first ? line->first : other->first;
        unsigned last = line->last < other->last ? line->last : other->last;
        if (last < first + STRIPES / 3)
            continue;
        double error = 0;
        for (unsigned x = first; x <= last; ++x)
            error += fabs(line_displacement(line, x) - line_displacement(other, x));
        if (error <= (last - first + 1) * height / 200.0)
            return 1;
    }
    return 0;
}

typedef struct {
    Baseline *lines;
    unsigned count, width;
} RuleCollection;

static void collect_rule(void *context, const double *x, const double *y,
                          unsigned count, double target)
{
    RuleCollection *collection = context;
    if (collection->count == MAX_LINES)
        return;
    Baseline line = {.target = target, .first = STRIPES, .rule = 1};
    for (unsigned stripe = 0, i = 0; stripe < STRIPES; ++stripe) {
        double position = (stripe + 0.5) * collection->width / STRIPES;
        if (position < x[0] || position > x[count - 1])
            continue;
        while (i + 2 < count && x[i + 1] < position)
            ++i;
        double t = (position - x[i]) / (x[i + 1] - x[i]);
        line.y[stripe] = y[i] + t * (y[i + 1] - y[i]);
        if (line.first == STRIPES)
            line.first = stripe;
        line.last = stripe;
        ++line.support;
    }
    if (line.support >= STRIPES / 2)
        collection->lines[collection->count++] = line;
}

static int merge_page_rules(const uint8_t *source, unsigned width, unsigned height,
                            Baseline *lines, unsigned count)
{
    Baseline merged[MAX_LINES];
    RuleCollection collection = {merged, 0, width};
    if (book_page_rules(source, width, height, collect_rule, &collection) < 0)
        return -1;
    unsigned rule_count = collection.count;
    for (unsigned i = 0; i < count && collection.count < MAX_LINES; ++i) {
        if (!corroborated_text(lines, count, i, height))
            continue;
        int near_rule = 0;
        for (unsigned j = 0; j < rule_count; ++j)
            near_rule |= fabs(lines[i].target - merged[j].target) < height / 55.0;
        if (!near_rule)
            merged[collection.count++] = lines[i];
    }
    memcpy(lines, merged, collection.count * sizeof *lines);
    qsort(lines, collection.count, sizeof *lines, compare_baselines);
    return (int)collection.count;
}

static unsigned discard_conflicting_lines(Baseline *lines, unsigned count)
{
    unsigned kept = 0;
    for (unsigned i = 0; i < count; ++i) {
        int conflict = 0;
        if (kept) {
            const Baseline *previous = &lines[kept - 1];
            double gap = lines[i].target - previous->target;
            for (unsigned x = 0; x < STRIPES; ++x) {
                double delta = line_displacement(&lines[i], x) - line_displacement(previous, x);
                conflict |= delta < -0.65 * gap;
            }
        }
        if (!conflict)
            lines[kept++] = lines[i];
    }
    return kept;
}

static void render(const uint8_t *source, uint8_t *destination, unsigned width,
                   unsigned height, const Baseline *lines, unsigned count)
{
    double reach = height / 30.0;
    unsigned next = 0;
    for (unsigned y = 0; y < height; ++y) {
        while (next < count && lines[next].target < y)
            ++next;
        const Baseline *above = next ? &lines[next - 1] : NULL;
        const Baseline *below = next < count ? &lines[next] : NULL;
        double da = above ? y - above->target : reach;
        double db = below ? below->target - y : reach;
        double gap = da + db;
        int between_rules = above && below && above->rule && below->rule && gap < height / 6.0;
        int interpolate = gap <= reach || between_rules;
        double upper_weight = interpolate ? db / gap : fmax(0, 1 - da / reach);
        double lower_weight = interpolate ? da / gap : fmax(0, 1 - db / reach);
        if (!interpolate && upper_weight + lower_weight > 1) {
            double total = upper_weight + lower_weight;
            upper_weight /= total;
            lower_weight /= total;
        }
        for (unsigned x = 0; x < width; ++x) {
            double stripe = (x + 0.5) * STRIPES / width - 0.5;
            double shift = above ? upper_weight * line_displacement(above, stripe) : 0;
            if (below)
                shift += lower_weight * line_displacement(below, stripe);
            double sy = fmin(height - 1, fmax(0, y + shift));
            unsigned top = (unsigned)sy, bottom = top + (top + 1 < height);
            double t = sy - top;
            const uint8_t *a = source + 3 * ((size_t)top * width + x);
            const uint8_t *b = source + 3 * ((size_t)bottom * width + x);
            uint8_t *out = destination + 3 * ((size_t)y * width + x);
            for (unsigned c = 0; c < 3; ++c)
                out[c] = (uint8_t)(a[c] + t * (b[c] - a[c]) + 0.5);
        }
    }
}

int book_text_dewarp(const uint8_t *source, uint8_t *destination, unsigned width,
                     unsigned height, int use_rules, BookTextTrace trace, void *context)
{
    if (!source || !destination || source == destination || !width || !height ||
        width > 20000 || height > 20000)
        return -1;
    size_t size = (size_t)width * height;
    if (width < 240 || height < 500) {
        memcpy(destination, source, size * 3);
        return 0;
    }
    uint8_t *mask = malloc(size);
    unsigned *queue = malloc(size * sizeof *queue);
    unsigned *votes = calloc((size_t)STRIPES * height, sizeof *votes);
    unsigned *peaks = calloc((size_t)STRIPES * height, sizeof *peaks);
    uint8_t *excluded = calloc((size_t)STRIPES * height, 1);
    if (!mask || !queue || !votes || !peaks || !excluded) {
        free(mask);
        free(queue);
        free(votes);
        free(peaks);
        free(excluded);
        return -1;
    }
    glyph_votes(source, width, height, mask, queue, votes, excluded);
    free(excluded);
    find_peaks(votes, peaks, height);
    Baseline lines[MAX_LINES];
    int detected = (int)detect_baselines(peaks, height, lines);
    free(mask);
    free(queue);
    free(votes);
    free(peaks);
    if (use_rules)
        detected = merge_page_rules(source, width, height, lines, detected);
    if (detected < 0)
        return -1;
    unsigned count = discard_conflicting_lines(lines, (unsigned)detected);
    if (count < 2 && !(use_rules && count == 1 && lines[0].rule)) {
        memcpy(destination, source, size * 3);
        return 0;
    }
    if (trace) {
        double x[STRIPES];
        for (unsigned i = 0; i < STRIPES; ++i)
            x[i] = (i + 0.5) * width / STRIPES;
        for (unsigned i = 0; i < count; ++i) {
            Baseline *line = &lines[i];
            trace(context, x + line->first, line->y + line->first,
                  line->last - line->first + 1, line->target, line->rule);
        }
    }
    render(source, destination, width, height, lines, count);
    return (int)count;
}
