#include "book-header-dewarp.h"

#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

enum { STRIPES = 48 };

typedef struct {
    int y[STRIPES];
    unsigned first, last, support;
    double score;
} HeaderRule;

static unsigned light(const uint8_t *pixel)
{
    return (77u * pixel[0] + 150u * pixel[1] + 29u * pixel[2]) / 256;
}

/* A thin rule makes a dark ridge in most columns across each stripe.
 * Looking for paper on both sides rejects many isolated glyphs and shadows. */
static void score_stripes(const uint8_t *source, unsigned width, unsigned height,
                          unsigned top, unsigned rows, uint8_t *scores)
{
    unsigned flank = height / 580 + 2;
    for (unsigned stripe = 0; stripe < STRIPES; ++stripe) {
        unsigned left = stripe * width / STRIPES, right = (stripe + 1) * width / STRIPES;
        unsigned columns = (right - left + 1) / 2;
        for (unsigned offset = 0; offset < rows; ++offset) {
            unsigned y = top + offset;
            const uint8_t *above = source + 3 * (size_t)(y - flank) * width;
            const uint8_t *below = source + 3 * (size_t)(y + flank) * width;
            const uint8_t *center = source + 3 * (size_t)y * width;
            unsigned hits = 0, contrast = 0;
            for (unsigned x = left; x < right; x += 2) {
                unsigned a = light(above + 3 * x), b = light(below + 3 * x);
                unsigned c = light(center + 3 * x);
                unsigned surround = a < b ? a : b;
                if (c < 158 && surround > c + 22) {
                    ++hits;
                    contrast += surround - c;
                }
            }
            if (hits * 3 >= columns * 2)
                scores[(size_t)stripe * rows + offset] = (uint8_t)(contrast / columns);
        }
    }
}

static int choose_row(const uint8_t *column, unsigned rows, int center, unsigned radius)
{
    int first = center - (int)radius, last = center + (int)radius;
    if (first < 0)
        first = 0;
    if (last >= (int)rows)
        last = rows - 1;
    double score = 0;
    int match = -1;
    for (int y = first; y <= last; ++y) {
        double value = column[y] - 3.0 * abs(y - center);
        if (column[y] >= 22 && value > score) {
            match = y;
            score = value;
        }
    }
    return match;
}

static void follow_rule(const uint8_t *scores, unsigned rows, unsigned radius,
                        int seed, int start, int direction, HeaderRule *rule)
{
    int y = start, gaps = 0;
    for (int x = seed + direction; x >= 0 && x < STRIPES; x += direction) {
        const uint8_t *stripe = scores + (size_t)x * rows;
        int found = choose_row(stripe, rows, y, radius);
        if (found < 0) {
            if (++gaps == 3)
                break;
            continue;
        }
        rule->score += stripe[found] - 2.0 * abs(found - y);
        rule->y[x] = found;
        ++rule->support;
        if ((unsigned)x < rule->first)
            rule->first = x;
        if ((unsigned)x > rule->last)
            rule->last = x;
        y = found;
        gaps = 0;
    }
}

static HeaderRule find_rule(const uint8_t *scores, unsigned rows, unsigned radius,
                             unsigned from, unsigned to)
{
    HeaderRule best = {0};
    for (int seed = STRIPES / 4; seed <= STRIPES * 3 / 4; seed += STRIPES / 8) {
        const uint8_t *stripe = scores + (size_t)seed * rows;
        for (unsigned y = from; y < to && y + 1 < rows; ++y) {
            if (stripe[y] < 30 || stripe[y] <= stripe[y - 1] || stripe[y] < stripe[y + 1])
                continue;
            HeaderRule rule = {.first = (unsigned)seed, .last = (unsigned)seed,
                               .support = 1, .score = stripe[y]};
            for (unsigned x = 0; x < STRIPES; ++x)
                rule.y[x] = -1;
            rule.y[seed] = y;
            follow_rule(scores, rows, radius, seed, y, -1, &rule);
            follow_rule(scores, rows, radius, seed, y, 1, &rule);
            if (rule.support >= STRIPES * 3 / 5 && rule.support > (rule.last - rule.first) * 4 / 5 &&
                rule.score > best.score)
                best = rule;
        }
    }
    return best;
}

static double smooth(double value)
{
    value = fmin(1, fmax(value, 0));
    return value * value * (3 - 2 * value);
}

static double smooth_rule(const HeaderRule *rule, unsigned top, double y[STRIPES])
{
    double sum = 0;
    for (unsigned x = rule->first; x <= rule->last; ++x) {
        double position = 0, total = 0;
        for (int offset = -2; offset <= 2; ++offset) {
            int index = (int)x + offset;
            if (index >= (int)rule->first && index <= (int)rule->last && rule->y[index] >= 0) {
                int weight = 3 - abs(offset);
                position += weight * rule->y[index];
                total += weight;
            }
        }
        y[x] = top + position / total;
        sum += y[x];
    }
    return sum / (rule->last - rule->first + 1);
}

static void straighten(const uint8_t *source, uint8_t *output, unsigned width, unsigned height,
                       const HeaderRule *rule, const double line[STRIPES], double target)
{
    memcpy(output, source, (size_t)width * height * 3);
    double limit = target + height / 10.0;
    for (unsigned y = 1; y < height && y < limit; ++y) {
        double influence = y < target ? smooth(y / target) : smooth((limit - y) / (limit - target));
        for (unsigned x = 0; x < width; ++x) {
            double stripe = (x + 0.5) * STRIPES / width - 0.5;
            double pos = fmax(rule->first, fmin(rule->last, stripe));
            unsigned a = (unsigned)pos, b = a + (a < rule->last);
            double distance = fabs(stripe - pos);
            if (distance >= 2)
                continue;
            double curve = line[a] + (pos - a) * (line[b] - line[a]);
            double source_y = fmax(0, fmin(height - 1, y + influence * smooth(1 - distance / 2) *
                                          (curve - target)));
            unsigned above = (unsigned)source_y, below = above + (above < height - 1);
            double t = source_y - above;
            const uint8_t *p = source + 3 * ((size_t)above * width + x);
            const uint8_t *q = source + 3 * ((size_t)below * width + x);
            uint8_t *dest = output + 3 * ((size_t)y * width + x);
            for (unsigned c = 0; c < 3; ++c)
                dest[c] = (uint8_t)(p[c] + t * (q[c] - p[c]) + 0.5);
        }
    }
}

int book_header_dewarp(const uint8_t *source, uint8_t *output, unsigned width,
                        unsigned height, BookHeaderTrace trace, void *context)
{
    if (!source || !output || source == output || !width || !height ||
        width > 20000 || height > 20000)
        return -1;
    if (width < 2 * STRIPES || height < 400) {
        memcpy(output, source, (size_t)width * height * 3);
        return 0;
    }
    unsigned top = height / 27, rows = height / 8;
    uint8_t *scores = calloc((size_t)rows * STRIPES, 1);
    if (!scores)
        return -1;
    score_stripes(source, width, height, top, rows, scores);
    HeaderRule rule = find_rule(scores, rows, height / 310 + 1, 1, rows);
    free(scores);
    if (!rule.support) {
        memcpy(output, source, (size_t)width * height * 3);
        return 0;
    }

    double line[STRIPES];
    double target = smooth_rule(&rule, top, line);
    if (trace) {
        double x[STRIPES];
        for (unsigned i = rule.first; i <= rule.last; ++i)
            x[i] = (i + 0.5) * width / STRIPES;
        trace(context, x + rule.first, line + rule.first, rule.last - rule.first + 1, target);
    }
    straighten(source, output, width, height, &rule, line, target);
    return 1;
}

typedef struct {
    HeaderRule rule;
    double y[STRIPES];
    double target;
} PageRule;

static int corroborated(const PageRule *lines, unsigned count, unsigned index,
                         unsigned height)
{
    const PageRule *line = &lines[index];
    if (line->target < height * 0.16 || line->target > height * 0.89)
        return 1;
    for (unsigned i = 0; i < count; ++i) {
        const PageRule *other = &lines[i];
        if (i == index || fabs(line->target - other->target) > height / 6.0)
            continue;
        unsigned first = line->rule.first > other->rule.first ? line->rule.first : other->rule.first;
        unsigned last = line->rule.last < other->rule.last ? line->rule.last : other->rule.last;
        if (last < first + STRIPES / 3)
            continue;
        double error = 0;
        for (unsigned x = first; x <= last; ++x)
            error += fabs((line->y[x] - line->target) - (other->y[x] - other->target));
        if (error <= (last - first + 1) * height / 115.0)
            return 1;
    }
    return 0;
}

int book_page_rules(const uint8_t *source, unsigned width, unsigned height,
                    BookHeaderTrace trace, void *context)
{
    if (!source || width > 20000 || height > 20000)
        return -1;
    if (width < 2 * STRIPES || height < 400)
        return 0;
    unsigned top = height / 27, rows = height - 2 * top;
    uint8_t *scores = calloc((size_t)rows * STRIPES, 1);
    if (!scores)
        return -1;
    score_stripes(source, width, height, top, rows, scores);

    PageRule lines[64];
    unsigned count = 0;
    unsigned window = height / 55;
    for (unsigned from = 1; from + 1 < rows; from += window / 2) {
        HeaderRule rule = find_rule(scores, rows, height / 310 + 1, from, from + window);
        if (!rule.support)
            continue;
        PageRule candidate = {.rule = rule};
        candidate.target = smooth_rule(&candidate.rule, top, candidate.y);
        unsigned duplicate = 0;
        while (duplicate < count &&
               fabs(lines[duplicate].target - candidate.target) > height / 185.0)
            ++duplicate;
        if (duplicate == count && count < sizeof lines / sizeof lines[0])
            lines[count++] = candidate;
        else if (duplicate < count && rule.score > lines[duplicate].rule.score)
            lines[duplicate] = candidate;
    }
    free(scores);
    double x[STRIPES];
    for (unsigned i = 0; i < STRIPES; ++i)
        x[i] = (i + 0.5) * width / STRIPES;
    int retained = 0;
    for (unsigned i = 0; i < count; ++i) {
        if (!corroborated(lines, count, i, height))
            continue;
        ++retained;
        if (trace) {
            unsigned first = lines[i].rule.first, last = lines[i].rule.last;
            trace(context, x + first, lines[i].y + first, last - first + 1, lines[i].target);
        }
    }
    return retained;
}
