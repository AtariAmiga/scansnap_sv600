#include "scanner-protocol/scanner-protocol.h"
#include "usb-transport/usb-transport.h"
#include "sane-backend.h"
#include "rgb-alignment/rgb-alignment.h"
#include "geometric-correction/geometric-correction.h"
#include "geometry-profile.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define ENTRY(name) sane_sv600_##name

typedef struct {
    int fd;
    size_t offset;
    size_t available;
    size_t remaining;
    int corrected;
    int aligned;
    int raster_ready;
    int next_row;
    uint8_t *raw;
    volatile sig_atomic_t cancelled;
    uint8_t block[SV600_BLOCK];
} Scan;

static const SANE_Device scanner = {"usb", "Fujitsu", "ScanSnap SV600 (sv600)", "overhead scanner"};
static const SANE_Device *devices[2];
static const SANE_Option_Descriptor options[] = {
    {.name="", .title="Number of options", .desc="Number of options",
     .type=SANE_TYPE_INT, .unit=SANE_UNIT_NONE, .size=sizeof(SANE_Word),
     .cap=SANE_CAP_SOFT_DETECT},
    {.name="resolution", .title="Resolution", .desc="Fixed scan resolution",
     .type=SANE_TYPE_INT, .unit=SANE_UNIT_DPI, .size=sizeof(SANE_Word),
     .cap=SANE_CAP_SOFT_DETECT},
    {.name="geometry-correction", .title="Geometry correction", .desc="Correct the optical distortion using the supplied SV600 calibration",
     .type=SANE_TYPE_BOOL, .unit=SANE_UNIT_NONE, .size=sizeof(SANE_Word),
     .cap=SANE_CAP_SOFT_SELECT | SANE_CAP_SOFT_DETECT},
    {.name="rgb-alignment", .title="RGB alignment", .desc="Align the red and blue channels to reduce colour fringes",
     .type=SANE_TYPE_BOOL, .unit=SANE_UNIT_NONE, .size=sizeof(SANE_Word),
     .cap=SANE_CAP_SOFT_SELECT | SANE_CAP_SOFT_DETECT}
};
enum { OPT_COUNT, OPT_RESOLUTION, OPT_GEOMETRY, OPT_RGB };
_Static_assert((int)SV600_WIDTH == (int)GEOMETRY_SOURCE_WIDTH &&
               (int)SV600_HEIGHT == (int)GEOMETRY_SOURCE_HEIGHT,
               "The calibration must match the acquisition profile.");
_Static_assert(GEOMETRY_WIDTH * 3 <= SV600_BLOCK && SV600_WIDTH * 3 <= SV600_BLOCK,
               "An output row must fit in the output buffer.");
_Static_assert((SV600_WIDTH * SV600_HEIGHT * 3) % SV600_BLOCK == 0,
               "Capture must consist of whole USB blocks.");

static void finish(Scan *scan)
{
    if (scan->fd >= 0)
        close(scan->fd);
    scan->fd = -1;
    free(scan->raw);
    scan->raw = NULL;
}

static void abort_pending(Scan *scan)
{
    if (scan->fd >= 0 && scan->remaining && !scan->raster_ready)
        sv600_abort(scan->fd);
}

static SANE_Status read_block(Scan *scan, uint8_t *data)
{
    int result = sv600_read_block(scan->fd, data, &scan->cancelled);
    if (!result && !scan->cancelled)
        return SANE_STATUS_GOOD;
    if (!result)
        sv600_abort(scan->fd);
    if (result == SV600_READ_CANCELLED)
        scan->cancelled = 1;
    finish(scan);
    return scan->cancelled ? SANE_STATUS_CANCELLED : SANE_STATUS_IO_ERROR;
}

static SANE_Status prepare_raster(Scan *scan)
{
    const size_t bytes = (size_t)SV600_WIDTH * SV600_HEIGHT * 3;
    for (size_t pos = 0; pos < bytes; pos += SV600_BLOCK) {
        SANE_Status status = read_block(scan, scan->raw + pos);
        if (status != SANE_STATUS_GOOD)
            return status;
    }
    scan->raster_ready = 1;
    if (scan->aligned && !scan->cancelled) {
        ChromaticAlignment alignment;
        if (chromatic_align(scan->raw, SV600_WIDTH, SV600_HEIGHT, &alignment)) {
            finish(scan);
            return SANE_STATUS_NO_MEM;
        }
    }
    if (scan->cancelled) {
        finish(scan);
        return SANE_STATUS_CANCELLED;
    }
    return SANE_STATUS_GOOD;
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
    scan->corrected = 1;
    scan->aligned = 1;
    *handle = scan;
    return SANE_STATUS_GOOD;
}

void ENTRY(close)(SANE_Handle handle)
{
    Scan *scan = handle;
    abort_pending(scan);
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
    if (!ENTRY(get_option_descriptor)(handle, option))
        return SANE_STATUS_INVAL;
    Scan *scan = handle;
    SANE_Word *word = value;
    if (action == SANE_ACTION_GET_VALUE) {
        switch (option) {
        case OPT_COUNT: *word = sizeof options / sizeof *options; break;
        case OPT_RESOLUTION: *word = SV600_DPI; break;
        case OPT_GEOMETRY: *word = scan->corrected; break;
        case OPT_RGB: *word = scan->aligned; break;
        }
    } else if ((option == OPT_GEOMETRY || option == OPT_RGB) && action == SANE_ACTION_SET_VALUE) {
        if (scan->fd >= 0)
            return SANE_STATUS_DEVICE_BUSY;
        if (*word != SANE_TRUE && *word != SANE_FALSE)
            return SANE_STATUS_INVAL;
        if (option == OPT_GEOMETRY) {
            scan->corrected = *word;
            if (info)
                *info = SANE_INFO_RELOAD_PARAMS;
        } else {
            scan->aligned = *word;
        }
    } else {
        return SANE_STATUS_INVAL;
    }
    return SANE_STATUS_GOOD;
}

SANE_Status ENTRY(get_parameters)(SANE_Handle handle, SANE_Parameters *parameters)
{
    Scan *scan = handle;
    int width = scan->corrected ? GEOMETRY_WIDTH : SV600_WIDTH;
    *parameters = (SANE_Parameters){
        .format = SANE_FRAME_RGB, .last_frame = SANE_TRUE, .bytes_per_line = width * 3,
        .pixels_per_line = width, .lines = scan->corrected ? GEOMETRY_HEIGHT : SV600_HEIGHT, .depth = 8
    };
    return SANE_STATUS_GOOD;
}

SANE_Status ENTRY(start)(SANE_Handle handle)
{
    Scan *scan = handle;
    if (scan->fd >= 0 && !scan->cancelled)
        return SANE_STATUS_DEVICE_BUSY;
    abort_pending(scan);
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
    if (scan->corrected || scan->aligned) {
        scan->raw = malloc((size_t)SV600_WIDTH * SV600_HEIGHT * 3);
        if (!scan->raw) {
            finish(scan);
            return SANE_STATUS_NO_MEM;
        }
    }
    int started = sv600_start(scan->fd) == 0;
    if (!started || scan->cancelled) {
        if (started)
            sv600_abort(scan->fd);
        finish(scan);
        return scan->cancelled ? SANE_STATUS_CANCELLED : SANE_STATUS_IO_ERROR;
    }
    SANE_Parameters parameters;
    ENTRY(get_parameters)(handle, &parameters);
    scan->remaining = (size_t)parameters.bytes_per_line * parameters.lines;
    scan->offset = scan->available = 0;
    scan->next_row = 0;
    scan->raster_ready = 0;
    return SANE_STATUS_GOOD;
}

SANE_Status ENTRY(read)(SANE_Handle handle, SANE_Byte *data, SANE_Int capacity, SANE_Int *length)
{
    Scan *scan = handle;
    *length = 0;
    if (scan->cancelled) {
        abort_pending(scan);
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
    if (scan->offset == scan->available) {
        if (scan->raw) {
            if (!scan->raster_ready) {
                SANE_Status result = prepare_raster(scan);
                if (result != SANE_STATUS_GOOD)
                    return result;
            }
            if (scan->corrected) {
                geometry_render_row(&sv600_calibration, scan->raw, scan->next_row, scan->block);
                scan->available = GEOMETRY_WIDTH * 3;
            } else {
                scan->available = SV600_WIDTH * 3;
                memcpy(scan->block, scan->raw + (size_t)scan->next_row * scan->available,
                       scan->available);
            }
            ++scan->next_row;
        } else {
            SANE_Status result = read_block(scan, scan->block);
            if (result != SANE_STATUS_GOOD)
                return result;
            scan->available = SV600_BLOCK;
        }
        scan->offset = 0;
    }
    size_t count = scan->available - scan->offset;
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
