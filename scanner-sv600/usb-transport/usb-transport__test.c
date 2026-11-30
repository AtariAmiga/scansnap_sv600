#include "usb-transport.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int test_transport(const char *descriptor)
{
    // 1. Vérifier qu’un fichier sans descripteur SV600 est rejeté.
    int fd = sv600_open("/dev/null");
    if (fd >= 0) {
        close(fd);
        return 1;
    }
    if (errno != ENODEV)
        return 1;

    // 2. Ouvrir le descripteur enregistré et réclamer l’interface USB de test.
    fd = sv600_open(descriptor);
    if (fd < 0)
        return 1;

    // 3. Rejouer une commande sans données, un envoi et une lecture.
    const uint8_t ready[6] = {0};
    const uint8_t send[6] = {0x1d, 0, 0, 0, 16, 0};
    const uint8_t receive[6] = {0x1c, 0, 0, 0, 80, 0};
    uint8_t request[] = "GET DEV PARAM   ";
    uint8_t response[80];
    memset(response, 0xff, sizeof response);
    int failed = sv600_usb_command(fd, ready, sizeof ready, NULL, 0, NULL, 0) ||
                 sv600_usb_command(fd, send, sizeof send, request, sizeof request - 1, NULL, 0) ||
                 sv600_usb_command(fd, receive, sizeof receive, NULL, 0, response, sizeof response);
    close(fd);

    // 4. Vérifier que le transport a restitué exactement la réponse enregistrée.
    const uint8_t expected[80] = {0};
    if (failed || memcmp(response, expected, sizeof response))
        return 1;
    puts("Transport USB : ouverture, envoi et lecture conformes");
    return 0;
}

static int test_discovery(const char *directory)
{
    // 1. Rechercher le scanner parmi les périphériques du scénario.
    char path[SV600_PATH_SIZE];
    if (!sv600_find_at(directory, path))
        return 1;

    // 2. Renvoyer l’adresse USB pour la comparer à l’adresse attendue.
    puts(path);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "--transport"))
        return test_transport(argv[2]);
    if (argc == 2)
        return test_discovery(argv[1]);
    return 2;
}
