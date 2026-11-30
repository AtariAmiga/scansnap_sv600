#include "book-page-dewarp.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned level(const uint8_t *image, unsigned width, unsigned x, unsigned y)
{
    return image[3 * ((size_t)y * width + x) + 1];
}
static unsigned line_row(const BookSpread *spread, unsigned x)
{
    unsigned y = spread->height / 3;
    while (y < spread->height * 2 / 3 && level(spread->pixels, spread->width, x, y) > 90)
        ++y;
    assert(y < spread->height * 2 / 3);
    return y;
}

static void check_arc_curvature(void *context, unsigned side, unsigned level,
                                const double *x, const double *y, unsigned count)
{
    (void)x;
    if (level != 0 && level != BOOK_TRACE_STEPS)
        return;
    int positive = 0, negative = 0;
    for (unsigned i = 1; i + 1 < count; ++i) {
        double bend = y[i + 1] - 2 * y[i] + y[i - 1];
        positive |= bend > 1e-8;
        negative |= bend < -1e-8;
    }
    assert(!(positive && negative));
    unsigned *seen = context;
    seen[side]++;
}

static void synthetic_spread(void)
{
    enum { WIDTH = 640, HEIGHT = 320, SEAM = 320 };
    const BookPage bounds[] = {{0, 0, SEAM, HEIGHT}, {SEAM, 0, WIDTH, HEIGHT}};
    size_t bytes = (size_t)WIDTH * HEIGHT * 3;
    uint8_t *source = malloc(bytes);
    assert(source);

    // 1. Construire une double page aux courbures opposées avec un trait interrompu et décalé à la reliure.
    for (int x = 0; x < WIDTH; ++x) {
        int distance = x - SEAM;
        int offset = distance * abs(distance) / 3100 + (x >= SEAM ? 24 : 0);
        for (int y = 0; y < HEIGHT; ++y) {
            int straight = y - offset;
            int inset = 8 + (y - HEIGHT / 2) * (y - HEIGHT / 2) / 2300;
            int light = x >= inset && x < WIDTH - inset &&
                        straight >= 55 && straight < 265 &&
                        (straight < 145 || straight > 148) ? 230 : 30;
            memset(source + 3 * (y * WIDTH + x), light, 3);
        }
    }

    // 2. Redresser ensemble les deux côtés et vérifier le trait à la coupe.
    BookSpread spread;
    assert(book_spread_dewarp(source, WIDTH, HEIGHT, bounds, &spread, 0, NULL, NULL, NULL) == 1);
    assert(spread.width < WIDTH && spread.height < HEIGHT);
    assert(spread.spine > WIDTH / 3 && spread.spine < WIDTH * 2 / 3);
    unsigned seam_row = line_row(&spread, spread.spine);
    assert(abs((int)line_row(&spread, spread.spine - 1) - (int)seam_row) <= 1);
    for (unsigned x = spread.width / 20; x < spread.width * 19 / 20; x += 10)
        assert(abs((int)line_row(&spread, x) - (int)seam_row) <= 5);
    free(spread.pixels);

    // 3. Vérifier que les quatre arcs ne changent jamais de sens de courbure.
    unsigned seen[2] = {0};
    assert(book_spread_dewarp(source, WIDTH, HEIGHT, bounds, &spread,
                              BOOK_ARC_LEFT | BOOK_ARC_RIGHT, check_arc_curvature, NULL, seen) == 1);
    assert(seen[0] == 2 && seen[1] == 2);
    free(spread.pixels);

    // 4. Ignorer une image uniforme dépourvue de contours exploitables.
    memset(source, 230, bytes);
    assert(book_spread_dewarp(source, WIDTH, HEIGHT, bounds, &spread, 0, NULL, NULL, NULL) == 0);
    free(source);
}



static void record_outer_edges(void *context, unsigned side, unsigned level,
                               const double *x, const double *y, unsigned count)
{
    double *outer = context;
    if (level == BOOK_TRACE_STEPS / 2)
        outer[side] = x[side ? count - 1 : 0];
    if (level == BOOK_TRACE_STEPS)
        outer[2 + side] = y[side ? count - 1 : 0];
}

static void nested_spread(void)
{
    enum { WIDTH = 640, HEIGHT = 320, SEAM = WIDTH / 2 };
    const BookPage bounds[] = {{0, 0, SEAM, HEIGHT}, {SEAM, 0, WIDTH, HEIGHT}};
    uint8_t *source = malloc((size_t)WIDTH * HEIGHT * 3);
    assert(source);

    // 1. Superposer des feuilles claires et un court trait imprimé.
    for (int y = 0; y < HEIGHT; ++y) {
        for (int x = 0; x < WIDTH; ++x) {
            int edge = x < SEAM ? x : WIDTH - 1 - x;
            int value = (y >= 32 && y < 285 && edge >= 9) ? 230 : 20;
            if (y >= 40 && y < 280) {
                if (abs(edge - 25) <= 1)
                    value = 209;
                if ((y < 263 && abs(edge - 42) <= 1) || (abs(edge - 62) <= 1 && y > 90 && y < 137))
                    value = 168;
            }
            memset(source + 3 * (y * WIDTH + x), value, 3);
        }
    }

    // 2. Vérifier que les deux coupes suivent les feuilles du dessus.
    BookSpread spread;
    double outer[4] = {0};
    assert(book_spread_dewarp(source, WIDTH, HEIGHT, bounds, &spread, 0, record_outer_edges, NULL, outer) == 1);
    assert(outer[0] >= 40 && outer[0] <= 47);
    assert(outer[1] >= WIDTH - 48 && outer[1] <= WIDTH - 41);
    assert(outer[2] >= 258 && outer[2] <= 266);
    assert(outer[3] >= 258 && outer[3] <= 266);
    free(spread.pixels);
    free(source);
}

static int blue_ink(const uint8_t *image, unsigned width, unsigned x, unsigned y)
{
    const uint8_t *pixel = image + 3 * ((size_t)y * width + x);
    return (int)pixel[2] - pixel[0];
}

/* Measure a blue horizontal rule within a known region of the notebook.
 * Comparing with nearby rows rejects slow changes in lighting and paper tint. */
static unsigned grid_variation(const char *path, unsigned start, unsigned end,
                               unsigned first, unsigned last, int threshold, unsigned *rows)
{
    FILE *file = fopen(path, "rb");
    unsigned width, height, maximum;
    assert(file && fscanf(file, "P6 %u %u %u", &width, &height, &maximum) == 3);
    assert(maximum == 255 && fgetc(file) == '\n' && end + 20 < height);
    *rows = height;
    size_t bytes = (size_t)width * height * 3;
    uint8_t *image = malloc(bytes);
    assert(image && fread(image, 1, bytes, file) == bytes);
    fclose(file);

    unsigned high = 0, low = height;
    for (unsigned fraction = first; fraction <= last; fraction += 4) {
        unsigned center = width * fraction / 100;
        unsigned y = start;
        for (; y < end; ++y) {
            int score = 0;
            for (unsigned x = center - 12; x <= center + 12; ++x)
                score += 2 * blue_ink(image, width, x, y) -
                         blue_ink(image, width, x, y - 10) -
                         blue_ink(image, width, x, y + 10);
            if (score > threshold)
                break;
        }
        assert(y < end);
        if (y > high)
            high = y;
        if (y < low)
            low = y;
    }
    free(image);
    return high - low;
}

int main(int argc, char **argv)
{
    if (argc == 1) {
        synthetic_spread();
        nested_spread();
        return 0;
    }
    assert(argc == 5);
    // 1. Mesurer les lignes bleues visibles des deux côtés de la reliure.
    unsigned left_rows, right_rows, unused;
    unsigned left_before = grid_variation(argv[1], 350, 540, 68, 88, 180, &unused);
    unsigned left_after = grid_variation(argv[2], 300, 390, 68, 88, 180, &left_rows);
    unsigned right_before = grid_variation(argv[3], 140, 540, 32, 76, 325, &unused);
    unsigned right_after = grid_variation(argv[4], 140, 540, 32, 76, 325, &right_rows);
    printf("Cahier réel, variation de ligne bleue à gauche : %u → %u px\n", left_before, left_after);
    printf("Cahier réel, variation de ligne bleue à droite : %u → %u px\n", right_before, right_after);

    // 2. Vérifier la rectitude et la hauteur commune des deux moitiés.
    assert(left_before >= 25 && left_after * 2 < left_before);
    assert(right_before >= 25 && right_after * 2 < right_before);
    assert(left_rows == right_rows);
    return 0;
}
