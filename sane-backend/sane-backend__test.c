#include "scanner-protocol/scanner-protocol.h"
#include "usb-transport/usb-transport.h"
#include "sane-backend.h"
#include "_testing_tools/chromatic-pattern__test.h"
#include "rgb-alignment/rgb-alignment.h"
#include "geometric-correction/geometric-correction.h"
#include "geometry-profile.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


static void require(int valid, const char *message)
{
    if (!valid) {
        fprintf(stderr, "Rejeu SANE : %s\n", message);
        exit(1);
    }
}

int main(int argc, char **argv)
{
    // 1. Choisir le scénario et ouvrir le scanner via SANE.
    int cancel_expected = 0, raw_mode = 0, rgb_only = 0, geometry_only = 0;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--cancelled"))
            cancel_expected = 1;
        else if (!strcmp(argv[i], "--raw"))
            raw_mode = 1;
        else if (!strcmp(argv[i], "--rgb-only"))
            rgb_only = 1;
        else if (!strcmp(argv[i], "--geometry-only"))
            geometry_only = 1;
        else
            require(0, "argument inconnu");
    }
    SANE_Handle handle;
    SANE_Parameters parameters;
    require(sane_sv600_open("usb", &handle) == SANE_STATUS_GOOD, "ouverture");

    // 2. Vérifier la correction par défaut ou sélectionner le raster brut.
    int geometry_option = -1, rgb_option = -1;
    const SANE_Option_Descriptor *option;
    for (int i = 0; (option = sane_sv600_get_option_descriptor(handle, i)); ++i) {
        if (!strcmp(option->name, "geometry-correction"))
            geometry_option = i;
        if (!strcmp(option->name, "rgb-alignment"))
            rgb_option = i;
    }
    SANE_Word enabled;
    require(geometry_option >= 0 &&
            sane_sv600_control_option(handle, geometry_option, SANE_ACTION_GET_VALUE,
                                     &enabled, NULL) == SANE_STATUS_GOOD &&
            enabled == SANE_TRUE, "correction active par défaut");
    require(rgb_option >= 0 &&
            sane_sv600_control_option(handle, rgb_option, SANE_ACTION_GET_VALUE,
                                     &enabled, NULL) == SANE_STATUS_GOOD &&
            enabled == SANE_TRUE, "recalage RVB actif par défaut");
    if (raw_mode || rgb_only) {
        enabled = SANE_FALSE;
        SANE_Int info = 0;
        require(sane_sv600_control_option(handle, geometry_option, SANE_ACTION_SET_VALUE,
                                         &enabled, &info) == SANE_STATUS_GOOD &&
                (info & SANE_INFO_RELOAD_PARAMS), "sélection du raster brut");
    }
    if (raw_mode || geometry_only) {
        enabled = SANE_FALSE;
        require(sane_sv600_control_option(handle, rgb_option, SANE_ACTION_SET_VALUE,
                                         &enabled, NULL) == SANE_STATUS_GOOD,
                "désactivation du recalage RVB");
    }

    // 3. Vérifier le format de l’image et démarrer le balayage.
    int width = raw_mode || rgb_only ? 5572 : 5311;
    int height = raw_mode || rgb_only ? 4352 : 3541;
    size_t row_size = (size_t)width * 3;
    require(sane_sv600_get_parameters(handle, &parameters) == SANE_STATUS_GOOD &&
            parameters.format == SANE_FRAME_RGB && parameters.depth == 8 &&
            parameters.last_frame && parameters.pixels_per_line == width &&
            parameters.bytes_per_line == width * 3 && parameters.lines == height, "format");
    require(sane_sv600_start(handle) == SANE_STATUS_GOOD, "démarrage");

    // 4. Lire de petits morceaux et vérifier les raccords entre blocs et lignes.
    uint8_t *raw = NULL;
    if (!raw_mode && !cancel_expected) {
        const size_t bytes = 72748032;
        raw = malloc(bytes);
        require(raw != NULL, "allocation du motif de référence");
        for (size_t i = 0; i < bytes; ++i)
            raw[i] = sv600_test_chromatic_pixel(i);
        if (!geometry_only) {
            ChromaticAlignment alignment;
            require(chromatic_align(raw, SV600_WIDTH, SV600_HEIGHT, &alignment) == 0 &&
                    alignment.measured[0] && alignment.measured[1] &&
                    alignment.dy[0][CHROMATIC_BANDS / 2] > 3 &&
                    alignment.dy[1][CHROMATIC_BANDS / 2] < -3,
                    "recalage RVB du raster de référence");
        }
    }
    uint8_t expected_row[GEOMETRY_WIDTH * 3];
    size_t previous_row = (size_t)-1;
    size_t received = 0;
    SANE_Byte data[4093];
    SANE_Int length;
    SANE_Status status;
    while ((status = sane_sv600_read(handle, data, sizeof data, &length)) == SANE_STATUS_GOOD) {
        require(length > 0 && (size_t)length <= sizeof data, "longueur de lecture");
        for (int i = 0; i < length; ++i) {
            size_t position = received + i;
            require(position < row_size * height, "lectures au-delà du raster");
            if (raw_mode) {
                require(data[i] == sv600_test_chromatic_pixel(position),
                        "décalage du raster brut");
            } else if (rgb_only) {
                require(raw && data[i] == raw[position], "décalage du raster recalé en RVB");
            } else {
                require(raw != NULL, "image envoyée avant validation de l’acquisition");
                size_t row = position / row_size;
                if (row != previous_row) {
                    geometry_render_row(&sv600_calibration, raw, (int)row, expected_row);
                    previous_row = row;
                }
                require(data[i] == expected_row[position % row_size], "décalage du raster corrigé");
            }
        }
        received += length;
    }

    // 5. Vérifier l’annulation ou la fin du raster selon le scénario.
    if (cancel_expected) {
        require(status == SANE_STATUS_CANCELLED && length == 0 &&
                (raw_mode ? received > 0 && received < row_size * height : received == 0),
                "annulation pendant le raster");
        require(sane_sv600_read(handle, data, sizeof data, &length) == SANE_STATUS_CANCELLED &&
                length == 0, "une lecture ultérieure suit l’annulation");
    } else {
        require(status == SANE_STATUS_EOF && length == 0 && received == row_size * height, "fin de raster");
    }
    // 6. Libérer les ressources du test.
    free(raw);
    sane_sv600_close(handle);
    puts(cancel_expected ? "Rejeu SANE : annulation Stop conforme" :
                           "Rejeu SANE : image complète et fin de flux conformes");
    return 0;
}
