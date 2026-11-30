/* SPDX-License-Identifier: GPL-3.0-or-later */

/*
 * GCC 15 may lower the legacy strtol/strtoull calls emitted from the C
 * headers to the GLIBC 2.38 __isoc23_* entry points.  A Debian Buster
 * sysroot intentionally does not provide those entry points.  The DFU
 * startup paths use ordinary base-10 values, so the compatibility build
 * binds those calls back to the ABI-compatible legacy GLIBC 2.17 symbols.
 *
 * This file is deliberately target-build-only.  It is not an Android/Bionic
 * semantic substitute and is not enabled by the normal host build.
 */

#if defined(DFU_LOW_GLIBC_COMPAT)

#include <stdarg.h>
#include <stdio.h>

extern long dfu_legacy_strtol(const char *, char **, int) __asm__("strtol");
extern unsigned long long dfu_legacy_strtoull(const char *, char **, int)
    __asm__("strtoull");

long __isoc23_strtol(const char *value, char **end, int base)
{
    return dfu_legacy_strtol(value, end, base);
}

unsigned long long __isoc23_strtoull(const char *value, char **end, int base)
{
    return dfu_legacy_strtoull(value, end, base);
}

extern int dfu_legacy_vfscanf(FILE *, const char *, va_list)
    __asm__("vfscanf");

int __isoc23_vfscanf(FILE *stream, const char *format, va_list arguments)
{
    return dfu_legacy_vfscanf(stream, format, arguments);
}

#endif
