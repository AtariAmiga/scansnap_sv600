#include "book-page-clean-background.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { WIDTH = 77, HEIGHT = 61 };

static uint8_t *pixel(uint8_t *rgb, unsigned x, unsigned y)
{
    return rgb + 3 * (y * WIDTH + x);
}

int main(void)
{
    uint8_t image[WIDTH * HEIGHT * 3], original[sizeof image];

    // 1. Simuler une ombre large, un trait noir fin et deux encres pâles.
    memset(image, 248, sizeof image);
    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned x = 56; x < WIDTH; ++x)
            memset(pixel(image, x, y), 235, 3);

    const uint8_t blue[] = {201, 218, 234}, red[] = {246, 220, 216};
    for (unsigned y = 12; y < 49; ++y) {
        memset(pixel(image, 62, y), 82, 3);
        memset(pixel(image, 63, y), 208, 3);
        memcpy(pixel(image, 28, y), blue, sizeof blue);
        memcpy(pixel(image, 33, y), red, sizeof red);
    }
    memcpy(original, image, sizeof image);

    // 2. Vérifier que le fond gris s’éclaircit jusqu’au bord de l’image.
    assert(book_page_clean_background(image, WIDTH, HEIGHT, 8) == 0);
    assert(pixel(image, 76, 30)[0] >= 249);
    assert(pixel(image, 71, 20)[2] >= 249);

    // 3. Conserver exactement les traits noirs, leurs contours et l’encre claire.
    for (unsigned y = 12; y < 49; ++y) {
        assert(memcmp(pixel(image, 62, y), pixel(original, 62, y), 2 * 3) == 0);
        assert(memcmp(pixel(image, 28, y), blue, sizeof blue) == 0);
        assert(memcmp(pixel(image, 33, y), red, sizeof red) == 0);
    }

    // 4. Garder les pixels pour un rayon nul et refuser un rayon hors limite.
    memcpy(image, original, sizeof image);
    assert(book_page_clean_background(image, WIDTH, HEIGHT, 0) == 0);
    assert(book_page_clean_background(image, WIDTH, HEIGHT, 129) == -1);
    assert(memcmp(image, original, sizeof image) == 0);
    puts("Morphologie : fond éclairci, contours et couleurs préservés");
    return 0;
}
