#include "book-page-split/book-page-split.h"
#include "book-page-dewarp/book-page-dewarp.h"
#include "rgb-alignment/rgb-alignment.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int header_field(FILE *file)
{
    int byte;
    while ((byte = fgetc(file)) != EOF) {
        if (byte == '#') {
            while ((byte = fgetc(file)) != EOF && byte != '\n') {}
        } else if (!isspace(byte)) {
            return ungetc(byte, file) != EOF;
        }
    }
    return 0;
}

static uint8_t *read_ppm(FILE *file, unsigned *width, unsigned *height)
{
    if (fgetc(file) != 'P' || fgetc(file) != '6')
        return NULL;
    unsigned maximum;
    if (!header_field(file) || fscanf(file, "%u", width) != 1 ||
        !header_field(file) || fscanf(file, "%u", height) != 1 ||
        !header_field(file) || fscanf(file, "%u", &maximum) != 1 ||
        !isspace(fgetc(file)) || maximum != 255 ||
        *width > 20000 || *height > 20000 || !*width || !*height)
        return NULL;
    size_t bytes = (size_t)*width * *height * 3;
    uint8_t *rgb = malloc(bytes);
    if (rgb && fread(rgb, 1, bytes, file) != bytes) {
        free(rgb);
        return NULL;
    }
    return rgb;
}

static int save_ppm(const char *path, const uint8_t *rgb, unsigned width, BookPage page,
                    int align_rgb)
{
    unsigned columns = page.right - page.left;
    unsigned rows = page.bottom - page.top;
    size_t stride = (size_t)columns * 3;
    size_t bytes = stride * rows;
    uint8_t *crop = malloc(bytes);
    if (!crop)
        return -1;
    for (unsigned y = 0; y < rows; ++y)
        memcpy(crop + y * stride,
               rgb + 3 * ((size_t)(page.top + y) * width + page.left), stride);
    ChromaticAlignment alignment;
    if (align_rgb && chromatic_align(crop, columns, rows, &alignment)) {
        free(crop);
        fprintf(stderr, "Impossible de recaler les canaux pour %s.\n", path);
        return -1;
    }

    FILE *file = fopen(path, "wbx");
    if (!file) {
        perror(path);
        free(crop);
        return -1;
    }
    int failed = fprintf(file, "P6\n%u %u\n255\n", columns, rows) < 0 ||
                 fwrite(crop, 1, bytes, file) != bytes;
    free(crop);
    if (fclose(file) == EOF)
        failed = 1;
    if (failed)
        remove(path);
    else if (align_rgb)
        fprintf(stderr, "%s : recalage vérifié sur %u bandes rouges et %u bandes bleues\n",
                path, alignment.measured[0], alignment.measured[1]);
    return failed ? -1 : 0;
}

int main(int argc, char **argv)
{
    const char *program = argv[0];
    int dewarp = 0, align_rgb = 1;
    while (argc > 4) {
        if (!strcmp(argv[1], "--dewarp"))
            dewarp = 1;
        else if (!strcmp(argv[1], "--no-rgb"))
            align_rgb = 0;
        else
            break;
        --argc;
        ++argv;
    }
    if (argc != 4 || !strcmp(argv[2], argv[3])) {
        fprintf(stderr, "Usage : %s [--dewarp] [--no-rgb] DOUBLE-PAGE.ppm GAUCHE.ppm DROITE.ppm\n", program);
        return 2;
    }
    FILE *file = fopen(argv[1], "rb");
    if (!file) {
        perror(argv[1]);
        return 1;
    }
    unsigned width, height;
    uint8_t *rgb = read_ppm(file, &width, &height);
    fclose(file);
    BookPage pages[2];
    if (!rgb || book_find_pages(rgb, width, height, pages)) {
        fprintf(stderr, "Impossible de détecter deux pages claires et leur reliure.\n");
        free(rgb);
        return 1;
    }

    unsigned source_spine = pages[1].left, source_width = width;
    if (dewarp) {
        ChromaticAlignment alignment;
        if (align_rgb && chromatic_align(rgb, width, height, &alignment)) {
            free(rgb);
            return 1;
        }
        align_rgb = 0;
        BookSpread spread;
        int result = book_spread_dewarp(rgb, width, height, pages, &spread);
        if (result < 0) {
            free(rgb);
            fprintf(stderr, "Impossible de redresser la double page.\n");
            return 1;
        }
        if (result > 0) {
            free(rgb);
            rgb = spread.pixels;
            width = spread.width;
            pages[0] = (BookPage){0, 0, spread.spine, spread.height};
            pages[1] = (BookPage){spread.spine, 0, spread.width, spread.height};
        } else {
            fprintf(stderr, "Recadrage seul : contours insuffisants pour redresser la double page.\n");
        }
    }

    int failed = save_ppm(argv[2], rgb, width, pages[0], align_rgb);
    if (!failed && save_ppm(argv[3], rgb, width, pages[1], align_rgb)) {
        remove(argv[2]);
        failed = 1;
    }
    free(rgb);
    if (failed)
        return 1;
    fprintf(stderr, "Reliure détectée à x=%u sur %u pixels\n", source_spine, source_width);
    return 0;
}
