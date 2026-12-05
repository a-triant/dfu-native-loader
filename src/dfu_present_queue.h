/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_PRESENT_QUEUE_H
#define DFU_PRESENT_QUEUE_H

#include <stdint.h>

/*
 * Queue presentation for the KMSDRM path.
 *
 * When DFU_PRESENT_QUEUE=1 the loader renders the guest into its own GBM
 * buffers (imported as EGLImages and bound as FBO 0) and flips the previous
 * frame instead of calling eglSwapBuffers, so the render thread never waits
 * for the GPU to finish the current frame.  Every entry point fails closed:
 * if anything is unsupported the loader keeps the stock SDL present.
 */

int dfu_present_queue_enabled(void);
int dfu_present_queue_active(void);
int dfu_present_queue_redirects_guest(void);
int dfu_present_queue_init(int width, int height);
void dfu_present_queue_set_guest_size(int width, int height, int drawable_width,
                                      int drawable_height);
void dfu_present_queue_bind_target(void);
unsigned dfu_present_queue_map_fbo(unsigned framebuffer);
int dfu_present_queue_blit_guest_to_default(int dst_width, int dst_height);
unsigned dfu_present_queue_current_fbo(void);
void dfu_present_queue_bind_raw(unsigned target, unsigned framebuffer);
int dfu_present_queue_bind_ready(void);
int dfu_present_queue_guest_size(int *width, int *height);
int dfu_present_queue_guest_target_ready(void);
int dfu_present_queue_submit(uint64_t *block_ns);
void dfu_present_queue_shutdown(void);

#endif /* DFU_PRESENT_QUEUE_H */
