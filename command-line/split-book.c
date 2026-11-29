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



typedef struct {
    FILE *file;
    double outer[2][2][2];
    double inner[2][2][2];
} ContourPlot;

static void trace_curve(void *context, unsigned side, unsigned level,
                        const double *x, const double *y, unsigned count)
{
    ContourPlot *plot = context;
    int border = level == 0 || level == BOOK_TRACE_STEPS;
    const char *color = border ? (side ? "#ff654d" : "#ffa020") :
                                 (side ? "#569fff" : "#00dff4");
    fprintf(plot->file, "<polyline fill=\"none\" stroke=\"%s\" stroke-width=\"%u\" points=\"",
            color, border ? 20u : 11u);
    for (unsigned i = 0; i < count; ++i)
        fprintf(plot->file, "%.2f,%.2f ", x[i], y[i]);
    fputs("\"/>\n", plot->file);
    if (border) {
        unsigned end = level != 0;
        unsigned outside = side ? count - 1 : 0;
        unsigned inside = side ? 0 : count - 1;
        plot->outer[side][end][0] = x[outside];
        plot->outer[side][end][1] = y[outside];
        plot->inner[side][end][0] = x[inside];
        plot->inner[side][end][1] = y[inside];
    }
}

static int finish_plot(ContourPlot *plot)
{
    for (unsigned side = 0; side < 2; ++side) {
        const double *top = plot->outer[side][0], *bottom = plot->outer[side][1];
        fprintf(plot->file, "<path fill=\"none\" stroke=\"#8dfa55\" stroke-width=\"20\" "
                "d=\"M %.2f %.2f L %.2f %.2f\"/>\n", top[0], top[1], bottom[0], bottom[1]);
    }
    fprintf(plot->file, "<path fill=\"none\" stroke=\"#fff061\" stroke-width=\"19\" "
            "stroke-dasharray=\"56 34\" d=\"M %.2f %.2f L %.2f %.2f\"/>\n",
            plot->inner[0][0][0], (plot->inner[0][0][1] + plot->inner[1][0][1]) / 2,
            plot->inner[0][1][0], (plot->inner[0][1][1] + plot->inner[1][1][1]) / 2);
    int failed = fputs("</svg>\n", plot->file) == EOF || ferror(plot->file);
    return fclose(plot->file) == EOF || failed;
}
int main(int argc, char **argv)
{
    const char *program = argv[0];
    int dewarp = 0, align_rgb = 1;
    const char *contour_path = NULL;
    while (argc > 4) {
        if (!strcmp(argv[1], "--dewarp"))
            dewarp = 1;
        else if (!strcmp(argv[1], "--no-rgb"))
            align_rgb = 0;
        else if (argc > 5 && !strcmp(argv[1], "--contours") && !contour_path) {
            contour_path = argv[2];
            --argc;
            ++argv;
        } else
            break;
        --argc;
        ++argv;
    }
    if (argc != 4 || !strcmp(argv[2], argv[3]) ||
        (contour_path && (!dewarp || !strcmp(contour_path, argv[2]) || !strcmp(contour_path, argv[3])))) {
        fprintf(stderr, "Usage : %s [--dewarp] [--no-rgb] [--contours TRACE.svg] DOUBLE-PAGE.ppm GAUCHE.ppm DROITE.ppm\n", program);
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
        ContourPlot plot = {0};
        if (contour_path) {
            plot.file = fopen(contour_path, "wx");
            if (!plot.file) {
                perror(contour_path);
                free(rgb);
                return 1;
            }
            fprintf(plot.file, "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 %u %u\">\n", width, height);
        }
        int result = book_spread_dewarp(rgb, width, height, pages, &spread,
                                        plot.file ? trace_curve : NULL, &plot);
        if (plot.file) {
            if (result <= 0) {
                fclose(plot.file);
                remove(contour_path);
            } else if (finish_plot(&plot)) {
                remove(contour_path);
                free(spread.pixels);
                free(rgb);
                return 1;
            }
        }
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
