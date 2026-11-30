#define _POSIX_C_SOURCE 200809L
#include "scanner-protocol.h"
#include "scan-buttons/scan-buttons.h"
#include "usb-transport/usb-transport.h"

#include <time.h>

static void big_endian32(uint8_t *dest, uint32_t value)
{
    dest[0] = value >> 24;
    dest[1] = value >> 16;
    dest[2] = value >> 8;
    dest[3] = value;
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

    return sv600_usb_command(fd, ready, sizeof ready, NULL, 0, NULL, 0) ||
           sv600_usb_command(fd, send_lut, sizeof send_lut, lut, sizeof lut, NULL, 0) ||
           sv600_usb_command(fd, mode_select, sizeof mode_select, overscan_page, sizeof overscan_page, NULL, 0) ||
           sv600_usb_command(fd, set_window, sizeof set_window, window, sizeof window, NULL, 0) ||
           sv600_usb_command(fd, scan, sizeof scan, &front, sizeof front, NULL, 0);
}

int sv600_abort(int fd)
{
    const uint8_t abort_scan[10] = {0xf1, 0x04};
    return sv600_usb_command(fd, abort_scan, sizeof abort_scan, NULL, 0, NULL, 0);
}

int sv600_read_block(int fd, uint8_t data[SV600_BLOCK],
                     const volatile sig_atomic_t *cancelled)
{
    const unsigned size = SV600_BLOCK;
    const uint8_t available[10] = {0xf1, 0x10, 0, 0, 0, 0, size >> 16, (size >> 8) & 255, size & 255, 0};
    const uint8_t read_image[10] = {0x28, 0, 0, 0, 0, 0, size >> 16, (size >> 8) & 255, size & 255, 0};
    for (unsigned retry = 0; retry < 40; ++retry) {
        uint8_t panel[32];
        if (!*cancelled && sv600_panel_read(fd, panel))
            return -1;
        if (*cancelled || (panel[14] & 0x08))
            return sv600_abort(fd) ? -1 : SV600_READ_CANCELLED;
        int result = sv600_usb_command(fd, available, sizeof available, NULL, 0, NULL, 0);
        if (!result)
            return sv600_usb_command(fd, read_image, sizeof read_image, NULL, 0, data, size);
        if (result != 1)
            return -1;
        struct timespec delay = {.tv_nsec = 100000000};
        nanosleep(&delay, NULL);
    }
    return -1;
}

int sv600_parameters(int fd, uint8_t data[80])
{
    const uint8_t ready[6] = {0};
    const uint8_t send_diagnostic[6] = {0x1d, 0, 0, 0, 16, 0};
    const uint8_t receive_diagnostic[6] = {0x1c, 0, 0, 0, 80, 0};
    uint8_t selector[] = "GET DEV PARAM   ";
    return sv600_usb_command(fd, ready, sizeof ready, NULL, 0, NULL, 0) ||
           sv600_usb_command(fd, send_diagnostic, sizeof send_diagnostic, selector, sizeof selector - 1, NULL, 0) ||
           sv600_usb_command(fd, receive_diagnostic, sizeof receive_diagnostic, NULL, 0, data, 80);
}
