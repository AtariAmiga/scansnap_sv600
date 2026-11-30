#define _POSIX_C_SOURCE 200809L
#include "chromatic-pattern__test.h"
#include <linux/usbdevice_fs.h>
#include <sys/ioctl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

int __real_ioctl(int fd, unsigned long request, ...);
int __real_sv600_find(char *path);

static FILE *trace;
static unsigned row;

int __wrap_sv600_find(char *path)
{
    if (!getenv("SV600_REPLAY"))
        return __real_sv600_find(path);

    /* The daemon asks for a new device only after it has handled the scan. */
    if (trace && getenv("SV600_REPLAY_WATCH")) {
        int next = fgetc(trace);
        if (next == EOF)
            exit(ferror(trace) ? 2 : 0);
        ungetc(next, trace);
    }
    strcpy(path, "scanner-sv600/_testing_tools/fixtures/device-descriptor.bin");
    return 1;
}

static void check(int ok, const char *reason)
{
    if (!ok) {
        fprintf(stderr, "Trame USB %u : %s\n", row, reason);
        _Exit(2);
    }
}

static void check_end(void)
{
    char line[1024];
    while (fgets(line, sizeof line, trace))
        check(line[0] == '#' || line[0] == '\n', "échange attendu mais jamais effectué");
    fclose(trace);
}

static void record(unsigned endpoint, unsigned requested, int actual, const uint8_t *bytes)
{
    fprintf(stderr, "USB %02x %u %d ", endpoint, requested, actual);
    if (actual > 1024 && (endpoint & 0x80)) {
        fputs("pixels", stderr);
    } else {
        for (int i = 0; i < actual; ++i)
            fprintf(stderr, "%02x", bytes[i]);
    }
    fputc('\n', stderr);
}

static int replay(struct usbdevfs_bulktransfer *transfer)
{
    static char line[4096];
    do {
        ++row;
        check(fgets(line, sizeof line, trace) != NULL, "échange USB inattendu");
    } while (line[0] == '#' || line[0] == '\n');
    unsigned endpoint, requested;
    int actual, offset;
    check(sscanf(line, "USB %x %u %d %n", &endpoint, &requested, &actual, &offset) == 3,
          "syntaxe de capture invalide");
    check(transfer->ep == endpoint && transfer->len == requested, "adresse ou longueur inattendue");
    check(actual >= 0 && (unsigned)actual <= requested, "taille de réponse invalide");
    uint8_t *bytes = transfer->data;
    const char *payload = line + offset;
    if ((endpoint & 0x80) && !strcmp(payload, "pixels\n")) {
        static size_t pixel_offset;
        if (getenv("SV600_REPLAY_CHROMATIC")) {
            for (int i = 0; i < actual; ++i)
                bytes[i] = sv600_test_chromatic_pixel(pixel_offset + i);
            pixel_offset += actual;
        } else {
            for (int i = 0; i < actual; ++i)
                bytes[i] = (uint8_t)(i * 13u + 71u);
        }
        return actual;
    }
    check(strcspn(payload, "\n") == (size_t)actual * 2, "longueur hexadécimale invalide");
    for (int i = 0; i < actual; ++i) {
        unsigned value;
        check(sscanf(payload + 2 * i, "%2x", &value) == 1, "octet illisible");
        if (endpoint & 0x80)
            bytes[i] = value;
        else
            check(bytes[i] == value, "commande différente dans la capture");
    }
    return actual;
}

int __wrap_ioctl(int fd, unsigned long request, ...)
{
    va_list args;
    va_start(args, request);
    void *value = va_arg(args, void *);
    va_end(args);
    if (!getenv("SV600_REPLAY")) {
        int actual = __real_ioctl(fd, request, value);
        if (request == USBDEVFS_BULK) {
            const struct usbdevfs_bulktransfer *transfer = value;
            record(transfer->ep, transfer->len, actual, transfer->data);
        }
        return actual;
    }
    if (!trace) {
        trace = fopen(getenv("SV600_REPLAY"), "r");
        check(trace != NULL, "capture introuvable");
        atexit(check_end);
    }
    if (request == USBDEVFS_CLAIMINTERFACE) {
        check(*(unsigned *)value == 0, "mauvaise interface USB");
        return 0;
    }
    check(request == USBDEVFS_BULK, "ioctl inattendu");
    return replay(value);
}
