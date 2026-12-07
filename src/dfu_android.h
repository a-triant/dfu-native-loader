/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_ANDROID_H
#define DFU_ANDROID_H

#include <stddef.h>
#include <stdint.h>

typedef struct dfu_native_window dfu_native_window;
typedef struct dfu_looper dfu_looper;

/* Android window/looper/media/sensor provider lookup used by the import
 * registry.  Optional weak image symbols are intentionally not returned. */
void *dfu_android_lookup(const char *name);

/* Safe unavailable policy for strong peripheral Android APIs. */
int dfu_android_is_peripheral_symbol(const char *name);

dfu_native_window *dfu_android_window_from_surface(void *surface);
void dfu_android_window_set_size(int width, int height);
void dfu_android_drawable_size_refresh(int width, int height);
void dfu_android_guest_surface_note(int width, int height);
int dfu_android_guest_surface_size(int *width, int *height);
void dfu_android_display_get_size(int *width, int *height);
int dfu_android_window_get_size(const dfu_native_window *window, int *width,
                                int *height);

dfu_looper *dfu_android_looper_for_thread(void);
dfu_looper *dfu_android_looper_prepare(int options);
void dfu_android_looper_wake(dfu_looper *looper);

/* Host tests and the runtime receipt use these to verify that unavailable
 * media/sensor paths do not silently report success. */
int dfu_android_unavailable_status(void);

#endif /* DFU_ANDROID_H */
