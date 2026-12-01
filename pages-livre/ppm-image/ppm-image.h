#ifndef SV600_PPM_IMAGE_H
#define SV600_PPM_IMAGE_H

#include <stdint.h>
#include <stdio.h>

uint8_t *ppm_read(FILE *file, unsigned *width, unsigned *height);
int ppm_write(const char *path, const uint8_t *rgb, unsigned width, unsigned height,
              size_t stride);

#endif
