#include "book-header-dewarp.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = 720, HEIGHT = 800 };

static void rule(uint8_t *image, unsigned base)
{
    for (unsigned x = 70; x < WIDTH - 70; ++x) {
        int y = (int)base + (int)lround(9 * sin(x * 6.28318530718 / WIDTH));
        for (int d = -1; d <= 1; ++d)
            memset(image + 3 * ((size_t)(y + d) * WIDTH + x), 25, 3);
    }
}

static unsigned spread(const uint8_t *image, unsigned base)
{
    unsigned first = HEIGHT, last = 0;
    for (unsigned x = 110; x < WIDTH - 110; x += 8) {
        unsigned y = base - 18;
        while (y < base + 18 && image[3 * ((size_t)y * WIDTH + x)] >= 110)
            ++y;
        assert(y < base + 18);
        if (y < first) first = y;
        if (y > last) last = y;
    }
    return last - first;
}

int main(void)
{
    size_t bytes = (size_t)WIDTH * HEIGHT * 3;
    uint8_t *source = malloc(bytes), *output = malloc(bytes);
    assert(source && output);

    // 1. Dessiner un filet ondulé en haut et des repères aux autres hauteurs.
    memset(source, 245, bytes);
    rule(source, 85);
    rule(source, 365);
    rule(source, 620);

    // 2. Aplatir le filet et vérifier que le milieu et le bas restent intacts.
    assert(book_header_dewarp(source, output, WIDTH, HEIGHT, NULL, NULL) == 1);
    assert(spread(source, 85) >= 15);
    assert(spread(output, 85) <= 3);
    assert(memcmp(source + 3 * WIDTH * 200, output + 3 * WIDTH * 200,
                  (HEIGHT - 200) * WIDTH * 3) == 0);

    // 3. Laisser intacte une page ayant un trait hors de la zone d’en-tête.
    memset(source, 245, bytes);
    rule(source, 365);
    assert(book_header_dewarp(source, output, WIDTH, HEIGHT, NULL, NULL) == 0);
    assert(memcmp(source, output, bytes) == 0);
    free(output);
    free(source);
    puts("Filet d’en-tête : redressement local, autres hauteurs préservées");
    return 0;
}
