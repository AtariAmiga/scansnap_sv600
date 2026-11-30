#include "geometric-correction.h"

#include <math.h>
#include <stdlib.h>

enum { PREVIEW_WIDTH = 850, PREVIEW_HEIGHT = 664 };
static const int row_guides[] = {55, 130, 215, 300, 390, 480, 570, 650};
static const int horizontal_guides[] = {91, 182, 274, 364, 455, 544, 635};
/* Search guides identify the same major lines as the spacing narrows. */
static const double centers[] = {381, 382, 383, 385, 387, 390, 393, 395};
static const double spacings[] = {86.5, 85.8, 84, 80.7, 76, 71, 65.5, 61.2};

static double interpolate(double a, double b, double fraction)
{
    return a + (b - a) * fraction;
}

static double source_x(double x)
{
    return (x + 0.5) * GEOMETRY_SOURCE_WIDTH / PREVIEW_WIDTH - 0.5;
}

static double source_y(double y)
{
    return (y + 0.5) * GEOMETRY_SOURCE_HEIGHT / PREVIEW_HEIGHT - 0.5;
}

static const uint8_t *pixel(const uint8_t *rgb, int x, int y)
{
    return rgb + 3 * ((size_t)y * GEOMETRY_SOURCE_WIDTH + x);
}

static int yellow(const uint8_t *rgb)
{
    return rgb[0] + rgb[1] - 2 * rgb[2];
}

static int preview_yellow(const uint8_t *rgb, int x, int y)
{
    int sx = lround(source_x(x));
    int sy = lround(source_y(y));
    int sum = 0;
    for (int dy = -2; dy <= 2; ++dy)
        for (int dx = -2; dx <= 2; ++dx)
            sum += yellow(pixel(rgb, sx + dx, sy + dy));
    return sum / 25;
}

static double ridge(const uint8_t *rgb, int predicted, int cross, int horizontal)
{
    double best = 0;
    int position = predicted;
    int along = horizontal ? 8 : 7;
    int radius = horizontal ? 6 : 9;
    for (int candidate = predicted - radius; candidate <= predicted + radius; ++candidate) {
        double score = 0;
        for (int offset = -along; offset <= along; ++offset) {
            if (horizontal) {
                int x = cross + offset;
                score += preview_yellow(rgb, x, candidate) -
                         (preview_yellow(rgb, x, candidate - 3) + preview_yellow(rgb, x, candidate + 3)) / 2.0;
            } else {
                int y = cross + offset;
                score += preview_yellow(rgb, candidate, y) -
                         (preview_yellow(rgb, candidate - 3, y) + preview_yellow(rgb, candidate + 3, y)) / 2.0;
            }
        }
        if (score > best) {
            best = score;
            position = candidate;
        }
    }
    return best >= 65 ? position : -1;
}

int geometry_calibrate(Geometry *map, const uint8_t *rgb)
{
    for (unsigned row = 0; row < GEOMETRY_VERTICAL_ROWS; ++row) {
        for (unsigned col = 0; col < GEOMETRY_GRID_COLUMNS; ++col) {
            int predicted = lround(centers[row] + ((int)col - 4) * spacings[row]);
            double x = ridge(rgb, predicted, row_guides[row], 0);
            if (x < 0 || (col && x - map->vertical[row][col - 1] < 45))
                return -1;
            map->vertical[row][col] = x;
        }
    }

    /* Fit each horizontal ridge to allow a slight tilt of the mat. */
    for (unsigned row = 0; row < GEOMETRY_HORIZONTAL_ROWS; ++row) {
        static const int columns[] = {180, 260, 340, 420, 500, 580, 660};
        double n = 0, sx = 0, sy = 0, sxx = 0, sxy = 0;
        for (unsigned col = 0; col < sizeof columns / sizeof *columns; ++col) {
            int x = columns[col];
            int guess = lround(horizontal_guides[row] - 0.007 * (x - 425));
            double y = ridge(rgb, guess, x, 1);
            if (y < 0)
                continue;
            double dx = x - 425;
            ++n;
            sx += dx;
            sy += y;
            sxx += dx * dx;
            sxy += dx * y;
        }
        if (n < 5)
            return -1;
        double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx);
        map->horizontal[row][0] = (sy - slope * sx) / n;
        map->horizontal[row][1] = slope;
    }
    return 0;
}

static double grid_x(const Geometry *map, double column, double y)
{
    unsigned row = 0;
    while (row + 2 < GEOMETRY_VERTICAL_ROWS && y > row_guides[row + 1])
        ++row;
    unsigned col = column <= 0 ? 0 : column >= GEOMETRY_GRID_COLUMNS - 2 ?
                   GEOMETRY_GRID_COLUMNS - 2 : (unsigned)column;
    double progress = (y - row_guides[row]) / (row_guides[row + 1] - row_guides[row]);
    double a = interpolate(map->vertical[row][col], map->vertical[row + 1][col], progress);
    double b = interpolate(map->vertical[row][col + 1], map->vertical[row + 1][col + 1], progress);
    return interpolate(a, b, column - col);
}

void geometry_source_point(const Geometry *map, double x, double y, double *sx, double *sy)
{
    double row = y / GEOMETRY_CELL;
    unsigned top = row <= 0 ? 0 : row >= GEOMETRY_HORIZONTAL_ROWS - 2 ?
                   GEOMETRY_HORIZONTAL_ROWS - 2 : (unsigned)row;
    double middle = interpolate(map->horizontal[top][0], map->horizontal[top + 1][0], row - top);
    double slope = interpolate(map->horizontal[top][1], map->horizontal[top + 1][1], row - top);
    double column = x / GEOMETRY_CELL;
    double preview_x = grid_x(map, column, middle);
    double preview_y = middle + slope * (preview_x - 425);
    *sx = source_x(grid_x(map, column, preview_y));
    *sy = source_y(preview_y);
}

void geometry_render_row(const Geometry *map, const uint8_t *rgb, int y,
                         uint8_t row[GEOMETRY_WIDTH * 3])
{
    for (int x = 0; x < GEOMETRY_WIDTH; ++x) {
        double sx, sy;
        geometry_source_point(map, x, y, &sx, &sy);
        int ix = (int)sx, iy = (int)sy;
        const uint8_t *top = pixel(rgb, ix, iy);
        const uint8_t *bottom = pixel(rgb, ix, iy + 1);
        for (unsigned channel = 0; channel < 3; ++channel) {
            double a = interpolate(top[channel], top[channel + 3], sx - ix);
            double b = interpolate(bottom[channel], bottom[channel + 3], sx - ix);
            row[x * 3 + channel] = lround(interpolate(a, b, sy - iy));
        }
    }
}

int geometry_render(const Geometry *map, const uint8_t *rgb, FILE *output)
{
    uint8_t row[GEOMETRY_WIDTH * 3];
    int failed = fprintf(output, "P6\n%d %d\n255\n", GEOMETRY_WIDTH, GEOMETRY_HEIGHT) < 0;
    for (int y = 0; y < GEOMETRY_HEIGHT && !failed; ++y) {
        geometry_render_row(map, rgb, y, row);
        failed = fwrite(row, 3, GEOMETRY_WIDTH, output) != GEOMETRY_WIDTH;
    }
    return failed || fflush(output) == EOF ? -1 : 0;
}

uint8_t *geometry_read_ppm(FILE *input)
{
    char magic[3];
    unsigned width, height, maximum;
    if (fscanf(input, "%2s%u%u%u", magic, &width, &height, &maximum) != 4 ||
        magic[0] != 'P' || magic[1] != '6' || width != GEOMETRY_SOURCE_WIDTH ||
        height != GEOMETRY_SOURCE_HEIGHT || maximum != 255 || fgetc(input) != '\n')
        return NULL;
    size_t bytes = (size_t)width * height * 3;
    uint8_t *rgb = malloc(bytes);
    if (rgb && fread(rgb, 1, bytes, input) != bytes) {
        free(rgb);
        return NULL;
    }
    return rgb;
}

static double luminance(const uint8_t *rgb)
{
    return 0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2];
}

static int compare_widths(const void *a, const void *b)
{
    double left = *(const double *)a, right = *(const double *)b;
    return (left > right) - (left < right);
}

int geometry_sharpness(const Geometry *map, const uint8_t *rgb, unsigned column,
                       double *median, unsigned *samples)
{
    if (column >= GEOMETRY_GRID_COLUMNS)
        return -1;
    double widths[61];
    unsigned count = 0;
    for (int y = 250; y <= 430; y += 3) {
        int sy = lround(source_y(y));
        int centers[9];
        for (int dy = -4; dy <= 4; ++dy) {
            double preview = (sy + dy + 0.5) * PREVIEW_HEIGHT / GEOMETRY_SOURCE_HEIGHT - 0.5;
            centers[dy + 4] = lround(source_x(grid_x(map, column, preview)));
        }
        double profile[97];
        for (int dx = -48; dx <= 48; ++dx) {
            double level = 0;
            for (int dy = -4; dy <= 4; ++dy)
                level += luminance(pixel(rgb, centers[dy + 4] + dx, sy + dy));
            profile[dx + 48] = level / 9;
        }

        /* Compare the rising edge of the same printed vertical grid line. */
        unsigned peak = 20;
        for (unsigned i = 21; i <= 76; ++i)
            if (profile[i] > profile[peak])
                peak = i;
        double background = 0;
        for (unsigned i = 2; i < 12; ++i)
            background += profile[i] / 10;
        double amplitude = profile[peak] - background;
        if (amplitude < 12)
            continue;
        double crossing[2] = {0};
        const double levels[] = {background + 0.1 * amplitude, background + 0.9 * amplitude};
        for (unsigned level = 0; level < 2; ++level) {
            for (unsigned i = peak; i > 0; --i) {
                if (profile[i - 1] < levels[level] && profile[i] >= levels[level]) {
                    crossing[level] = i - 1 + (levels[level] - profile[i - 1]) / (profile[i] - profile[i - 1]);
                    break;
                }
            }
        }
        double width = crossing[1] - crossing[0];
        if (crossing[0] > 0 && width > 0)
            widths[count++] = width;
    }
    if (count < 10)
        return -1;
    qsort(widths, count, sizeof *widths, compare_widths);
    *median = (widths[(count - 1) / 2] + widths[count / 2]) / 2;
    *samples = count;
    return 0;
}
