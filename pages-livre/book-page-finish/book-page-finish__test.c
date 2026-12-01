#include "book-page-finish.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = 384, HEIGHT = 256 };

static uint8_t *pixel(uint8_t *image, unsigned x, unsigned y)
{
    return image + 3 * ((size_t)y * WIDTH + x);
}

int main(void)
{
    size_t bytes = (size_t)WIDTH * HEIGHT * 3;
    uint8_t *soft = malloc(bytes), *sharp = malloc(bytes);
    assert(soft && sharp);

    // 1. Construire du papier teinté et inégalement éclairé, de l’encre et des bords flous.
    for (unsigned y = 0; y < HEIGHT; ++y) {
        for (unsigned x = 0; x < WIDTH; ++x) {
            uint8_t *p = pixel(soft, x, y);
            unsigned base = 171 + x * 53 / WIDTH;
            p[0] = base + 13;
            p[1] = base + 3;
            p[2] = base - 18;
        }
    }
    const uint8_t red[] = {145, 41, 28}, blue[] = {34, 86, 155};
    for (unsigned y = 41; y < 58; ++y) {
        for (unsigned x = 75; x < 111; ++x)
            memcpy(pixel(soft, x, y), red, 3);
        for (unsigned x = 270; x < 306; ++x)
            memcpy(pixel(soft, x, y), blue, 3);
    }
    for (unsigned y = 100; y < 156; ++y) {
        for (unsigned x = 149; x < 178; ++x) {
            unsigned gray = x < 152 ? 172 - (x - 149) * 55 : 18;
            memset(pixel(soft, x, y), gray, 3);
        }
    }
    memcpy(sharp, soft, bytes);

    // 2. Comparer les mêmes niveaux avec et sans accentuation.
    assert(book_page_finish(soft, WIDTH, HEIGHT, (BookFinish){0, 43, 246, 0.8}) == 0);
    assert(book_page_finish(sharp, WIDTH, HEIGHT, (BookFinish){0.75, 43, 246, 0.8}) == 0);
    assert(pixel(sharp, 149, 128)[1] > pixel(soft, 149, 128)[1]);
    assert(pixel(sharp, 151, 128)[1] < pixel(soft, 151, 128)[1]);

    // 3. Vérifier le blanc en zone sombre, le noir et les encres de couleur.
    uint8_t *paper = pixel(sharp, 35, 202);
    assert(paper[0] > 240 && paper[1] > 240 && paper[2] > 240);
    const uint8_t *black = pixel(sharp, 161, 128);
    assert(black[0] < 5 && black[1] < 5 && black[2] < 5);
    const uint8_t *r = pixel(sharp, 92, 48), *b = pixel(sharp, 288, 48);
    assert(r[0] > r[1] + 50 && r[0] > r[2] + 50);
    assert(b[2] > b[0] + 60 && b[2] > b[1] + 40);
    free(sharp);
    free(soft);
    puts("Finition : netteté, papier, encre noire et couleurs conformes");
    return 0;
}
