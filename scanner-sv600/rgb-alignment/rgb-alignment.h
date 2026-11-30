#ifndef SV600_CHROMATIC_H
#define SV600_CHROMATIC_H

#include <stdint.h>

enum { CHROMATIC_BANDS = 8 };

typedef struct {
    double dx[2][CHROMATIC_BANDS];
    double dy[2][CHROMATIC_BANDS];
    unsigned measured[2];
} ChromaticAlignment;

/* Recalage des canaux rouge et bleu sur le canal vert, en place. */
int chromatic_align(uint8_t *rgb, unsigned width, unsigned height, ChromaticAlignment *alignment);

#endif
