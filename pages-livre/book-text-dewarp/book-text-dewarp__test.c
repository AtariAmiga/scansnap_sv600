#include "book-text-dewarp.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = 640, HEIGHT = 1600 };

static void ink(uint8_t *image, unsigned x, unsigned y)
{
    memset(image + 3 * ((size_t)y * WIDTH + x), 30, 3);
}

static unsigned spread(const uint8_t *image, unsigned baseline)
{
    unsigned first = HEIGHT, last = 0;
    for (unsigned x = 56; x < WIDTH - 45; x += 11) {
        unsigned y = baseline + 30;
        while (y > baseline - 30 && image[3 * ((size_t)y * WIDTH + x)] >= 110)
            --y;
        assert(y > baseline - 30);
        if (y < first) first = y;
        if (y > last) last = y;
    }
    return last - first;
}

static void draw_rule(uint8_t *image, unsigned baseline, int amplitude)
{
    for (unsigned x = 56; x < WIDTH - 40; ++x) {
        int curve = (int)lround(amplitude * sin((double)x / WIDTH * 6.28318530718));
        unsigned y = (unsigned)((int)baseline + curve);
        for (unsigned offset = 0; offset < 3; ++offset)
            ink(image, x, y - 2 + offset);
    }
}

static void count_reference(void *context, const double *x, const double *y,
                             unsigned count, double target, int rule)
{
    (void)x;
    (void)y;
    (void)count;
    assert(target < 1100 || target > 1250);
    unsigned *references = context;
    ++references[rule ? 1 : 0];
}

int main(void)
{
    size_t size = (size_t)WIDTH * HEIGHT * 3;
    uint8_t *before = malloc(size), *after = malloc(size);
    assert(before && after);
    memset(before, 243, size);

    // 1. Dessiner trois rangées de glyphes ondulées et un trait de schéma isolé.
    for (unsigned line = 0; line < 3; ++line) {
        for (unsigned x = 56; x < WIDTH - 45; x += 11) {
            int curve = (int)lround(12 * sin((double)x / WIDTH * 6.28318530718));
            unsigned baseline = 200 + line * 80 + curve;
            for (unsigned row = 0; row < 12; ++row) {
                for (unsigned column = 0; column < 7; ++column) {
                    if (column < 2 || row < 2 || (row >= 5 && row < 7) || row >= 10)
                        ink(before, x + column, baseline - 11 + row);
                }
            }
        }
    }
    for (unsigned x = 60; x < WIDTH - 50; ++x)
        ink(before, x, 660 + x / 22);

    // 2. Redresser les lignes de texte et vérifier leur position sur les pixels.
    assert(book_text_dewarp(before, after, WIDTH, HEIGHT, 0, NULL, NULL) == 3);
    for (unsigned line = 0; line < 3; ++line) {
        unsigned baseline = 200 + line * 80;
        assert(spread(before, baseline) >= 20);
        assert(spread(after, baseline) <= 8);
    }

    // 3. Conserver le trait isolé et laisser intacte une image sans texte.
    assert(memcmp(before + 3 * WIDTH * 620, after + 3 * WIDTH * 620,
                  (HEIGHT - 620) * WIDTH * 3) == 0);

    // 4. Utiliser des filets à plusieurs hauteurs, avec des courbures différentes.
    memset(before + 3 * WIDTH * 620, 243, (HEIGHT - 620) * WIDTH * 3);
    draw_rule(before, 105, 10);
    draw_rule(before, 660, -12);
    draw_rule(before, 760, -10);
    draw_rule(before, 860, -8);
    draw_rule(before, 1180, 9);
    draw_rule(before, 1490, 7);
    unsigned references[2] = {0};
    assert(book_text_dewarp(before, after, WIDTH, HEIGHT, 1, count_reference, references) >= 7);
    assert(references[0] >= 2 && references[1] == 5);
    assert(spread(after, 105) <= 5 && spread(after, 760) <= 6 && spread(after, 1490) <= 5);
    assert(memcmp(before + 3 * WIDTH * 1140, after + 3 * WIDTH * 1140, 80 * WIDTH * 3) == 0);

    // 5. Conserver une page qui contient uniquement un schéma isolé.
    memset(before, 243, size);
    for (unsigned x = 60; x < WIDTH - 50; ++x)
        ink(before, x, 325 + x / 22);
    assert(book_text_dewarp(before, after, WIDTH, HEIGHT, 0, NULL, NULL) == 0);
    assert(memcmp(before, after, size) == 0);

    free(after);
    free(before);
    puts("Redressement du texte : lignes aplaties, schéma isolé préservé");
    return 0;
}
