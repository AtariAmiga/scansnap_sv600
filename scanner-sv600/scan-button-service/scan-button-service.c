#define _POSIX_C_SOURCE 200809L
#include "scan-button-service.h"
#include "ppm-capture/ppm-capture.h"
#include "scan-buttons/scan-buttons.h"
#include "scanner-protocol/scanner-protocol.h"
#include "usb-transport/usb-transport.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int save_scan(int fd, const char *directory)
{
    char temp[4096], final[4096];
    int length = snprintf(temp, sizeof temp, "%s/.sv600-XXXXXX", directory);
    if (length < 0 || (size_t)length + sizeof ".ppm" >= sizeof final)
        return 1;
    int file = mkstemp(temp);
    if (file < 0) {
        perror(directory);
        return 1;
    }
    snprintf(final, sizeof final, "%.*s/%s.ppm", (int)strlen(directory), directory,
             temp + strlen(directory) + 2);
    FILE *output = fdopen(file, "wb");
    int failed = 1;
    if (output) {
        failed = sv600_capture(fd, output);
        if (fclose(output) == EOF)
            failed = 1;
    } else {
        close(file);
    }
    if (!failed && link(temp, final) == 0) {
        fprintf(stderr, "ScanSnap SV600 : %s\n", final);
    } else {
        if (!failed) {
            perror(final);
            failed = 1;
        }
    }
    unlink(temp);
    if (failed == SV600_READ_CANCELLED)
        fprintf(stderr, "ScanSnap SV600 : numérisation annulée\n");
    return failed;
}

int sv600_watch(const char *directory)
{
    if (mkdir(directory, 0700) < 0 && errno != EEXIST) {
        perror(directory);
        return 1;
    }
    int was_pressed = 0;
    while (1) {
        char path[SV600_PATH_SIZE];
        int fd = sv600_find(path) ? sv600_open(path) : -1;
        if (fd >= 0) {
            int pressed = sv600_button(fd);
            if (pressed == 1 && !was_pressed) {
                if (save_scan(fd, directory) == 1)
                    fprintf(stderr, "ScanSnap SV600 : échec de la numérisation\n");
            }
            was_pressed = pressed == 1;
            close(fd);
        } else {
            was_pressed = 0;
        }
        struct timespec delay = {.tv_nsec = 150000000};
        nanosleep(&delay, NULL);
    }
}
