#include "geometric-correction.h"

#include <stdlib.h>
#include <string.h>

static void check(int ok, const char *message)
{
    if (!ok) {
        fprintf(stderr, "Correction géométrique : %s\n", message);
        exit(1);
    }
}

static int chroma(FILE *image, long start, int x, int y)
{
    uint8_t rgb[3];
    long offset = start + 3L * (y * (long)GEOMETRY_WIDTH + x);
    check(fseek(image, offset, SEEK_SET) == 0 && fread(rgb, 1, 3, image) == 3,
          "pixel absent dans le PPM corrigé");
    return rgb[0] + rgb[1] - 2 * rgb[2];
}

static int check_line(FILE *image, long start, int x, int y, int horizontal)
{
    int best = -100000;
    int position = 0;
    for (int delta = -35; delta <= 35; ++delta) {
        int score = 0;
        for (int along = -36; along <= 36; along += 3)
            score += chroma(image, start, x + (horizontal ? along : delta),
                            y + (horizontal ? delta : along));
        if (score > best) {
            best = score;
            position = delta;
        }
    }
    if (abs(position) > 16) {
        fprintf(stderr, "Écart de %d px à l’emplacement %d,%d\n", position, x, y);
        check(0, "ligne hors de la tolérance de 16 pixels");
    }
    return abs(position);
}

int main(void)
{
    // 1. Lire la mire brute et calculer la correction à partir de ses pixels.
    uint8_t *rgb = geometry_read_ppm(stdin);
    check(rgb != NULL, "mire brute absente ou invalide");
    Geometry map;
    check(geometry_calibrate(&map, rgb) == 0, "quadrillage non reconnu");

    // 2. Vérifier que la correction compense une variation de largeur avec la hauteur.
    double tl, tr, bl, br, vertical;
    geometry_source_point(&map, 0, 0, &tl, &vertical);
    geometry_source_point(&map, GEOMETRY_WIDTH - 1, 0, &tr, &vertical);
    geometry_source_point(&map, 0, GEOMETRY_HEIGHT - 1, &bl, &vertical);
    geometry_source_point(&map, GEOMETRY_WIDTH - 1, GEOMETRY_HEIGHT - 1, &br, &vertical);
    check((tr - tl) - (br - bl) > 1300, "le resserrement de la mire est perdu");

    // 3. Générer l’image corrigée et vérifier ses dimensions et sa taille.
    FILE *image = tmpfile();
    check(image && geometry_render(&map, rgb, image) == 0, "échec du rendu de la mire");
    free(rgb);
    rewind(image);
    char header[32], expected[32];
    snprintf(expected, sizeof expected, "P6\n%d %d\n255\n", GEOMETRY_WIDTH, GEOMETRY_HEIGHT);
    size_t header_size = strlen(expected);
    check(fread(header, 1, header_size, image) == header_size &&
          memcmp(header, expected, header_size) == 0, "dimensions du PPM");
    check(fseek(image, 0, SEEK_END) == 0 &&
          ftell(image) == (long)header_size + 3L * GEOMETRY_WIDTH * GEOMETRY_HEIGHT,
          "nombre d’octets du raster");

    // 4. Vérifier les lignes aux emplacements intermédiaires du quadrillage corrigé.
    static const int columns[] = {1, 3, 6, 8};
    static const int between_rows[] = {410, 1000, 1560, 2180, 2710, 3300};
    int maximum = 0;
    for (unsigned i = 0; i < sizeof columns / sizeof *columns; ++i)
        for (unsigned j = 0; j < sizeof between_rows / sizeof *between_rows; ++j) {
            int error = check_line(image, (long)header_size, columns[i] * GEOMETRY_CELL, between_rows[j], 0);
            if (error > maximum)
                maximum = error;
        }
    for (int row = 1; row <= 5; ++row)
        for (int x = 410; x < GEOMETRY_WIDTH - 300; x += GEOMETRY_CELL) {
            int error = check_line(image, (long)header_size, x, row * GEOMETRY_CELL, 1);
            if (error > maximum)
                maximum = error;
        }
    fclose(image);
    printf("Mire brute : écart maximal de %d px sur les positions contrôlées\n", maximum);
    return 0;
}
