#include "book-page-split/book-page-split.h"
#include "book-page-dewarp/book-page-dewarp.h"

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
    FILE *file = fopen(path, "wbx");
    if (!file) {
        perror(path);
        return -1;
    }
    int failed = fprintf(file, "P6\n%u %u\n255\n", columns, rows) < 0;
    size_t stride = (size_t)columns * 3;
    for (unsigned y = page.top; y < page.bottom && !failed; ++y) {
        const uint8_t *row = rgb + 3 * ((size_t)y * width + page.left);
        failed = fwrite(row, 1, stride, file) != stride;
    }
    if (fclose(file) == EOF)
        failed = 1;
    if (failed)
        remove(path);
    return failed ? -1 : 0;
}

static BookPage spread_frame(const BookPage pages[2], unsigned width, unsigned height,
                             unsigned padding)
{
    unsigned left = pages[0].left;
    unsigned right = pages[1].right;
    unsigned top = pages[0].top < pages[1].top ? pages[0].top : pages[1].top;
    unsigned bottom = pages[0].bottom > pages[1].bottom ? pages[0].bottom : pages[1].bottom;
    return (BookPage){
        left > padding ? left - padding : 0,
        top > padding ? top - padding : 0,
        width - right > padding ? right + padding : width,
        height - bottom > padding ? bottom + padding : height
    };
}


typedef struct {
    FILE *file;
    int show_points;
    double outer[2][2][2];
    double inner[2][2][2];
} ContourPlot;

static void trace_point(void *context, unsigned side, BookEdge edge,
                        double x, double y, int retained)
{
    ContourPlot *plot = context;
    const char *edges[] = {"haut", "bas", "lateral"};
    fprintf(plot->file, "<circle class=\"%s\" data-page=\"%s\" data-bord=\"%s\" "
            "cx=\"%.2f\" cy=\"%.2f\" r=\"%u\" "
            "fill=\"%s\" fill-opacity=\"%s\" stroke=\"#142226\" stroke-width=\"1.3\"/>\n",
            retained ? "retenu" : "ecarte", side ? "droite" : "gauche", edges[edge],
            x, y, retained ? 6u : 4u,
            retained ? "#25efdb" : "#a9adb1", retained ? "0.90" : "0.62");
}

static void trace_curve(void *context, unsigned side, unsigned level,
                        const double *x, const double *y, unsigned count)
{
    ContourPlot *plot = context;
    int border = level == 0 || level == BOOK_TRACE_STEPS;
    const char *color = border ? (side ? "#ff654d" : "#ffa020") :
                                 (side ? "#569fff" : "#00dff4");
    fprintf(plot->file, "<polyline fill=\"none\" stroke=\"%s\" stroke-width=\"%u\" "
            "stroke-opacity=\"%s\"%s points=\"",
            color, border ? 7u : 5u, border ? "0.65" : "0.36",
            border ? " stroke-dasharray=\"24 17\"" : "");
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
        fprintf(plot->file, "<path fill=\"none\" stroke=\"#8dfa55\" stroke-width=\"7\" stroke-opacity=\"0.65\" "
                "d=\"M %.2f %.2f L %.2f %.2f\"/>\n", top[0], top[1], bottom[0], bottom[1]);
    }
    fprintf(plot->file, "<path fill=\"none\" stroke=\"#fff061\" stroke-width=\"7\" stroke-opacity=\"0.65\" "
            "stroke-dasharray=\"56 34\" d=\"M %.2f %.2f L %.2f %.2f\"/>\n",
            plot->inner[0][0][0], (plot->inner[0][0][1] + plot->inner[1][0][1]) / 2,
            plot->inner[0][1][0], (plot->inner[0][1][1] + plot->inner[1][1][1]) / 2);
    if (plot->show_points) {
        for (unsigned side = 0; side < 2; ++side) {
            for (unsigned end = 0; end < 2; ++end) {
                const double *outer = plot->outer[side][end], *inner = plot->inner[side][end];
                fprintf(plot->file, "<rect class=\"ancrage\" x=\"%.2f\" y=\"%.2f\" "
                        "width=\"14\" height=\"14\" fill=\"none\" stroke=\"#fff9df\" stroke-width=\"3\"/>\n",
                        outer[0] - 7, outer[1] - 7);
                fprintf(plot->file, "<rect class=\"ancrage\" x=\"%.2f\" y=\"%.2f\" "
                        "width=\"14\" height=\"14\" fill=\"none\" stroke=\"#fff9df\" stroke-width=\"3\"/>\n",
                        inner[0] - 7, inner[1] - 7);
            }
        }
    }
    int failed = fputs("</svg>\n", plot->file) == EOF || ferror(plot->file);
    return fclose(plot->file) == EOF || failed;
}
int main(int argc, char **argv)
{
    const char *program = argv[0];
    int dewarp = 0, show_points = 0;
    unsigned arc_sides = 0;
    const char *contour_path = NULL;
    const char *crop_path = NULL;
    unsigned padding = 0;
    while (argc > 4) {
        if (!strcmp(argv[1], "--dewarp"))
            dewarp = 1;
        else if (!strcmp(argv[1], "--points"))
            show_points = 1;
        else if (!strcmp(argv[1], "--no-rgb")) {
            /* Compatible with older commands for already calibrated inputs. */
        }
        else if (argc > 5 && !strcmp(argv[1], "--arcs") && !arc_sides) {
            if (!strcmp(argv[2], "gauche") || !strcmp(argv[2], "deux"))
                arc_sides |= BOOK_ARC_LEFT;
            if (!strcmp(argv[2], "droite") || !strcmp(argv[2], "deux"))
                arc_sides |= BOOK_ARC_RIGHT;
            if (!arc_sides)
                break;
            --argc;
            ++argv;
        } else if (argc > 5 && !strcmp(argv[1], "--contours") && !contour_path) {
            contour_path = argv[2];
            --argc;
            ++argv;
        } else if (argc > 6 && !strcmp(argv[1], "--recadrage") && !crop_path) {
            char *end;
            unsigned long value = strtoul(argv[2], &end, 10);
            if (!isdigit((unsigned char)argv[2][0]) || *end || value > 20000)
                break;
            padding = (unsigned)value;
            crop_path = argv[3];
            argc -= 2;
            argv += 2;
        } else
            break;
        --argc;
        ++argv;
    }
    if (argc != 4 || !strcmp(argv[2], argv[3]) || (arc_sides && !dewarp) || (show_points && !contour_path) ||
        (contour_path && (!dewarp || !strcmp(contour_path, argv[2]) || !strcmp(contour_path, argv[3]))) ||
        (crop_path && (!strcmp(crop_path, argv[2]) || !strcmp(crop_path, argv[3]) ||
                       (contour_path && !strcmp(crop_path, contour_path))))) {
        fprintf(stderr, "Usage : %s [--dewarp] [--arcs gauche|droite|deux] [--contours TRACE.svg] [--points]\n"
                        "        [--recadrage MARGE_PX CADRE.ppm] DOUBLE-PAGE.ppm GAUCHE.ppm DROITE.ppm\n", program);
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

    BookPage frame = {0, 0, width, height};
    if (crop_path) {
        frame = spread_frame(pages, width, height, padding);
        if (save_ppm(crop_path, rgb, width, frame)) {
            free(rgb);
            return 1;
        }
    }

    unsigned source_spine = pages[1].left, source_width = width;
    if (dewarp) {
        BookSpread spread;
        ContourPlot plot = {.show_points = show_points};
        if (contour_path) {
            plot.file = fopen(contour_path, "wx");
            if (!plot.file) {
                perror(contour_path);
                free(rgb);
                return 1;
            }
            unsigned frame_width = frame.right - frame.left;
            unsigned frame_height = frame.bottom - frame.top;
            fprintf(plot.file, "<svg xmlns=\"http://www.w3.org/2000/svg\" "
                    "width=\"%u\" height=\"%u\" viewBox=\"%u %u %u %u\">\n",
                    frame_width, frame_height, frame.left, frame.top, frame_width, frame_height);
        }
        int result = book_spread_dewarp(rgb, width, height, pages, &spread, arc_sides,
                                        plot.file ? trace_curve : NULL, show_points ? trace_point : NULL, &plot);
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

    int failed = save_ppm(argv[2], rgb, width, pages[0]);
    if (!failed && save_ppm(argv[3], rgb, width, pages[1])) {
        remove(argv[2]);
        failed = 1;
    }
    free(rgb);
    if (failed)
        return 1;
    fprintf(stderr, "Reliure détectée à x=%u sur %u pixels\n", source_spine, source_width);
    return 0;
}
