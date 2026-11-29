#ifndef SV600_GEOMETRY_H
#define SV600_GEOMETRY_H

#include <stdio.h>
#include <stdint.h>

enum {
    GEOMETRY_SOURCE_WIDTH = 5572,
    GEOMETRY_SOURCE_HEIGHT = 4352,
    GEOMETRY_GRID_COLUMNS = 10,
    GEOMETRY_VERTICAL_ROWS = 8,
    GEOMETRY_HORIZONTAL_ROWS = 7,
    GEOMETRY_CELL = 590,
    GEOMETRY_WIDTH = 9 * GEOMETRY_CELL + 1,
    GEOMETRY_HEIGHT = 6 * GEOMETRY_CELL + 1
};

typedef struct {
    double vertical[GEOMETRY_VERTICAL_ROWS][GEOMETRY_GRID_COLUMNS];
    double horizontal[GEOMETRY_HORIZONTAL_ROWS][2];
} Geometry;

int geometry_calibrate(Geometry *map, const uint8_t *rgb);
/* The calibration extrapolates outside the reference grid. Callers using
 * that region must check the resulting source coordinates before sampling. */
void geometry_source_point(const Geometry *map, double x, double y, double *sx, double *sy);
void geometry_render_row(const Geometry *map, const uint8_t *rgb, int y,
                         uint8_t row[GEOMETRY_WIDTH * 3]);
int geometry_render(const Geometry *map, const uint8_t *rgb, FILE *output);
int geometry_sharpness(const Geometry *map, const uint8_t *rgb, unsigned column,
                       double *median, unsigned *samples);
uint8_t *geometry_read_ppm(FILE *input);

#endif
