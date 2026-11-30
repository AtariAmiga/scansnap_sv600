#include "scan-button-service/scan-button-service.h"
#include "ppm-capture/ppm-capture.h"
#include "scanner-protocol/scanner-protocol.h"
#include "usb-transport/usb-transport.h"

#include <string.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "--watch"))
        return sv600_watch(argv[2]);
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
        failed = sv600_capture(fd, stdout);
        if (failed == SV600_READ_CANCELLED)
            fprintf(stderr, "ScanSnap SV600 : numérisation annulée\n");
    }
    close(fd);
    return failed;
}
