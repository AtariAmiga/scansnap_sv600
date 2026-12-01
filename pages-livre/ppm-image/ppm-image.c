#include "ppm-image.h"

#include <ctype.h>
#include <stdlib.h>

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

uint8_t *ppm_read(FILE *file, unsigned *width, unsigned *height)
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

int ppm_write(const char *path, const uint8_t *rgb, unsigned width, unsigned height,
              size_t stride)
{
    FILE *file = fopen(path, "wbx");
    if (!file) {
        perror(path);
        return -1;
    }
    int failed = fprintf(file, "P6\n%u %u\n255\n", width, height) < 0;
    for (unsigned y = 0; y < height && !failed; ++y)
        failed = fwrite(rgb + y * stride, 3, width, file) != width;
    if (fclose(file) == EOF)
        failed = 1;
    if (failed)
        remove(path);
    return failed ? -1 : 0;
}
