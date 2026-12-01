#include "book-page-clean-background/book-page-clean-background.h"
#include "book-page-clean-border/book-page-clean-border.h"
#include "book-page-finish/book-page-finish.h"
#include "ppm-image/ppm-image.h"

#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    BookFinish settings = {0.7, 42, 248, 0};
    int border = argc == 5 && !strcmp(argv[1], "--bord");
    int background = argc == 5 && !strcmp(argv[1], "--morpho");
    unsigned pixels = 0;
    if (border || background) {
        char *end;
        unsigned long value = strtoul(argv[2], &end, 10);
        if (argv[2][0] < '0' || argv[2][0] > '9' || *end || value > (border ? 20000u : 128u)) {
            fputs("Taille invalide. Indiquez un nombre entier de pixels.\n", stderr);
            return 2;
        }
        pixels = (unsigned)value;
    } else if (argc != 4) {
        fprintf(stderr, "Usage : %s doux|equilibre|fort|papier PAGE.ppm SORTIE.ppm\n"
                        "        %s --bord MARGE_PX PAGE.ppm SORTIE.ppm\n"
                        "        %s --morpho RAYON_PX PAGE.ppm SORTIE.ppm\n", argv[0], argv[0], argv[0]);
        return 2;
    } else if (!strcmp(argv[1], "doux"))
        settings = (BookFinish){0.42, 27, 252, 0};
    else if (!strcmp(argv[1], "fort"))
        settings = (BookFinish){1.05, 57, 242, 0};
    else if (!strcmp(argv[1], "papier"))
        settings = (BookFinish){0.75, 43, 246, 0.80};
    else if (strcmp(argv[1], "equilibre")) {
        fprintf(stderr, "Réglage inconnu : %s\n", argv[1]);
        return 2;
    }
    const char *input_path = argv[argc - 2];
    FILE *input = fopen(input_path, "rb");
    if (!input) {
        perror(input_path);
        return 1;
    }
    unsigned width, height;
    uint8_t *rgb = ppm_read(input, &width, &height);
    fclose(input);
    if (!rgb) {
        fprintf(stderr, "Impossible de traiter %s.\n", input_path);
        return 1;
    }
    int failed;
    if (border)
        failed = book_page_clean_border(rgb, width, height, pixels);
    else if (background)
        failed = book_page_clean_background(rgb, width, height, pixels);
    else
        failed = book_page_finish(rgb, width, height, settings);
    if (failed)
        fprintf(stderr, "Impossible de traiter %s.\n", input_path);
    else
        failed = ppm_write(argv[argc - 1], rgb, width, height, (size_t)width * 3);
    free(rgb);
    return failed != 0;
}
