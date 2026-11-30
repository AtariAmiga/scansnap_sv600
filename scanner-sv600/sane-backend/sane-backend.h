#ifndef SV600_SANE_BACKEND_H
#define SV600_SANE_BACKEND_H

#include <sane/sane.h>

SANE_Status sane_sv600_init(SANE_Int *version, SANE_Auth_Callback authorize);
void sane_sv600_exit(void);
SANE_Status sane_sv600_get_devices(const SANE_Device ***result, SANE_Bool local_only);
SANE_Status sane_sv600_open(SANE_String_Const name, SANE_Handle *handle);
void sane_sv600_close(SANE_Handle handle);
const SANE_Option_Descriptor *sane_sv600_get_option_descriptor(SANE_Handle handle, SANE_Int option);
SANE_Status sane_sv600_control_option(SANE_Handle handle, SANE_Int option, SANE_Action action,
                                    void *value, SANE_Int *info);
SANE_Status sane_sv600_get_parameters(SANE_Handle handle, SANE_Parameters *parameters);
SANE_Status sane_sv600_start(SANE_Handle handle);
SANE_Status sane_sv600_read(SANE_Handle handle, SANE_Byte *data, SANE_Int capacity, SANE_Int *length);
void sane_sv600_cancel(SANE_Handle handle);
SANE_Status sane_sv600_set_io_mode(SANE_Handle handle, SANE_Bool nonblocking);
SANE_Status sane_sv600_get_select_fd(SANE_Handle handle, SANE_Int *fd);

#endif
