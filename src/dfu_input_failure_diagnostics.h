/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_INPUT_FAILURE_DIAGNOSTICS_H
#define DFU_INPUT_FAILURE_DIAGNOSTICS_H

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static inline int dfu_input_failure_diagnostics_active(void)
{
    const char *setting = getenv("DFU_INPUT_FAILURE_DIAGNOSTICS");
    const char *family = getenv("DFU_PREPARED_FAMILY");

    if (setting)
        return strcmp(setting, "1") == 0;
    return family &&
           strcmp(family,
                  "portable-runtime-v2-generic-diagnostic-toolbox-release") == 0;
}

static inline void dfu_input_failure_diagnostics_log(const char *format, ...)
{
    va_list arguments;

    if (!format || !dfu_input_failure_diagnostics_active())
        return;
    fputs("DFU_INPUT_DIAG ", stderr);
    va_start(arguments, format);
    (void)vfprintf(stderr, format, arguments);
    va_end(arguments);
    fputc('\n', stderr);
    (void)fflush(stderr);
}

#endif
