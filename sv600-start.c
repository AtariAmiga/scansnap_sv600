#define _POSIX_C_SOURCE 200809L
#include "sv600.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static volatile sig_atomic_t cancelled;

static int capture(int fd, FILE *output)
{
    uint8_t block[SV600_BLOCK];
    if (sv600_start(fd) || fprintf(output, "P6\n%d %d\n255\n", SV600_WIDTH, SV600_HEIGHT) < 0)
        return 1;
    for (size_t size = (size_t)SV600_WIDTH * SV600_HEIGHT * 3; size; size -= sizeof block) {
        int result = sv600_read_block(fd, block, &cancelled);
        if (result == SV600_READ_CANCELLED)
            return result;
        if (result ||
            fwrite(block, 1, sizeof block, output) != sizeof block)
            return 1;
    }
    return fflush(output) == EOF;
}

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
        failed = capture(fd, output);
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

static int watch(const char *directory)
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

int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "--watch"))
        return watch(argv[2]);
    if (argc != 2 && (argc != 3 || strcmp(argv[2], "--parameters"))) {
        fprintf(stderr, "Usage : %s /dev/bus/usb/BBB/DDD [--parameters] | --watch DOSSIER\n", argv[0]);
        return 2;
    }
    int fd = sv600_open(argv[1]);
    if (fd < 0) {
        perror(argv[1]);
        return 1;
    }
    int failed;
    if (argc == 3) {
        uint8_t parameters[80];
        failed = sv600_parameters(fd, parameters) ||
                 fwrite(parameters, 1, sizeof parameters, stdout) != sizeof parameters ||
                 fflush(stdout) == EOF;
    } else {
        failed = capture(fd, stdout);
        if (failed == SV600_READ_CANCELLED)
            fprintf(stderr, "ScanSnap SV600 : numérisation annulée\n");
    }
    close(fd);
    return failed;
}
