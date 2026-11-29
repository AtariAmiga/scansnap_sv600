#define _POSIX_C_SOURCE 200809L
#include "usb-transport.h"
#include <errno.h>
#include <glob.h>
#include <fcntl.h>
#include <linux/usbdevice_fs.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

static int bulk(int fd, unsigned endpoint, void *data, unsigned length)
{
    struct usbdevfs_bulktransfer transfer = {
        .ep = endpoint, .len = length, .timeout = 8000, .data = data
    };
    int actual = ioctl(fd, USBDEVFS_BULK, &transfer);
    if (actual < 0) {
        perror("USBDEVFS_BULK");
        return -1;
    }
    if ((unsigned)actual != length) {
        fprintf(stderr, "USB %02x: %d octets sur %u\n", endpoint, actual, length);
        return -1;
    }
    return 0;
}

int sv600_usb_command(int fd, const uint8_t *cdb, size_t cdb_size,
                   uint8_t *output, unsigned output_size,
                   uint8_t *input, unsigned input_size)
{
    uint8_t frame[31] = {0x43};
    uint8_t status[13];
    memcpy(frame + 19, cdb, cdb_size);
    if (bulk(fd, 0x02, frame, sizeof frame) ||
        (output_size && bulk(fd, 0x02, output, output_size)) ||
        (input_size && bulk(fd, 0x81, input, input_size)) ||
        bulk(fd, 0x81, status, sizeof status))
        return -1;
    if (status[0] == 0x53 && (status[9] & 0x3e) == 2) {
        uint8_t request[31] = {[0] = 0x43, [19] = 0x03, [23] = 18};
        uint8_t sense[18], request_status[13];
        if (!bulk(fd, 0x02, request, sizeof request) &&
            !bulk(fd, 0x81, sense, sizeof sense) &&
            !bulk(fd, 0x81, request_status, sizeof request_status))
            fprintf(stderr, "REQUEST SENSE : code %02x, clé %02x, ASC/ASCQ %02x/%02x, précisions %02x %02x %02x\n",
                    sense[0], sense[2] & 0x0f, sense[12], sense[13], sense[15], sense[16], sense[17]);
    }
    if (status[0] == 0x53 && (status[9] & 0x3e) == 8)
        return 1;
    return status[0] == 0x53 && (status[9] & 0x3e) == 0 ? 0 : -1;
}

static int read_number(const char *directory, const char *name, const char *format)
{
    char path[512];
    int length = snprintf(path, sizeof path, "%s/%s", directory, name);
    if (length < 0 || (size_t)length >= sizeof path)
        return -1;
    FILE *file = fopen(path, "r");
    if (!file)
        return -1;
    unsigned number;
    int result = fscanf(file, format, &number);
    fclose(file);
    return result == 1 ? (int)number : -1;
}

int sv600_find_at(const char *directory, char path[SV600_PATH_SIZE])
{
    char pattern[512];
    int length = snprintf(pattern, sizeof pattern, "%s/*", directory);
    if (length < 0 || (size_t)length >= sizeof pattern)
        return 0;
    glob_t devices = {0};
    int found = 0;
    if (glob(pattern, 0, NULL, &devices) == 0) {
        for (size_t i = 0; i < devices.gl_pathc; ++i) {
            const char *device = devices.gl_pathv[i];
            if (read_number(device, "idVendor", "%x") != 0x04c5 ||
                read_number(device, "idProduct", "%x") != 0x128e)
                continue;
            int bus = read_number(device, "busnum", "%u");
            int address = read_number(device, "devnum", "%u");
            if (bus > 0 && address > 0) {
                snprintf(path, SV600_PATH_SIZE, "/dev/bus/usb/%03d/%03d", bus, address);
                found = 1;
                break;
            }
        }
    }
    globfree(&devices);
    return found;
}

int sv600_find(char path[SV600_PATH_SIZE])
{
    return sv600_find_at("/sys/bus/usb/devices", path);
}

int sv600_open(const char *path)
{
    int fd = open(path, O_RDWR | O_CLOEXEC);
    if (fd < 0)
        return -1;
    uint8_t descriptors[18];
    if (read(fd, descriptors, sizeof descriptors) != sizeof descriptors ||
        descriptors[1] != 1 || memcmp(descriptors + 8, "\xc5\x04\x8e\x12", 4)) {
        close(fd);
        errno = ENODEV;
        return -1;
    }
    unsigned interface = 0;
    if (ioctl(fd, USBDEVFS_CLAIMINTERFACE, &interface) < 0) {
        int error = errno;
        close(fd);
        errno = error;
        return -1;
    }
    return fd;
}
