/* Compatibility thunks used when building GNU findutils against an older
 * glibc sysroot than the host compiler targets.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 Daggerfall Unity Linux handheld / PortMaster port
 *
 * The host's glibc 2.38 headers redirect strtol, sscanf and friends to C23
 * entry points (__isoc23_*) that a 2.28 sysroot does not export. Each thunk is a
 * tail branch, so the argument registers stay intact; that is also correct for
 * the variadic entry points.
 *
 * Link this object with the findutils build:
 *   aarch64-linux-gnu-gcc -c isoc23-shim.S -o isoc23.o
 *   ... ./configure ... LIBS=/path/to/isoc23.o
 */

    .text

    .globl __isoc23_strtol
    .type __isoc23_strtol, %function
__isoc23_strtol:
    b strtol

    .globl __isoc23_strtoll
    .type __isoc23_strtoll, %function
__isoc23_strtoll:
    b strtoll

    .globl __isoc23_strtoul
    .type __isoc23_strtoul, %function
__isoc23_strtoul:
    b strtoul

    .globl __isoc23_strtoull
    .type __isoc23_strtoull, %function
__isoc23_strtoull:
    b strtoull

    .globl __isoc23_strtoimax
    .type __isoc23_strtoimax, %function
__isoc23_strtoimax:
    b strtoimax

    .globl __isoc23_strtoumax
    .type __isoc23_strtoumax, %function
__isoc23_strtoumax:
    b strtoumax

    .globl __isoc23_sscanf
    .type __isoc23_sscanf, %function
__isoc23_sscanf:
    b sscanf

    .globl __isoc23_fscanf
    .type __isoc23_fscanf, %function
__isoc23_fscanf:
    b fscanf

    .globl __isoc23_scanf
    .type __isoc23_scanf, %function
__isoc23_scanf:
    b scanf

    .globl __isoc23_vsscanf
    .type __isoc23_vsscanf, %function
__isoc23_vsscanf:
    b vsscanf

    .globl __isoc23_vfscanf
    .type __isoc23_vfscanf, %function
__isoc23_vfscanf:
    b vfscanf
