/*
 * Minimal GNU-compatible `stat -c` for the portable runtime.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 Daggerfall Unity Linux handheld / PortMaster port
 *
 * The firmware this port targets ships BusyBox without `stat -c`, and the
 * prepare script asks only for size, modification time, device and mode.
 * Formats: %s, %Y, %d, %a, %n, "%s %Y" and "%n|%s|%Y".
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

static void print_escaped(const char *text)
{
    fputs(text, stdout);
}

static int emit(const char *format, const char *path, const struct stat *st)
{
    const char *p = format;

    while (*p) {
        if (*p != '%') {
            fputc(*p++, stdout);
            continue;
        }
        p++;
        switch (*p) {
        case 's':
            printf("%lld", (long long)st->st_size);
            break;
        case 'Y':
            printf("%lld", (long long)st->st_mtime);
            break;
        case 'd':
            printf("%llu", (unsigned long long)st->st_dev);
            break;
        case 'a':
            printf("%o", (unsigned)(st->st_mode & 07777));
            break;
        case 'n':
            print_escaped(path);
            break;
        case '%':
            fputc('%', stdout);
            break;
        case '\0':
            return 0;
        default:
            fputc('%', stdout);
            fputc(*p, stdout);
            break;
        }
        p++;
    }
    fputc('\n', stdout);
    return 0;
}

int main(int argc, char **argv)
{
    const char *format = NULL;
    int follow = 0;
    int i = 1;
    int status = 0;
    int paths = 0;

    while (i < argc) {
        const char *arg = argv[i];
        if (strcmp(arg, "-c") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "stat: missing format\n");
                return 1;
            }
            format = argv[i + 1];
            i += 2;
            continue;
        }
        if (strcmp(arg, "-L") == 0) {
            follow = 1;
            i++;
            continue;
        }
        if (strcmp(arg, "-f") == 0 || strcmp(arg, "-t") == 0) {
            i++;
            continue;
        }
        if (strcmp(arg, "--") == 0) {
            i++;
            break;
        }
        if (arg[0] == '-' && arg[1] != '\0') {
            i++;
            continue;
        }
        break;
    }

    if (format == NULL) {
        fprintf(stderr, "stat: only -c is supported\n");
        return 1;
    }

    for (; i < argc; i++) {
        struct stat st;
        int rc = follow ? stat(argv[i], &st) : lstat(argv[i], &st);
        if (rc != 0) {
            fprintf(stderr, "stat: '%s': %s\n", argv[i], strerror(errno));
            status = 1;
            continue;
        }
        emit(format, argv[i], &st);
        paths++;
    }

    if (paths == 0 && status == 0)
        status = 1;
    return status;
}
