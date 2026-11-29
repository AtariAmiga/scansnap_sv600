#include "geometric-correction/geometric-correction.h"
#include "rgb-alignment/rgb-alignment.h"
#include "geometry-profile.h"

#include <stdio.h>
#include <stdlib.h>

int main(void)
{
    /* Extend the calibration mapping past the reference grid because the
     * normal SANE crop can cut off a book's top and outer corners. */
    enum { LEFT = 1800, TOP = 650, WIDTH = GEOMETRY_WIDTH + 2 * LEFT,
           HEIGHT = GEOMETRY_HEIGHT + TOP + 250 };
    uint8_t *rgb = geometry_read_ppm(stdin);
    ChromaticAlignment alignment;
    if (!rgb || chromatic_align(rgb, GEOMETRY_SOURCE_WIDTH, GEOMETRY_SOURCE_HEIGHT, &alignment)) {
        free(rgb);
        fputs("Entrée attendue : capture brute du SV600 au format PPM P6.\n", stderr);
        return 1;
    }
    uint8_t row[WIDTH * 3];
    int failed = printf("P6\n%d %d\n255\n", WIDTH, HEIGHT) < 0;
    for (int y = 0; y < HEIGHT && !failed; ++y) {
        for (int x = 0; x < WIDTH; ++x) {
            double sx, sy;
            geometry_source_point(&sv600_calibration, x - LEFT, y - TOP, &sx, &sy);
            for (int c = 0; c < 3; ++c)
                row[3 * x + c] = 0;
            if (sx < 0 || sy < 0 || sx >= GEOMETRY_SOURCE_WIDTH - 1 ||
                sy >= GEOMETRY_SOURCE_HEIGHT - 1)
                continue;
            int ix = (int)sx, iy = (int)sy;
            double fx = sx - ix, fy = sy - iy;
            const uint8_t *a = rgb + 3 * ((size_t)iy * GEOMETRY_SOURCE_WIDTH + ix);
            const uint8_t *b = a + 3 * GEOMETRY_SOURCE_WIDTH;
            for (int c = 0; c < 3; ++c)
                row[3 * x + c] = (uint8_t)((1 - fy) * ((1 - fx) * a[c] + fx * a[c + 3]) +
                                                  fy * ((1 - fx) * b[c] + fx * b[c + 3]) + 0.5);
        }
        failed = fwrite(row, 1, sizeof row, stdout) != sizeof row;
    }
    free(rgb);
    return failed || fflush(stdout) == EOF;
}
