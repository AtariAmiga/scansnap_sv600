#ifndef SV600_USB_H
#define SV600_USB_H

#include <stddef.h>
#include <stdint.h>

enum { SV600_PATH_SIZE = 64 };

int sv600_find(char path[SV600_PATH_SIZE]);
int sv600_find_at(const char *directory, char path[SV600_PATH_SIZE]);
int sv600_open(const char *path);
int sv600_usb_command(int fd, const uint8_t *cdb, size_t cdb_size,
                      uint8_t *output, unsigned output_size,
                      uint8_t *input, unsigned input_size);

#endif
