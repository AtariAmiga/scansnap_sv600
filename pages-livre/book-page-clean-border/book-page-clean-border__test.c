#include "book-page-clean-border.h"

#include <assert.h>
#include <string.h>

int main(void)
{
    enum { WIDTH = 11, HEIGHT = 8, MARGIN = 2 };
    uint8_t original[WIDTH * HEIGHT * 3], cleaned[sizeof original];

    // 1. Créer une image RVB colorée jusque dans ses coins.
    for (unsigned i = 0; i < sizeof original; ++i)
        original[i] = i % 251;
    memcpy(cleaned, original, sizeof original);

    // 2. Vérifier la largeur exacte des quatre bandes et préserver le centre.
    assert(book_page_clean_border(cleaned, WIDTH, HEIGHT, MARGIN) == 0);
    for (unsigned y = 0; y < HEIGHT; ++y) {
        for (unsigned x = 0; x < WIDTH; ++x) {
            int border = x < MARGIN || x >= WIDTH - MARGIN ||
                         y < MARGIN || y >= HEIGHT - MARGIN;
            unsigned offset = (y * WIDTH + x) * 3;
            for (unsigned c = 0; c < 3; ++c)
                assert(cleaned[offset + c] == (border ? 255 : original[offset + c]));
        }
    }

    // 3. Accepter une marge nulle et rejeter une marge qui efface toute la page.
    memcpy(cleaned, original, sizeof original);
    assert(book_page_clean_border(cleaned, WIDTH, HEIGHT, 0) == 0);
    assert(book_page_clean_border(cleaned, WIDTH, HEIGHT, HEIGHT / 2) == -1);
    assert(memcmp(cleaned, original, sizeof original) == 0);
    return 0;
}
