#include "scanner/scanner.h"
#include "usb/usb.h"
#include "sane.h"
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
    int cancel_expected = argc == 2 && !strcmp(argv[1], "--cancelled");
    SANE_Handle handle;
    SANE_Parameters parameters;
    require(sane_sv600_open("usb", &handle) == SANE_STATUS_GOOD, "ouverture");

    // 2. Vérifier le format de l’image et démarrer le balayage.
    require(sane_sv600_get_parameters(handle, &parameters) == SANE_STATUS_GOOD &&
            parameters.format == SANE_FRAME_RGB && parameters.depth == 8 &&
            parameters.last_frame && parameters.pixels_per_line == 5572 &&
            parameters.bytes_per_line == 16716 && parameters.lines == 4352, "format");
    require(sane_sv600_start(handle) == SANE_STATUS_GOOD, "démarrage");

    // 3. Lire le raster par morceaux et vérifier chaque octet.
    size_t received = 0;
    SANE_Byte data[4093];
    SANE_Int length;
    SANE_Status status;
    while ((status = sane_sv600_read(handle, data, sizeof data, &length)) == SANE_STATUS_GOOD) {
        require(length > 0 && (size_t)length <= sizeof data, "longueur de lecture");
        for (int i = 0; i < length; ++i) {
            size_t offset = (received + i) % 133728;
            require(data[i] == (uint8_t)(offset * 13u + 71u), "décalage des pixels");
        }
        received += length;
    }

    // 4. Vérifier l’annulation ou la fin du raster selon le scénario.
    if (cancel_expected) {
        require(status == SANE_STATUS_CANCELLED && length == 0 &&
                received > 0 && received < 72748032, "annulation pendant le raster");
        require(sane_sv600_read(handle, data, sizeof data, &length) == SANE_STATUS_CANCELLED &&
                length == 0, "une lecture ultérieure suit l’annulation");
    } else {
        require(status == SANE_STATUS_EOF && length == 0 && received == 72748032, "fin de raster");
    }
    // 5. Fermer le scanner et afficher le résultat.
    sane_sv600_close(handle);
    puts(cancel_expected ? "Rejeu SANE : annulation Stop conforme" :
                           "Rejeu SANE : image complète et fin de flux conformes");
    return 0;
}
