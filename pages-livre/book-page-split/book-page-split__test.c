#include "book-page-split.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = 600, HEIGHT = 560, LEFT = 72, RIGHT = 548, TOP = 48, BOTTOM = 450, SPINE = 330 };

static uint8_t rgb[WIDTH * HEIGHT * 3];

static void draw_book(int notch)
{
    memset(rgb, 36, sizeof rgb);
    for (int x = LEFT; x < RIGHT; ++x) {
        int distance = abs(x - SPINE);
        int fold = notch && distance < 24 ? 28 - distance : 0;
        for (int y = TOP; y < BOTTOM - fold; ++y) {
            int ink = y % 26 < 4 && x % 45 < 35;
            memset(rgb + 3 * (y * WIDTH + x), ink ? 94 : 224, 3);
        }
    }
}

int main(void)
{
    // 1. Simuler un livre ouvert avec une reliure décalée du centre.
    draw_book(1);
    BookPage pages[2];

    // 2. Vérifier la séparation au pli et la conservation des bords des deux pages.
    if (book_find_pages(rgb, WIDTH, HEIGHT, pages) ||
        abs((int)pages[0].right - SPINE) > 4 ||
        pages[0].right != pages[1].left ||
        pages[0].left > LEFT || pages[1].right < RIGHT ||
        pages[0].top > TOP || pages[1].top > TOP ||
        pages[0].bottom < BOTTOM || pages[1].bottom < BOTTOM)
        return 1;

    // 3. Vérifier qu’un rectangle clair sans pli n’est pas découpé en deux.
    draw_book(0);
    if (!book_find_pages(rgb, WIDTH, HEIGHT, pages))
        return 1;

    puts("Livre : reliure décalée détectée et page unique rejetée");
    return 0;
}
