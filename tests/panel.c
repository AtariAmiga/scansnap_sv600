#define _DEFAULT_SOURCE
#include "sv600.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "--find")) {
        char path[SV600_PATH_SIZE];
        if (!sv600_find_at(argv[2], path))
            return 1;
        puts(path);
        return 0;
    }
    int expect_idle = argc == 3 && !strcmp(argv[2], "--expect-idle");
    if (argc != 2 && !expect_idle)
        return 2;
    int fd = sv600_open(argv[1]);
    if (fd < 0)
        return 1;
    int observed_press = 0;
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
