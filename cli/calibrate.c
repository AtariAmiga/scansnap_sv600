#include "geometry/geometry.h"

#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    if (argc != 2 && argc != 3) {
        fprintf(stderr, "Usage : %s MIRE.ppm [IMAGE.ppm] > image-redressee.ppm\n", argv[0]);
        return 2;
    }

    FILE *mire = fopen(argv[1], "rb");
    if (!mire) {
        perror(argv[1]);
        return 1;
    }
    uint8_t *rgb = geometry_read_ppm(mire);
    fclose(mire);
    Geometry map;
    if (!rgb || geometry_calibrate(&map, rgb)) {
        fprintf(stderr, "Impossible de lire la mire ou de repérer le quadrillage.\n");
        free(rgb);
        return 1;
    }

    static const unsigned columns[] = {1, 4, 8};
    static const char *zones[] = {"bord gauche", "centre", "bord droit"};
    for (unsigned i = 0; i < sizeof columns / sizeof *columns; ++i) {
        double median;
        unsigned samples;
        if (geometry_sharpness(&map, rgb, columns[i], &median, &samples)) {
            fprintf(stderr, "%s : trop peu de profils exploitables\n", zones[i]);
        } else {
            fprintf(stderr, "%s : %.2f pixels bruts (%u profils)\n", zones[i], median, samples);
        }
    }

    if (argc == 3) {
        free(rgb);
        FILE *image = fopen(argv[2], "rb");
        if (!image) {
            perror(argv[2]);
            return 1;
        }
        rgb = geometry_read_ppm(image);
        fclose(image);
    }
    int failed = !rgb || geometry_render(&map, rgb, stdout);
    free(rgb);
    return failed;
}
