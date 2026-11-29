#include "book/book.h"
#include "chromatic/chromatic.h"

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

static int save_ppm(const char *path, const uint8_t *rgb, unsigned width, BookPage page)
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
    if (chromatic_align(crop, columns, rows, &alignment)) {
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
    else
        fprintf(stderr, "%s : recalage vérifié sur %u bandes rouges et %u bandes bleues\n",
                path, alignment.measured[0], alignment.measured[1]);
    return failed ? -1 : 0;
}

int main(int argc, char **argv)
{
    if (argc != 4 || !strcmp(argv[2], argv[3])) {
        fprintf(stderr, "Usage : %s DOUBLE-PAGE.ppm GAUCHE.ppm DROITE.ppm\n", argv[0]);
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

    int failed = save_ppm(argv[2], rgb, width, pages[0]);
    if (!failed && save_ppm(argv[3], rgb, width, pages[1])) {
        remove(argv[2]);
        failed = 1;
    }
    free(rgb);
    if (failed)
        return 1;
    fprintf(stderr, "Reliure détectée à x=%u sur %u pixels\n", pages[0].right, width);
    return 0;
}
