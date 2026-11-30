#define _DEFAULT_SOURCE
#include "scan-buttons.h"
#include "usb-transport/usb-transport.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    // 1. Choisir le scénario et ouvrir le périphérique de test.
    int expect_idle = argc == 3 && !strcmp(argv[2], "--expect-idle");
    if (argc != 2 && !expect_idle)
        return 2;
    int fd = sv600_open(argv[1]);
    if (fd < 0)
        return 1;
    // 2. Pour Stop, vérifier que les trois lectures ne signalent aucun appui sur Scan.
    if (expect_idle) {
        for (unsigned sample = 0; sample < 3; ++sample) {
            if (sv600_button(fd) != 0) {
                close(fd);
                return 1;
            }
        }
        close(fd);
        return 0;
    }

    // 3. Pour Scan, attendre l’appui puis le relâchement.
    int observed_press = 0;
    while (1) {
        int state = sv600_button(fd);
        if (state < 0) {
            close(fd);
            return 1;
        }
        if (state == 1)
            observed_press = 1;
        else if (observed_press) {
            puts("Scan");
            close(fd);
            return 0;
        }
        usleep(150000);
    }
}
