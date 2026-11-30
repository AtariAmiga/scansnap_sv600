#include "rgb-alignment.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = 320, HEIGHT = 520 };
static uint8_t rgb[WIDTH * HEIGHT * 3];

static unsigned tone(int x, int y)
{
    int horizontal = x > 25 && x < 285 && (y % 31 == 10 || y % 31 == 11);
    int vertical = y > 20 && y < 500 && x % 47 < 3 && y % 19 > 4;
    return horizontal || vertical ? 16 : 234;
}

static unsigned differences(void)
{
    unsigned error = 0;
    for (int y = 15; y < HEIGHT - 15; ++y) {
        for (int x = 15; x < WIDTH - 15; ++x) {
            const uint8_t *p = rgb + 3 * (y * WIDTH + x);
            error += abs(p[0] - p[1]) + abs(p[2] - p[1]);
        }
    }
    return error;
}

int main(void)
{
    // 1. Créer des traits noirs dont le rouge et le bleu sont décalés du vert.
    for (int y = 0; y < HEIGHT; ++y) {
        for (int x = 0; x < WIDTH; ++x) {
            uint8_t *p = rgb + 3 * (y * WIDTH + x);
            p[0] = tone(x - 1, y - 4);
            p[1] = tone(x, y);
            p[2] = tone(x + 1, y + 3);
        }
    }
    unsigned before = differences();
    ChromaticAlignment alignment;

    // 2. Recaler les canaux et vérifier que les franges diminuent d’au moins 80 %.
    if (chromatic_align(rgb, WIDTH, HEIGHT, &alignment) ||
        alignment.measured[0] < 6 || alignment.measured[1] < 6 ||
        !before || differences() > before / 5)
        return 1;

    // 3. Vérifier qu’une couleur uniforme reste inchangée faute de détails à recaler.
    static const uint8_t color[] = {210, 70, 120};
    for (size_t i = 0; i < sizeof rgb; i += 3)
        memcpy(rgb + i, color, 3);
    if (chromatic_align(rgb, WIDTH, HEIGHT, &alignment) ||
        alignment.measured[0] || alignment.measured[1])
        return 1;
    for (size_t i = 0; i < sizeof rgb; i += 3)
        if (memcmp(rgb + i, color, 3))
            return 1;

    puts("Recalage RVB : franges réduites et couleur uniforme préservée");
    return 0;
}
