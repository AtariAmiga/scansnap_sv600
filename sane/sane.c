#include "scanner/scanner.h"
#include "usb/usb.h"
#include "sane.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define ENTRY(name) sane_sv600_##name

typedef struct {
    int fd;
    size_t offset;
    size_t remaining;
    volatile sig_atomic_t cancelled;
    uint8_t block[SV600_BLOCK];
} Scan;

static const SANE_Device scanner = {"usb", "Fujitsu", "ScanSnap SV600", "overhead scanner"};
static const SANE_Device *devices[2];
static const SANE_Option_Descriptor options[] = {
    {.name="", .title="Number of options", .desc="Number of options",
     .type=SANE_TYPE_INT, .unit=SANE_UNIT_NONE, .size=sizeof(SANE_Word),
     .cap=SANE_CAP_SOFT_DETECT},
    {.name="resolution", .title="Resolution", .desc="Fixed scan resolution",
     .type=SANE_TYPE_INT, .unit=SANE_UNIT_DPI, .size=sizeof(SANE_Word),
     .cap=SANE_CAP_SOFT_DETECT}
};

static void finish(Scan *scan)
{
    if (scan->fd >= 0)
        close(scan->fd);
    scan->fd = -1;
}

SANE_Status ENTRY(init)(SANE_Int *version, SANE_Auth_Callback authorize)
{
    (void)authorize;
    if (version)
        *version = SANE_VERSION_CODE(1, 0, 0);
    return SANE_STATUS_GOOD;
}

void ENTRY(exit)(void) {}

SANE_Status ENTRY(get_devices)(const SANE_Device ***result, SANE_Bool local_only)
{
    (void)local_only;
    char path[SV600_PATH_SIZE];
    devices[0] = sv600_find(path) ? &scanner : NULL;
    *result = devices;
    return SANE_STATUS_GOOD;
}

SANE_Status ENTRY(open)(SANE_String_Const name, SANE_Handle *handle)
{
    char path[SV600_PATH_SIZE];
    if ((*name && strcmp(name, scanner.name)) || !sv600_find(path))
        return SANE_STATUS_INVAL;
    Scan *scan = calloc(1, sizeof *scan);
    if (!scan)
        return SANE_STATUS_NO_MEM;
    scan->fd = -1;
    *handle = scan;
    return SANE_STATUS_GOOD;
}

void ENTRY(close)(SANE_Handle handle)
{
    Scan *scan = handle;
    if (scan->fd >= 0 && scan->remaining)
        sv600_abort(scan->fd);
    finish(scan);
    free(handle);
}

const SANE_Option_Descriptor *ENTRY(get_option_descriptor)(SANE_Handle handle, SANE_Int option)
{
    (void)handle;
    return option >= 0 && (size_t)option < sizeof options / sizeof *options
        ? &options[option] : NULL;
}

SANE_Status ENTRY(control_option)(SANE_Handle handle, SANE_Int option, SANE_Action action,
                                  void *value, SANE_Int *info)
{
    if (info)
        *info = 0;
    if (action != SANE_ACTION_GET_VALUE || !ENTRY(get_option_descriptor)(handle, option))
        return SANE_STATUS_INVAL;
    *(SANE_Word *)value = option == 0 ? (SANE_Word)(sizeof options / sizeof *options) : SV600_DPI;
    return SANE_STATUS_GOOD;
}

SANE_Status ENTRY(get_parameters)(SANE_Handle handle, SANE_Parameters *parameters)
{
    (void)handle;
    *parameters = (SANE_Parameters){
        .format = SANE_FRAME_RGB, .last_frame = SANE_TRUE, .bytes_per_line = SV600_WIDTH * 3,
        .pixels_per_line = SV600_WIDTH, .lines = SV600_HEIGHT, .depth = 8
    };
    return SANE_STATUS_GOOD;
}

SANE_Status ENTRY(start)(SANE_Handle handle)
{
    Scan *scan = handle;
    if (scan->fd >= 0 && !scan->cancelled)
        return SANE_STATUS_DEVICE_BUSY;
    if (scan->fd >= 0 && scan->remaining)
        sv600_abort(scan->fd);
    finish(scan);
    char path[SV600_PATH_SIZE];
    if (!sv600_find(path))
        return SANE_STATUS_IO_ERROR;
    scan->cancelled = 0;
    scan->fd = sv600_open(path);
    if (scan->fd < 0) {
        if (errno == EACCES || errno == EPERM)
            return SANE_STATUS_ACCESS_DENIED;
        if (errno == EBUSY)
            return SANE_STATUS_DEVICE_BUSY;
        return SANE_STATUS_IO_ERROR;
    }
    int started = sv600_start(scan->fd) == 0;
    if (!started || scan->cancelled) {
        if (started)
            sv600_abort(scan->fd);
        finish(scan);
        return scan->cancelled ? SANE_STATUS_CANCELLED : SANE_STATUS_IO_ERROR;
    }
    scan->remaining = (size_t)SV600_WIDTH * SV600_HEIGHT * 3;
    scan->offset = SV600_BLOCK;
    return SANE_STATUS_GOOD;
}

SANE_Status ENTRY(read)(SANE_Handle handle, SANE_Byte *data, SANE_Int capacity, SANE_Int *length)
{
    Scan *scan = handle;
    *length = 0;
    if (scan->cancelled) {
        if (scan->fd >= 0 && scan->remaining)
            sv600_abort(scan->fd);
        finish(scan);
        return SANE_STATUS_CANCELLED;
    }
    if (scan->fd < 0)
        return scan->remaining ? SANE_STATUS_INVAL : SANE_STATUS_EOF;
    if (!scan->remaining) {
        finish(scan);
        return SANE_STATUS_EOF;
    }
    if (capacity <= 0)
        return capacity == 0 ? SANE_STATUS_GOOD : SANE_STATUS_INVAL;
    if (scan->offset == SV600_BLOCK) {
        int result = sv600_read_block(scan->fd, scan->block, &scan->cancelled);
        if (result || scan->cancelled) {
            if (!result)
                sv600_abort(scan->fd);
            if (result == SV600_READ_CANCELLED)
                scan->cancelled = 1;
            finish(scan);
            return scan->cancelled ? SANE_STATUS_CANCELLED : SANE_STATUS_IO_ERROR;
        }
        scan->offset = 0;
    }
    size_t count = SV600_BLOCK - scan->offset;
    if (count > (size_t)capacity)
        count = capacity;
    memcpy(data, scan->block + scan->offset, count);
    scan->offset += count;
    scan->remaining -= count;
    *length = count;
    return SANE_STATUS_GOOD;
}

void ENTRY(cancel)(SANE_Handle handle)
{
    Scan *scan = handle;
    scan->cancelled = 1;
}

SANE_Status ENTRY(set_io_mode)(SANE_Handle handle, SANE_Bool nonblocking)
{
    Scan *scan = handle;
    if (scan->fd < 0)
        return SANE_STATUS_INVAL;
    return nonblocking ? SANE_STATUS_UNSUPPORTED : SANE_STATUS_GOOD;
}

SANE_Status ENTRY(get_select_fd)(SANE_Handle handle, SANE_Int *fd)
{
    (void)handle;
    (void)fd;
    return SANE_STATUS_UNSUPPORTED;
}
