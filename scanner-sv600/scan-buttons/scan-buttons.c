#include "scan-buttons.h"
#include "usb-transport/usb-transport.h"

#include <stddef.h>

int sv600_panel_read(int fd, uint8_t status[32])
{
    const uint8_t panel[10] = {0xc2, 0, 0, 0, 0, 0, 0, 0, 32, 0};
    return sv600_usb_command(fd, panel, sizeof panel, NULL, 0, status, 32);
}

int sv600_button(int fd)
{
    uint8_t status[32];
    return sv600_panel_read(fd, status) ? -1 : status[4] & 1;
}
