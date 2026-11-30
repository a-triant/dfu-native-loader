/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DFU_GRAPHICS_H
#define DFU_GRAPHICS_H

#include <stddef.h>
#include <stdint.h>

typedef struct dfu_osk dfu_osk;
typedef struct nxloader_module nxloader_module;

typedef enum dfu_graphics_stage {
    DFU_GRAPHICS_NOT_ATTEMPTED = 0,
    DFU_GRAPHICS_PROVIDER_FOUND = 1,
    DFU_GRAPHICS_EGL_INITIALIZED = 2,
    DFU_GRAPHICS_CONTEXT_CREATED = 3,
    DFU_GRAPHICS_DRAWABLE_VALID = 4,
    DFU_GRAPHICS_FIRST_PRESENT = 5,
    DFU_GRAPHICS_FAILED = 6,
} dfu_graphics_stage;

typedef struct dfu_graphics_status {
    dfu_graphics_stage stage;
    int sdl_provider_found;
    int sdl_video_initialized;
    int sdl_window_created;
    int sdl_context_current;
    int egl_provider_found;
    int gles_provider_found;
    int width;
    int height;
    int requested_client_version;
    int context_client_version;
    int egl_error;
    char provider[64];
    char gles_version[96];
    char failure[160];
    uint64_t guest_swap_calls;
    uint64_t host_swap_calls;
    uint64_t first_guest_swap_ns;
    uint64_t last_guest_swap_ns;
    uint64_t first_host_swap_ns;
    uint64_t last_host_swap_ns;
    uint64_t sdl_events_pumped;
    uint64_t sdl_quit_events;
    uint64_t sdl_focus_lost_events;
    uint64_t sdl_focus_gained_events;
    uint64_t sdl_device_removed_events;
    int sdl_event_pump_available;
} dfu_graphics_status;

/* Distinguish a diagnostic automation timeout from an unavailable optional
 * SDL event pump.  The runtime turns this value into a bounded frame-loop
 * callback stop; normal launches never produce it. */
#define DFU_GRAPHICS_PUMP_AUTOMATED_ABORT (-2)
#define DFU_GRAPHICS_PUMP_QUIT 1

/* Import-provider lookup for egl* and gl* names.  The handles remain live for
 * the process lifetime, which is required because guest relocation slots hold
 * their addresses. */
void *dfu_graphics_lookup(const char *name);
/* Raw provider symbols for loader-internal modules that must bypass the guest
 * facade wrappers (the EGL/GL libraries are loaded local to the provider). */
void *dfu_graphics_raw_egl_symbol(const char *name);
void *dfu_graphics_raw_gl_symbol(const char *name);

void dfu_graphics_status_init(dfu_graphics_status *status);
int dfu_graphics_prepare(dfu_graphics_status *status, int width, int height);
int dfu_graphics_present_once(dfu_graphics_status *status);
void dfu_graphics_set_input_target(void *env, void *player);
void dfu_graphics_set_osk_state(dfu_osk *state);
/* Managed entry points the input layer may call on an owner edge.  Each is
 * optional: when the runtime cannot resolve the managed method the chord is
 * declined and the button stays ordinary gameplay input. */
typedef int (*dfu_graphics_optimization_manager_open_fn)(void);
void dfu_graphics_set_optimization_manager_open(
    dfu_graphics_optimization_manager_open_fn open);
void dfu_graphics_configure_setup_wizard_gate(
    const nxloader_module *il2cpp, int wait_for_native_render,
    int require_optimization_manager_inactive,
    int nonmodal_controls_entry_disabled);
void dfu_graphics_note_native_render_ready(void);
int dfu_graphics_automated_input_start(void);
/* Diagnostic-only frame hint for managed boundary receipts.  The value is
 * the next host frame that will be presented on the current render thread. */
uint64_t dfu_graphics_next_host_frame_number(void);
/* Diagnostic-only: request the next available host frame readback under a
 * bounded, known label.  It has no effect unless DFU_FRAME_PROOF_DIR is set. */
void dfu_graphics_request_frame_proof(const char *label);
/* Request the normal render-thread/frame-loop quit boundary.  This is used by
 * the bounded global controller exit gesture; it never kills the process. */
void dfu_graphics_request_quit(void);
int dfu_graphics_pump_events(uint64_t *events_pumped, uint64_t *quit_events,
                             uint64_t *focus_lost_events,
                             uint64_t *focus_gained_events,
                             uint64_t *device_removed_events);
void dfu_graphics_shutdown(dfu_graphics_status *status);

/* First-run progress screen. Only valid after dfu_graphics_prepare has created
 * the window; draws one frame and presents it through the SDL window. The
 * fraction is the coarse preparation phase, not a byte count. */
int dfu_graphics_splash_frame(const char *title, const char *phase,
                              const char *detail, float fraction);



const char *dfu_graphics_stage_string(dfu_graphics_stage stage);

#endif /* DFU_GRAPHICS_H */
