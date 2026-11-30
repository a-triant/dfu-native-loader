/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Host dependency preflight.
 *
 * The loader links only libc/libm/libpthread/libdl; every graphics provider is
 * opened with dlopen much later. That makes a missing SDL2 invisible today: the
 * graphics path quietly falls back to a raw pbuffer that can never present a
 * frame, which on a handheld looks like a black screen with no explanation.
 * This module answers the question before any guest code runs, in one line per
 * provider, so a broken host names itself.
 */
#ifndef DFU_PREFLIGHT_H
#define DFU_PREFLIGHT_H

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Returns 0 when the port can start, -1 when a provider the runtime cannot do
 * without is missing. Prints "[PRV2 DEP] ..." lines either way.
 *
 * allow_missing_sdl: treat SDL2 as optional (diagnostic only; without SDL2 the
 * runtime has no authentic window present boundary).
 */
int dfu_preflight_check(int allow_missing_sdl);

/*
 * Returns 1 when every name in the NULL-terminated list resolves in the given
 * handle. Exposed so the host tests can exercise the real lookup without
 * depending on which graphics stack the test machine happens to have.
 */
int dfu_preflight_symbols_present(void *handle, const char *const *symbols);

#ifdef __cplusplus
}
#endif

#endif /* DFU_PREFLIGHT_H */
