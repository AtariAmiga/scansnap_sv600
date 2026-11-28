#define _POSIX_C_SOURCE 200809L
#include "sv600.h"
#include <errno.h>
#include <glob.h>
#include <fcntl.h>
#include <linux/usbdevice_fs.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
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

static int command(int fd, const uint8_t *cdb, size_t cdb_size,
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

static void big_endian32(uint8_t *dest, uint32_t value)
{
    dest[0] = value >> 24;
    dest[1] = value >> 16;
    dest[2] = value >> 8;
    dest[3] = value;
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

int sv600_start(int fd)
{
    const uint8_t ready[6] = {0};
    const uint8_t mode_select[6] = {0x15, 0x10, 0, 0, 12, 0};
    uint8_t overscan_page[12] = {0, 0, 0, 0, 0x3c, 6, 0, 0, 0, 0xc0};
    const uint8_t set_window[10] = {0x24, 0, 0, 0, 0, 0, 0, 0, 72, 0};
    uint8_t window[72] = {[7] = 64};
    uint8_t *descriptor = window + 8;
    descriptor[2] = descriptor[4] = 1;
    descriptor[3] = descriptor[5] = 0x2c;
    const unsigned width = 0x5710, height = 0x4400; /* 1/1200 inch */
    big_endian32(descriptor + 0x0e, width);
    big_endian32(descriptor + 0x12, height);
    descriptor[0x19] = 5;
    descriptor[0x1a] = 8;
    descriptor[0x1d] = 0x80;
    descriptor[0x28] = 0xc1;
    descriptor[0x29] = 0x80;
    descriptor[0x2a] = 1;
    descriptor[0x35] = 0xc0;
    big_endian32(descriptor + 0x36, width);
    big_endian32(descriptor + 0x3a, height);
    const uint8_t send_lut[10] = {0x2a, 0, 0x83, 0, 0, 0, 0, 1, 10, 0};
    uint8_t lut[266] = {0, 0, 0x10, 0, 1, 0, 1};
    for (unsigned i = 0; i < 256; ++i)
        lut[10 + i] = i;
    const uint8_t scan[6] = {0x1b, 0, 0, 0, 1, 0};
    uint8_t front = 0;

    return command(fd, ready, sizeof ready, NULL, 0, NULL, 0) ||
           command(fd, send_lut, sizeof send_lut, lut, sizeof lut, NULL, 0) ||
           command(fd, mode_select, sizeof mode_select, overscan_page, sizeof overscan_page, NULL, 0) ||
           command(fd, set_window, sizeof set_window, window, sizeof window, NULL, 0) ||
           command(fd, scan, sizeof scan, &front, sizeof front, NULL, 0);
}

static int read_panel(int fd, uint8_t status[32]);

int sv600_abort(int fd)
{
    const uint8_t abort_scan[10] = {0xf1, 0x04};
    return command(fd, abort_scan, sizeof abort_scan, NULL, 0, NULL, 0);
}

int sv600_read_block(int fd, uint8_t data[SV600_BLOCK],
                     const volatile sig_atomic_t *cancelled)
{
    const unsigned size = SV600_BLOCK;
    const uint8_t available[10] = {0xf1, 0x10, 0, 0, 0, 0, size >> 16, (size >> 8) & 255, size & 255, 0};
    const uint8_t read_image[10] = {0x28, 0, 0, 0, 0, 0, size >> 16, (size >> 8) & 255, size & 255, 0};
    for (unsigned retry = 0; retry < 40; ++retry) {
        uint8_t panel[32];
        if (!*cancelled && read_panel(fd, panel))
            return -1;
        if (*cancelled || (panel[14] & 0x08))
            return sv600_abort(fd) ? -1 : SV600_READ_CANCELLED;
        int result = command(fd, available, sizeof available, NULL, 0, NULL, 0);
        if (!result)
            return command(fd, read_image, sizeof read_image, NULL, 0, data, size);
        if (result != 1)
            return -1;
        struct timespec delay = {.tv_nsec = 100000000};
        nanosleep(&delay, NULL);
    }
    return -1;
}

static int read_panel(int fd, uint8_t status[32])
{
    const uint8_t panel[10] = {0xc2, 0, 0, 0, 0, 0, 0, 0, 32, 0};
    return command(fd, panel, sizeof panel, NULL, 0, status, 32);
}

int sv600_button(int fd)
{
    uint8_t status[32];
    return read_panel(fd, status) ? -1 : status[4] & 1;
}

int sv600_parameters(int fd, uint8_t data[80])
{
    const uint8_t ready[6] = {0};
    const uint8_t send_diagnostic[6] = {0x1d, 0, 0, 0, 16, 0};
    const uint8_t receive_diagnostic[6] = {0x1c, 0, 0, 0, 80, 0};
    uint8_t selector[] = "GET DEV PARAM   ";
    return command(fd, ready, sizeof ready, NULL, 0, NULL, 0) ||
           command(fd, send_diagnostic, sizeof send_diagnostic, selector, sizeof selector - 1, NULL, 0) ||
           command(fd, receive_diagnostic, sizeof receive_diagnostic, NULL, 0, data, 80);
}
