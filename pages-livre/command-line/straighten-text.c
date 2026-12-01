#include "book-header-dewarp/book-header-dewarp.h"
#include "book-text-dewarp/book-text-dewarp.h"
#include "ppm-image/ppm-image.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    FILE *svg;
    int header;
} Trace;

static void trace_reference(void *context, const double *x, const double *y,
                            unsigned count, double target, int rule)
{
    Trace *trace = context;
    FILE *svg = trace->svg;
    fprintf(svg, "<polyline data-type=\"%s\" data-cible=\"%.2f\" fill=\"none\" stroke=\"%s\" "
                 "stroke-width=\"3\" stroke-opacity=\"0.85\" points=\"",
            rule ? "trait" : "texte", target, rule ? "#ed684c" : "#10b59d");
    for (unsigned i = 0; i < count; ++i)
        fprintf(svg, "%.2f,%.2f ", x[i], y[i]);
    fputs("\"/>\n", svg);
    if (trace->header)
        fprintf(svg, "<path d=\"M %.2f %.2f H %.2f\" fill=\"none\" "
                     "stroke=\"#f46048\" stroke-width=\"2\" stroke-dasharray=\"12 8\"/>\n",
                x[0], target, x[count - 1]);
}

static void trace_header(void *context, const double *x, const double *y,
                         unsigned count, double target)
{
    trace_reference(context, x, y, count, target, 1);
}

int main(int argc, char **argv)
{
    const char *program = argv[0];
    int header = argc > 1 && !strcmp(argv[1], "--entete");
    int rules = argc > 1 && !strcmp(argv[1], "--lignes");
    if (header || rules) {
        --argc;
        ++argv;
    }
    if (argc != 3 && argc != 4) {
        fprintf(stderr, "Usage : %s [--entete|--lignes] PAGE.ppm SORTIE.ppm [LIGNES.svg]\n", program);
        return 2;
    }
    FILE *input = fopen(argv[1], "rb");
    if (!input) {
        perror(argv[1]);
        return 1;
    }
    unsigned width, height;
    uint8_t *source = ppm_read(input, &width, &height);
    fclose(input);
    if (!source) {
        fprintf(stderr, "PPM invalide : %s\n", argv[1]);
        return 1;
    }
    uint8_t *output = malloc((size_t)width * height * 3);
    FILE *svg = argc == 4 ? fopen(argv[3], "wx") : NULL;
    if (!output || (argc == 4 && !svg)) {
        if (svg) {
            fclose(svg);
            remove(argv[3]);
        }
        free(source);
        free(output);
        return 1;
    }
    if (svg)
        fprintf(svg, "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%u\" height=\"%u\" "
                     "viewBox=\"0 0 %u %u\">\n", width, height, width, height);
    Trace trace = {svg, header};
    int count = header ? book_header_dewarp(source, output, width, height,
                                            svg ? trace_header : NULL, &trace)
                       : book_text_dewarp(source, output, width, height, rules,
                                         svg ? trace_reference : NULL, &trace);
    free(source);
    int failed = count < 0;
    if (svg) {
        int error = fputs("</svg>\n", svg) == EOF || ferror(svg);
        failed |= fclose(svg) == EOF || error;
        if (failed)
            remove(argv[3]);
    }
    if (!failed)
        failed = ppm_write(argv[2], output, width, height, (size_t)width * 3) != 0;
    free(output);
    if (!failed) {
        if (header)
            fprintf(stderr, "%s : %s\n", argv[1], count ? "filet d’en-tête retenu" : "aucun filet d’en-tête retenu");
        else
            fprintf(stderr, "%s : %d %s\n", argv[1], count,
                    rules ? "repères horizontaux utilisés" : "lignes de texte utilisées");
    }
    return failed;
}
