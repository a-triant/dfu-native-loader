/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_graphics.h"
#include "dfu_automated_input.h"
#include "dfu_android.h"
#if defined(DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD)
#include "dfu_controller_profiles.h"
#endif
#if defined(DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME)
#include "dfu_controller_settings.h"
#endif
#include "dfu_diagnostics.h"
#include "dfu_exit_gesture.h"
#include "dfu_fn_service.h"
#include "dfu_frame_timing.h"
#include "dfu_input_contract.h"
#include "dfu_input_failure_diagnostics.h"
#include "dfu_input_policy.h"
#include "dfu_jni.h"
#include "dfu_osk.h"
#include "dfu_perf_observatory.h"
#include "dfu_perf_render_graph.h"
#include "dfu_performance_osd.h"
#include "dfu_phase26_mapping.h"
#include "dfu_pointer.h"
#include "dfu_present_queue.h"
#include "dfu_sdl_identity.h"
#if defined(DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME)
#include "dfu_setup_wizard_gate.h"
#endif
#include "dfu_ui_activation.h"
#include "dfu_ui_snap.h"
#include "dfu_visual_cursor.h"

#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <math.h>
#include <stddef.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

typedef void *EGLDisplay;
typedef void *EGLConfig;
typedef void *EGLSurface;
typedef void *EGLContext;
typedef unsigned int EGLBoolean;
typedef int EGLint;
typedef void *EGLNativeDisplayType;
typedef void *EGLNativeWindowType;

#define EGL_DEFAULT_DISPLAY ((EGLNativeDisplayType)0)
#define EGL_NO_DISPLAY ((EGLDisplay)0)
#define EGL_NO_SURFACE ((EGLSurface)0)
#define EGL_NO_CONTEXT ((EGLContext)0)
#define EGL_NONE 0x3038
#define EGL_RENDERABLE_TYPE 0x3040
#define EGL_SURFACE_TYPE 0x3033
#define EGL_PBUFFER_BIT 0x0001
#define EGL_WINDOW_BIT 0x0004
#define EGL_OPENGL_ES2_BIT 0x0004
#define EGL_OPENGL_ES3_BIT_KHR 0x0040
#define EGL_RED_SIZE 0x3024
#define EGL_GREEN_SIZE 0x3023
#define EGL_BLUE_SIZE 0x3022
#define EGL_ALPHA_SIZE 0x3021
#define EGL_BUFFER_SIZE 0x3020
#define EGL_DEPTH_SIZE 0x3025
#define EGL_STENCIL_SIZE 0x3026
#define EGL_CONFIG_ID 0x3028
#define EGL_CONFIG_CAVEAT 0x3027
#define EGL_COLOR_BUFFER_TYPE 0x303f
#define EGL_RGB_BUFFER 0x308e
#define EGL_NATIVE_RENDERABLE 0x302d
#define EGL_CONFORMANT 0x3042
#define EGL_WIDTH 0x3057
#define EGL_HEIGHT 0x3056
#define EGL_RENDER_BUFFER 0x3086
#define EGL_BACK_BUFFER 0x3084
#define EGL_CONTEXT_CLIENT_VERSION 0x3098
#define EGL_OPENGL_ES_API 0x30a0
#define EGL_DRAW 0x3059
#define EGL_READ 0x305a
#define EGL_VENDOR 0x3053
#define EGL_VERSION 0x3054
#define EGL_EXTENSIONS 0x3055
#define EGL_CLIENT_APIS 0x308d
#define EGL_SUCCESS 0x3000
#define EGL_NOT_INITIALIZED 0x3001
#define EGL_BAD_DISPLAY 0x3008
#define EGL_BAD_CONTEXT 0x3006
#define EGL_BAD_SURFACE 0x300d
#define EGL_BAD_PARAMETER 0x300c
#define EGL_TRUE 1u
#define EGL_FALSE 0u

#define DFU_GL_VIEWPORT 0x0BA2u
/* In ES3 GL_FRAMEBUFFER_BINDING is an alias of GL_DRAW_FRAMEBUFFER_BINDING. */
#define DFU_GL_FRAMEBUFFER_BINDING 0x8CA6u
#define DFU_GL_READ_FRAMEBUFFER_BINDING 0x8CAAu
#define DFU_GL_FRAMEBUFFER 0x8D40u
#define DFU_GL_DRAW_FRAMEBUFFER 0x8CA9u
#define DFU_GL_READ_FRAMEBUFFER 0x8CA8u
#define DFU_GL_PACK_ALIGNMENT 0x0D05u
#define DFU_GL_RGBA 0x1908u
#define DFU_GL_UNSIGNED_BYTE 0x1401u
#define DFU_GL_FLOAT 0x1406u
#define DFU_GL_TRIANGLES 0x0004u
#define DFU_GL_ARRAY_BUFFER 0x8892u
#define DFU_GL_ARRAY_BUFFER_BINDING 0x8894u
#define DFU_GL_STREAM_DRAW 0x88E0u
#define DFU_GL_CURRENT_PROGRAM 0x8B8Du
#define DFU_GL_VERTEX_ATTRIB_ARRAY_ENABLED 0x8622u
#define DFU_GL_VERTEX_ATTRIB_ARRAY_SIZE 0x8623u
#define DFU_GL_VERTEX_ATTRIB_ARRAY_TYPE 0x8625u
#define DFU_GL_VERTEX_ATTRIB_ARRAY_NORMALIZED 0x886Au
#define DFU_GL_VERTEX_ATTRIB_ARRAY_STRIDE 0x8624u
#define DFU_GL_VERTEX_ATTRIB_ARRAY_POINTER 0x8645u
#define DFU_GL_BLEND 0x0BE2u
#define DFU_GL_DEPTH_TEST 0x0B71u
#define DFU_GL_CULL_FACE 0x0B44u
#define DFU_GL_SCISSOR_TEST 0x0C11u
#define DFU_GL_STENCIL_TEST 0x0B90u
#define DFU_GL_COLOR_WRITEMASK 0x0C23u
#define DFU_GL_BLEND_SRC_RGB 0x80C9u
#define DFU_GL_BLEND_DST_RGB 0x80C8u
#define DFU_GL_BLEND_SRC_ALPHA 0x80CBu
#define DFU_GL_BLEND_DST_ALPHA 0x80CAu
#define DFU_GL_SRC_ALPHA 0x0302u
#define DFU_GL_ONE_MINUS_SRC_ALPHA 0x0303u
#define DFU_GL_FALSE 0u
#define DFU_GL_TRUE 1u

/* One 60 Hz poll at the historical 8 pixels/poll is approximately
 * 480 pixels/second.  The live frame loop can poll twice per guest frame, so
 * retain that intended speed in wall-clock time instead of multiplying it by
 * the number of polls. */
#define DFU_POINTER_PIXELS_PER_SECOND 480.0f
#define DFU_GL_VERTEX_SHADER 0x8B31u
#define DFU_GL_FRAGMENT_SHADER 0x8B30u
#define DFU_GL_COMPILE_STATUS 0x8B81u
#define DFU_GL_LINK_STATUS 0x8B82u
#define DFU_GL_INFO_LOG_LENGTH 0x8B84u

typedef EGLDisplay (*egl_get_display_fn)(EGLNativeDisplayType);
typedef EGLBoolean (*egl_initialize_fn)(EGLDisplay, EGLint *, EGLint *);
typedef EGLBoolean (*egl_terminate_fn)(EGLDisplay);
typedef EGLBoolean (*egl_bind_api_fn)(EGLint);
typedef EGLBoolean (*egl_choose_config_fn)(EGLDisplay, const EGLint *,
                                           EGLConfig *, EGLint, EGLint *);
typedef EGLBoolean (*egl_get_configs_fn)(EGLDisplay, EGLConfig *, EGLint,
                                         EGLint *);
typedef EGLBoolean (*egl_get_config_attrib_fn)(EGLDisplay, EGLConfig, EGLint,
                                               EGLint *);
typedef EGLContext (*egl_create_context_fn)(EGLDisplay, EGLConfig, EGLContext,
                                            const EGLint *);
typedef EGLBoolean (*egl_query_context_fn)(EGLDisplay, EGLContext, EGLint,
                                           EGLint *);
typedef EGLSurface (*egl_create_window_fn)(EGLDisplay, EGLConfig,
                                           EGLNativeWindowType, const EGLint *);
typedef EGLSurface (*egl_create_pbuffer_fn)(EGLDisplay, EGLConfig,
                                            const EGLint *);
typedef EGLBoolean (*egl_make_current_fn)(EGLDisplay, EGLSurface, EGLSurface,
                                          EGLContext);
typedef EGLContext (*egl_get_current_context_fn)(void);
typedef EGLDisplay (*egl_get_current_display_fn)(void);
typedef EGLSurface (*egl_get_current_surface_fn)(EGLint);
typedef EGLBoolean (*egl_query_surface_fn)(EGLDisplay, EGLSurface, EGLint,
                                           EGLint *);
typedef EGLBoolean (*egl_swap_buffers_fn)(EGLDisplay, EGLSurface);
typedef EGLBoolean (*egl_destroy_surface_fn)(EGLDisplay, EGLSurface);
typedef EGLBoolean (*egl_destroy_context_fn)(EGLDisplay, EGLContext);
typedef EGLint (*egl_get_error_fn)(void);
typedef const char *(*egl_query_string_fn)(EGLDisplay, EGLint);
typedef EGLBoolean (*egl_surface_attrib_fn)(EGLDisplay, EGLSurface, EGLint,
                                            EGLint);
typedef EGLBoolean (*egl_swap_interval_fn)(EGLDisplay, EGLint);
typedef EGLBoolean (*egl_release_thread_fn)(void);
typedef EGLBoolean (*egl_wait_client_fn)(void);
typedef EGLBoolean (*egl_wait_gl_fn)(void);
typedef EGLBoolean (*egl_wait_native_fn)(EGLint);
typedef void (*egl_proc_address_fn)(void);
typedef egl_proc_address_fn (*egl_get_proc_address_fn)(const char *);

typedef void (*gl_get_integerv_fn)(unsigned, int *);
typedef void (*gl_pixel_storei_fn)(unsigned, int);
typedef void (*gl_read_pixels_fn)(int, int, int, int, unsigned, unsigned,
                                  void *);
typedef unsigned int dfu_gl_uint;
typedef int dfu_gl_int;
typedef int dfu_gl_sizei;
typedef ptrdiff_t dfu_gl_sizeiptr;
typedef unsigned char dfu_gl_boolean;
typedef dfu_gl_uint (*gl_create_shader_fn)(unsigned);
typedef void (*gl_shader_source_fn)(dfu_gl_uint, dfu_gl_sizei,
                                    const char *const *, const dfu_gl_int *);
typedef void (*gl_compile_shader_fn)(dfu_gl_uint);
typedef void (*gl_get_shader_iv_fn)(dfu_gl_uint, unsigned, dfu_gl_int *);
typedef void (*gl_get_shader_info_log_fn)(dfu_gl_uint, dfu_gl_sizei,
                                          dfu_gl_sizei *, char *);
typedef void (*gl_delete_shader_fn)(dfu_gl_uint);
typedef dfu_gl_uint (*gl_create_program_fn)(void);
typedef void (*gl_attach_shader_fn)(dfu_gl_uint, dfu_gl_uint);
typedef void (*gl_link_program_fn)(dfu_gl_uint);
typedef void (*gl_get_program_iv_fn)(dfu_gl_uint, unsigned, dfu_gl_int *);
typedef void (*gl_get_program_info_log_fn)(dfu_gl_uint, dfu_gl_sizei,
                                           dfu_gl_sizei *, char *);
typedef void (*gl_delete_program_fn)(dfu_gl_uint);
typedef void (*gl_use_program_fn)(dfu_gl_uint);
typedef dfu_gl_int (*gl_get_attrib_location_fn)(dfu_gl_uint, const char *);
typedef dfu_gl_int (*gl_get_uniform_location_fn)(dfu_gl_uint, const char *);
typedef void (*gl_uniform_2f_fn)(dfu_gl_int, float, float);
typedef void (*gl_uniform_4f_fn)(dfu_gl_int, float, float, float, float);
typedef void (*gl_gen_buffers_fn)(dfu_gl_sizei, dfu_gl_uint *);
typedef void (*gl_delete_buffers_fn)(dfu_gl_sizei, const dfu_gl_uint *);
typedef void (*gl_bind_buffer_fn)(unsigned, dfu_gl_uint);
typedef void (*gl_bind_framebuffer_fn)(unsigned, dfu_gl_uint);
typedef void (*gl_buffer_data_fn)(unsigned, dfu_gl_sizeiptr, const void *,
                                  unsigned);
typedef void (*gl_enable_vertex_attrib_array_fn)(dfu_gl_uint);
typedef void (*gl_disable_vertex_attrib_array_fn)(dfu_gl_uint);
typedef void (*gl_vertex_attrib_pointer_fn)(dfu_gl_uint, dfu_gl_int, unsigned,
                                            dfu_gl_boolean, dfu_gl_sizei,
                                            const void *);
typedef void (*gl_get_vertex_attrib_iv_fn)(dfu_gl_uint, unsigned, dfu_gl_int *);
typedef void (*gl_get_vertex_attrib_pointer_v_fn)(dfu_gl_uint, unsigned,
                                                  void **);
typedef void (*gl_draw_arrays_fn)(unsigned, dfu_gl_int, dfu_gl_sizei);
typedef void (*gl_viewport_fn)(dfu_gl_int, dfu_gl_int, dfu_gl_sizei,
                               dfu_gl_sizei);
typedef void (*gl_enable_fn)(unsigned);
typedef void (*gl_disable_fn)(unsigned);
typedef void (*gl_blend_func_fn)(unsigned, unsigned);
typedef void (*gl_blend_func_separate_fn)(unsigned, unsigned, unsigned,
                                          unsigned);
typedef void (*gl_depth_mask_fn)(dfu_gl_boolean);
typedef void (*gl_color_mask_fn)(dfu_gl_boolean, dfu_gl_boolean,
                                 dfu_gl_boolean, dfu_gl_boolean);
typedef void (*gl_get_boolean_v_fn)(unsigned, dfu_gl_boolean *);

typedef struct sdl_display_mode {
    unsigned int format;
    int width;
    int height;
    int refresh_rate;
    void *driver_data;
} sdl_display_mode;

typedef int (*sdl_was_init_fn)(unsigned int);
typedef int (*sdl_init_subsystem_fn)(unsigned int);
typedef void (*sdl_quit_subsystem_fn)(unsigned int);
typedef int (*sdl_set_hint_fn)(const char *, const char *);
typedef int (*sdl_gl_set_attribute_fn)(int, int);
typedef int (*sdl_get_desktop_display_mode_fn)(int, sdl_display_mode *);
typedef void *(*sdl_create_window_fn)(const char *, int, int, int, int,
                                      unsigned int);
typedef void (*sdl_destroy_window_fn)(void *);
typedef void *(*sdl_gl_create_context_fn)(void *);
typedef void (*sdl_gl_delete_context_fn)(void *);
typedef int (*sdl_gl_make_current_fn)(void *, void *);
typedef void *(*sdl_gl_get_current_context_fn)(void);
typedef void *(*sdl_gl_get_current_window_fn)(void);
typedef void (*sdl_gl_get_drawable_size_fn)(void *, int *, int *);
typedef void (*sdl_get_window_size_fn)(void *, int *, int *);
typedef void (*sdl_gl_swap_window_fn)(void *);
typedef void (*sdl_pump_events_fn)(void);
typedef int (*sdl_poll_event_fn)(void *);
typedef int (*sdl_gl_load_library_fn)(const char *);
typedef void (*sdl_gl_unload_library_fn)(void);
typedef void (*sdl_gl_reset_attributes_fn)(void);
typedef int (*sdl_gl_set_swap_interval_fn)(int);
typedef const char *(*sdl_get_current_video_driver_fn)(void);
typedef const char *(*sdl_get_error_fn)(void);
typedef void (*sdl_clear_error_fn)(void);
typedef int (*sdl_show_cursor_fn)(int toggle);
typedef int (*sdl_game_controller_event_state_fn)(int);
typedef int (*sdl_joystick_event_state_fn)(int);
typedef int (*sdl_num_joysticks_fn)(void);
typedef const char *(*sdl_joystick_name_for_index_fn)(int);
typedef dfu_sdl_guid (*sdl_joystick_get_device_guid_fn)(int);
typedef void (*sdl_joystick_get_guid_string_fn)(dfu_sdl_guid, char *, int);
typedef uint16_t (*sdl_joystick_get_device_u16_fn)(int);
typedef int (*sdl_joystick_get_device_type_fn)(int);
typedef int32_t (*sdl_joystick_get_device_instance_id_fn)(int);
typedef const char *(*sdl_joystick_path_for_index_fn)(int);
typedef int (*sdl_is_game_controller_fn)(int);
typedef const char *(*sdl_game_controller_name_for_index_fn)(int);
typedef char *(*sdl_game_controller_mapping_for_guid_fn)(dfu_sdl_guid);
typedef void (*sdl_free_fn)(void *);
typedef void *(*sdl_game_controller_open_fn)(int);
typedef void *(*sdl_joystick_open_fn)(int);
typedef int (*sdl_game_controller_get_button_fn)(void *, int);
typedef int16_t (*sdl_game_controller_get_axis_fn)(void *, int);
typedef void (*sdl_game_controller_update_fn)(void);
typedef void (*sdl_joystick_update_fn)(void);
typedef void (*sdl_game_controller_close_fn)(void *);
typedef void (*sdl_joystick_close_fn)(void *);

typedef union dfu_sdl_event {
    uint32_t type;
    struct {
        uint32_t type;
        uint32_t timestamp;
        uint32_t window_id;
        unsigned char event;
        unsigned char padding[43];
    } window;
    unsigned char bytes[56];
} dfu_sdl_event;

#define SDL_INIT_VIDEO 0x00000020u
#define SDL_INIT_JOYSTICK 0x00000200u
#define SDL_INIT_GAMECONTROLLER 0x00002000u
#define SDL_INIT_EVENTS 0x00004000u
#define SDL_QUIT 0x00000100u
#define SDL_WINDOWEVENT 0x00000200u
#define SDL_WINDOWEVENT_RESIZED 5u
#define SDL_WINDOWEVENT_SIZE_CHANGED 6u
#define SDL_WINDOWEVENT_FOCUS_GAINED 12u
#define SDL_WINDOWEVENT_FOCUS_LOST 13u
#define SDL_WINDOWEVENT_CLOSE 14u
#define SDL_JOYDEVICEADDED 0x605u
#define SDL_JOYDEVICEREMOVED 0x606u
#define SDL_CONTROLLERDEVICEREMOVED 0x654u
#define SDL_JOYAXISMOTION 0x600u
#define SDL_JOYHATMOTION 0x602u
#define SDL_JOYBUTTONDOWN 0x603u
#define SDL_JOYBUTTONUP 0x604u
#define SDL_CONTROLLERAXISMOTION 0x650u
#define SDL_CONTROLLERBUTTONDOWN 0x651u
#define SDL_CONTROLLERBUTTONUP 0x652u
#define SDL_CONTROLLERDEVICEADDED 0x653u
#define SDL_MOUSEMOTION 0x400u
#define SDL_MOUSEBUTTONDOWN 0x401u
#define SDL_MOUSEBUTTONUP 0x402u
#define SDL_ENABLE 1
#define SDL_DISABLE 0
#define SDL_WINDOW_OPENGL 0x00000002u
#define SDL_WINDOW_SHOWN 0x00000004u
#define SDL_WINDOW_HIDDEN 0x00000008u
#define SDL_WINDOW_FULLSCREEN_DESKTOP 0x00001001u
#define SDL_WINDOWPOS_CENTERED 0x2fff0000
#define SDL_GL_RED_SIZE 0
#define SDL_GL_GREEN_SIZE 1
#define SDL_GL_BLUE_SIZE 2
#define SDL_GL_ALPHA_SIZE 3
#define SDL_GL_DOUBLEBUFFER 5
#define SDL_GL_DEPTH_SIZE 6
#define SDL_GL_STENCIL_SIZE 7
#define SDL_GL_CONTEXT_MAJOR_VERSION 17
#define SDL_GL_CONTEXT_MINOR_VERSION 18
#define SDL_GL_CONTEXT_PROFILE_MASK 21
#define SDL_GL_CONTEXT_PROFILE_ES 0x0004
#define SDL_GL_SHARE_WITH_CURRENT_CONTEXT 20

typedef struct dfu_sdl_surface {
    uint32_t magic;
    int is_window;
    int width;
    int height;
} dfu_sdl_surface;

typedef struct dfu_sdl_context {
    uint32_t magic;
    void *sdl_context;
    EGLSurface draw;
    EGLSurface read;
    int client_version;
} dfu_sdl_context;

#define DFU_SDL_SURFACE_MAGIC UINT32_C(0x44535552)
#define DFU_SDL_CONTEXT_MAGIC UINT32_C(0x44534354)

static void *egl_handle;
static void *gles_handle;
static void *sdl_handle;
static EGLDisplay display;
static EGLSurface surface;
static EGLContext context;
static egl_make_current_fn egl_make_current_pointer;
static egl_destroy_surface_fn egl_destroy_surface_pointer;
static egl_destroy_context_fn egl_destroy_context_pointer;
static egl_terminate_fn egl_terminate_pointer;
static egl_get_error_fn egl_get_error_pointer;
static egl_get_current_context_fn native_egl_current_context;

static sdl_was_init_fn sdl_was_init_pointer;
static sdl_init_subsystem_fn sdl_init_subsystem_pointer;
static sdl_quit_subsystem_fn sdl_quit_subsystem_pointer;
static sdl_set_hint_fn sdl_set_hint_pointer;
static sdl_gl_set_attribute_fn sdl_gl_set_attribute_pointer;
static sdl_get_desktop_display_mode_fn sdl_get_desktop_display_mode_pointer;
static sdl_create_window_fn sdl_create_window_pointer;
static sdl_destroy_window_fn sdl_destroy_window_pointer;
static sdl_gl_create_context_fn sdl_gl_create_context_pointer;
static sdl_gl_delete_context_fn sdl_gl_delete_context_pointer;
static sdl_gl_make_current_fn sdl_gl_make_current_pointer;
static sdl_gl_get_current_context_fn sdl_gl_get_current_context_pointer;
static sdl_gl_get_current_window_fn sdl_gl_get_current_window_pointer;
static sdl_gl_get_drawable_size_fn sdl_gl_get_drawable_size_pointer;
static sdl_get_window_size_fn sdl_get_window_size_pointer;
static sdl_gl_swap_window_fn sdl_gl_swap_window_pointer;
static sdl_pump_events_fn sdl_pump_events_pointer;
static sdl_poll_event_fn sdl_poll_event_pointer;
static sdl_gl_load_library_fn sdl_gl_load_library_pointer;
static sdl_gl_unload_library_fn sdl_gl_unload_library_pointer;
static sdl_gl_reset_attributes_fn sdl_gl_reset_attributes_pointer;
static sdl_gl_set_swap_interval_fn sdl_gl_set_swap_interval_pointer;
static sdl_get_current_video_driver_fn sdl_get_current_video_driver_pointer;
static sdl_get_error_fn sdl_get_error_pointer;
static sdl_clear_error_fn sdl_clear_error_pointer;
static sdl_show_cursor_fn sdl_show_cursor_pointer;
static sdl_game_controller_event_state_fn
    sdl_game_controller_event_state_pointer;
static sdl_joystick_event_state_fn sdl_joystick_event_state_pointer;
static sdl_num_joysticks_fn sdl_num_joysticks_pointer;
static sdl_joystick_name_for_index_fn sdl_joystick_name_for_index_pointer;
static sdl_joystick_get_device_guid_fn
    sdl_joystick_get_device_guid_pointer;
static sdl_joystick_get_guid_string_fn
    sdl_joystick_get_guid_string_pointer;
static sdl_joystick_get_device_u16_fn sdl_joystick_get_device_vendor_pointer;
static sdl_joystick_get_device_u16_fn sdl_joystick_get_device_product_pointer;
static sdl_joystick_get_device_u16_fn
    sdl_joystick_get_device_product_version_pointer;
static sdl_joystick_get_device_type_fn sdl_joystick_get_device_type_pointer;
static sdl_joystick_get_device_instance_id_fn
    sdl_joystick_get_device_instance_id_pointer;
static sdl_joystick_path_for_index_fn sdl_joystick_path_for_index_pointer;
static sdl_is_game_controller_fn sdl_is_game_controller_pointer;
static sdl_game_controller_name_for_index_fn
    sdl_game_controller_name_for_index_pointer;
static sdl_game_controller_mapping_for_guid_fn
    sdl_game_controller_mapping_for_guid_pointer;
static sdl_free_fn sdl_free_pointer;
static sdl_game_controller_open_fn sdl_game_controller_open_pointer;
static int (*sdl_game_controller_add_mappings_pointer)(const char *file);
static sdl_joystick_open_fn sdl_joystick_open_pointer;
static sdl_game_controller_get_button_fn
    sdl_game_controller_get_button_pointer;
static sdl_game_controller_get_axis_fn sdl_game_controller_get_axis_pointer;
static sdl_game_controller_update_fn sdl_game_controller_update_pointer;
static sdl_joystick_update_fn sdl_joystick_update_pointer;
static sdl_game_controller_close_fn sdl_game_controller_close_pointer;
static sdl_joystick_close_fn sdl_joystick_close_pointer;

static int sdl_input_initialized_by_loader;
static void *sdl_input_controller;
static void *sdl_input_joystick;
static void *dfu_input_env;
static void *dfu_input_player;
static void *dfu_input_inject;
static dfu_graphics_optimization_manager_open_fn
    dfu_input_optimization_manager_open;
static dfu_input_contract_state dfu_input_state;
/* Event-thread ownership. Track actual guest key delivery separately from
 * modal/pointer logical state, which can be consumed without a guest key. */
static unsigned dfu_input_guest_buttons_down;
static unsigned dfu_input_osk_deferred_buttons;
static int dfu_input_guest_motion_active;
static int dfu_input_osk_deferred_motion;
static int dfu_input_osk_suppressed;
static void dfu_input_suppress_for_osk(void);
static void dfu_input_reconcile_after_osk(void);

static int16_t dfu_input_raw_axes[DFU_INPUT_CONTRACT_AXIS_COUNT];
static int16_t dfu_input_physical_left_axes[2];
static int dfu_input_travel_cursor_owned;
static int dfu_input_travel_physical_r1_down;
static int dfu_input_travel_pan_key_down;
static int dfu_input_vid_player_was_active;
static uint64_t dfu_input_last_motion_sequence;
static uint64_t dfu_input_last_motion_poll_sequence;
static uint64_t dfu_input_sample_sequence;
static uint64_t dfu_input_poll_sequence;
static unsigned dfu_input_diag_count;
static unsigned dfu_input_button_diag_count;
static unsigned dfu_input_key_diag_count;
static unsigned dfu_input_console_scroll_diag_count;
static unsigned dfu_fn_history_diag_count;
static unsigned dfu_fn_dpad_diag_count;
static unsigned dfu_fn_poll_diag_count;
static unsigned console_route_diag_count;
static unsigned dfu_fn_profile_diag_count;
/* History edges consumed by the native console bridge.  Bit 0 = D-pad Up,
 * bit 1 = D-pad Down, bit 2 = L1, bit 3 = R1.  The matching release is
 * swallowed even when the console closed in between. */
static unsigned dfu_fn_history_owned_mask;
static int dfu_input_modal_close_button = -1;
static unsigned dfu_input_poll_diag_count;
static int dfu_input_automated_enumerated_diag;
static int dfu_input_automated_selected_diag;
static int dfu_input_automated_opened_diag;
static int dfu_input_automated_selected_index = -1;
static int dfu_input_automated_selected_instance = -1;
static int dfu_input_controller_instance = -1;
static int dfu_input_phase13_polled_buttons[2];
static int dfu_input_phase13_polled_buttons_valid;
static int16_t dfu_phase26_polled_axes[DFU_INPUT_CONTRACT_AXIS_COUNT];
static unsigned char dfu_phase26_polled_axes_valid[
    DFU_INPUT_CONTRACT_AXIS_COUNT];
static unsigned char dfu_phase26_polled_buttons[
    DFU_INPUT_CONTRACT_BUTTON_COUNT];
static unsigned char dfu_phase26_polled_buttons_valid;
static signed char dfu_phase26_sdl_axis_last_bucket[2][16];
static unsigned char dfu_phase26_sdl_axis_bucket_valid[2][16];
static unsigned char dfu_phase26_sdl_hat_last[16];
static unsigned char dfu_phase26_sdl_hat_valid[16];
static int dfu_input_active;
static dfu_osk *dfu_input_osk;
#if defined(DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME)
static dfu_controller_settings dfu_input_controller_settings;
static dfu_setup_wizard_gate dfu_input_setup_wizard_gate;
static int dfu_input_setup_gate_waits_for_native_render;
static int dfu_input_setup_options_active;
static int dfu_input_nonmodal_controls_entry_disabled;
static int dfu_input_optimization_manager_owns_interface;
static unsigned dfu_input_manager_dpad_held_mask;
static int dfu_input_setup_suppress_next_swap;
static int dfu_input_settings_opening;
static uint64_t dfu_input_settings_physical_mask;
static uint32_t dfu_input_settings_active_axes;
static uint32_t dfu_input_settings_axis_release_fence;
#endif
static dfu_fn_service dfu_input_fn_service;
#if defined(DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD)
static dfu_controller_profile dfu_input_controller_profile;
static dfu_controller_profile_input dfu_input_profile_input;
static dfu_controller_profile_sync dfu_input_profile_sync = {
    .notify_fd = -1,
    .watch_descriptor = -1,
};
static char dfu_input_controller_profile_directory[
    DFU_CONTROLLER_PROFILE_DIRECTORY_MAX];
static int dfu_input_profile_active;
#endif
static dfu_exit_gesture dfu_input_exit_gesture;
static dfu_performance_osd dfu_input_performance;
static dfu_ui_snap dfu_input_ui_snap;
static int dfu_input_pointer_mode;
static int dfu_input_publish_devices;
static int dfu_input_event_device;
static int dfu_input_pointer_initialized;
static int dfu_input_pointer_test_done;
static int dfu_input_pointer_button_down;
/* The pointer bridge is owned by the pump thread; the presenting thread reads
 * it while building the overlay.  Publish an immutable per-frame copy instead
 * of letting the swap thread observe a half-written struct: the writer bumps
 * the sequence to odd, copies, then bumps it to even, and the reader retries
 * (and skips this frame) rather than drawing torn coordinates. */
static dfu_pointer_state dfu_input_pointer;
static dfu_pointer_state dfu_input_pointer_published;
static _Atomic unsigned dfu_input_pointer_publish_sequence;

static void dfu_input_pointer_publish(void)
{
    unsigned sequence = __atomic_load_n(&dfu_input_pointer_publish_sequence,
                                        __ATOMIC_RELAXED);

    __atomic_store_n(&dfu_input_pointer_publish_sequence, sequence + 1u,
                     __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    dfu_input_pointer_published = dfu_input_pointer;
    __atomic_store_n(&dfu_input_pointer_publish_sequence, sequence + 2u,
                     __ATOMIC_RELEASE);
}

static int dfu_input_pointer_frame_snapshot(dfu_pointer_state *result)
{
    unsigned attempt;

    if (!result)
        return 0;
    for (attempt = 0; attempt < 4u; ++attempt) {
        unsigned sequence = __atomic_load_n(&dfu_input_pointer_publish_sequence,
                                            __ATOMIC_ACQUIRE);

        if ((sequence & 1u) != 0u)
            continue;
        *result = dfu_input_pointer_published;
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (__atomic_load_n(&dfu_input_pointer_publish_sequence,
                            __ATOMIC_ACQUIRE) == sequence)
            return 1;
    }
    return 0;
}

static dfu_ui_activation_state dfu_input_ui_activation;
static float dfu_input_ui_activation_x;
static float dfu_input_ui_activation_y;
static uint64_t dfu_input_pointer_last_update_ns;
static int dfu_input_pointer_contract_diag = -1;
static int sdl_facade_active;
static int sdl_window_width;
static int sdl_window_height;
static int sdl_drawable_width;
static int sdl_drawable_height;
static int dfu_graphics_quit_requested;
/* The OSK model is advanced by the pump thread and rendered by the presenting
 * thread.  The pump publishes one complete draw state per frame under this
 * lock and the overlay copies that publication; the live model is never read
 * across threads and the GL work stays outside the lock.  Only this
 * translation unit touches it, so it cannot invert against the SDL
 * swap/context locks. */
static pthread_mutex_t dfu_osk_model_lock = PTHREAD_MUTEX_INITIALIZER;
typedef struct dfu_input_pointer_activation_geometry {
    float visible_cursor_x;
    float visible_cursor_y;
    float injected_click_x;
    float injected_click_y;
    int unity_surface_width;
    int unity_surface_height;
    int sdl_window_width;
    int sdl_window_height;
    int sdl_drawable_width;
    int sdl_drawable_height;
    int viewport[4];
    const char *transform;
    int valid;
} dfu_input_pointer_activation_geometry;
static dfu_input_pointer_activation_geometry dfu_input_activation_geometry;
static unsigned dfu_input_pointer_activation_diag_count;
static int dfu_input_live_viewport[4];
static int dfu_input_live_viewport_valid;
static void *lookup_handle(void *handle, const char *name);
static uint64_t dfu_graphics_monotonic_nanos(void);
static void dfu_sdl_gl_swap_window(void *window);
static void dfu_input_update_event_geometry(void);
static void dfu_input_refresh_live_viewport(void);
static void dfu_input_release_active_state(void);
static void dfu_input_set_button_direct(int button, int down);
#if defined(DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME)
static int dfu_input_controller_settings_consume_button(int button, int down);
static int dfu_input_pointer_activation_context(float *x, float *y);
static void dfu_controller_settings_refresh_gate(void);
static void dfu_controller_settings_fence_axes(void);
static void dfu_controller_settings_sample_axes(void);
static void dfu_controller_settings_sync_osk(void);
static void dfu_controller_settings_draw(void);
static uint32_t dfu_input_controller_settings_osk_held_mask(void);
#endif
static void dfu_input_release_fn_companion(int button);
static void dfu_input_sync_travel_map_state(void);
static void dfu_input_dispatch_normal_button(void *opaque, int button,
                                             int down);
static void dfu_input_exit_request(void *opaque);
#if defined(DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD)
static void dfu_input_profile_action_dispatch(
    void *opaque, dfu_controller_action action, int down);
#endif

typedef struct dfu_visual_cursor_gl_api {
    gl_get_integerv_fn get_integerv;
    gl_get_boolean_v_fn get_boolean_v;
    gl_create_shader_fn create_shader;
    gl_shader_source_fn shader_source;
    gl_compile_shader_fn compile_shader;
    gl_get_shader_iv_fn get_shader_iv;
    gl_get_shader_info_log_fn get_shader_info_log;
    gl_delete_shader_fn delete_shader;
    gl_create_program_fn create_program;
    gl_attach_shader_fn attach_shader;
    gl_link_program_fn link_program;
    gl_get_program_iv_fn get_program_iv;
    gl_get_program_info_log_fn get_program_info_log;
    gl_delete_program_fn delete_program;
    gl_use_program_fn use_program;
    gl_get_attrib_location_fn get_attrib_location;
    gl_get_uniform_location_fn get_uniform_location;
    gl_uniform_2f_fn uniform_2f;
    gl_uniform_4f_fn uniform_4f;
    gl_gen_buffers_fn gen_buffers;
    gl_delete_buffers_fn delete_buffers;
    gl_bind_buffer_fn bind_buffer;
    gl_bind_framebuffer_fn bind_framebuffer;
    gl_buffer_data_fn buffer_data;
    gl_enable_vertex_attrib_array_fn enable_vertex_attrib_array;
    gl_disable_vertex_attrib_array_fn disable_vertex_attrib_array;
    gl_vertex_attrib_pointer_fn vertex_attrib_pointer;
    gl_get_vertex_attrib_iv_fn get_vertex_attrib_iv;
    gl_get_vertex_attrib_pointer_v_fn get_vertex_attrib_pointer_v;
    gl_draw_arrays_fn draw_arrays;
    gl_viewport_fn viewport;
    gl_enable_fn enable;
    gl_disable_fn disable;
    gl_blend_func_fn blend_func;
    gl_blend_func_separate_fn blend_func_separate;
    gl_depth_mask_fn depth_mask;
    gl_color_mask_fn color_mask;
} dfu_visual_cursor_gl_api;

typedef struct dfu_visual_cursor_gl_state {
    int viewport[4];
    int framebuffer;
    int read_framebuffer;
    int current_program;
    int array_buffer;
    int blend_src_rgb;
    int blend_dst_rgb;
    int blend_src_alpha;
    int blend_dst_alpha;
    int blend_enabled;
    int depth_enabled;
    int cull_enabled;
    int scissor_enabled;
    int stencil_enabled;
    int vertex_attrib_enabled;
    int vertex_attrib_size;
    int vertex_attrib_type;
    int vertex_attrib_normalized;
    int vertex_attrib_stride;
    void *vertex_attrib_pointer;
    dfu_gl_boolean depth_mask;
    dfu_gl_boolean color_mask[4];
} dfu_visual_cursor_gl_state;

static dfu_visual_cursor_gl_api dfu_visual_cursor_gl;
static int dfu_visual_cursor_gl_loaded;
static dfu_gl_uint dfu_visual_cursor_program;
static dfu_gl_uint dfu_visual_cursor_vbo;
static dfu_gl_int dfu_visual_cursor_position_location = -1;
static dfu_gl_int dfu_visual_cursor_resolution_location = -1;
static dfu_gl_int dfu_visual_cursor_color_location = -1;
static int dfu_visual_cursor_enabled_state = -1;
static unsigned dfu_visual_cursor_diag_count;
static int dfu_visual_cursor_last_draw_valid;
static float dfu_visual_cursor_last_x;
static float dfu_visual_cursor_last_y;

#define DFU_OSK_GL_VERTEX_CAPACITY 16384u
static dfu_visual_cursor_vertex dfu_osk_vertices[DFU_OSK_GL_VERTEX_CAPACITY];

static const char dfu_visual_cursor_vertex_shader_es3[] =
    "#version 300 es\n"
    "in vec2 a_position;\n"
    "uniform vec2 u_resolution;\n"
    "void main() {\n"
    "  vec2 zero_to_two = a_position / u_resolution * 2.0;\n"
    "  vec2 clip = zero_to_two - 1.0;\n"
    "  gl_Position = vec4(clip.x, -clip.y, 0.0, 1.0);\n"
    "}\n";

static const char dfu_visual_cursor_fragment_shader_es3[] =
    "#version 300 es\n"
    "precision mediump float;\n"
    "uniform vec4 u_color;\n"
    "out vec4 out_color;\n"
    "void main() { out_color = u_color; }\n";

static const char dfu_visual_cursor_vertex_shader_es2[] =
    "attribute vec2 a_position;\n"
    "uniform vec2 u_resolution;\n"
    "void main() {\n"
    "  vec2 zero_to_two = a_position / u_resolution * 2.0;\n"
    "  vec2 clip = zero_to_two - 1.0;\n"
    "  gl_Position = vec4(clip.x, -clip.y, 0.0, 1.0);\n"
    "}\n";

static const char dfu_visual_cursor_fragment_shader_es2[] =
    "precision mediump float;\n"
    "uniform vec4 u_color;\n"
    "void main() { gl_FragColor = u_color; }\n";

static void dfu_visual_cursor_diag(const char *detail)
{
    if (!dfu_diag_is_active() || !detail || dfu_visual_cursor_diag_count >= 64u)
        return;
    ++dfu_visual_cursor_diag_count;
    dfu_diag_emit("visual-cursor", detail);
}

static int dfu_visual_cursor_is_enabled(void)
{
    if (dfu_visual_cursor_enabled_state < 0) {
        dfu_visual_cursor_enabled_state = dfu_visual_cursor_enabled_value(
            getenv("DFU_VISUAL_CURSOR"));
        if (dfu_visual_cursor_enabled_state)
            dfu_visual_cursor_diag("enabled=1");
    }
    return dfu_visual_cursor_enabled_state;
}

static void dfu_visual_cursor_load_gl_api(void)
{
    if (dfu_visual_cursor_gl_loaded)
        return;
    dfu_visual_cursor_gl_loaded = 1;
    memset(&dfu_visual_cursor_gl, 0, sizeof(dfu_visual_cursor_gl));
#define DFU_VISUAL_CURSOR_LOAD(field, type, name) \
    dfu_visual_cursor_gl.field = (type)lookup_handle(gles_handle, name)
    DFU_VISUAL_CURSOR_LOAD(get_integerv, gl_get_integerv_fn, "glGetIntegerv");
    DFU_VISUAL_CURSOR_LOAD(get_boolean_v, gl_get_boolean_v_fn, "glGetBooleanv");
    DFU_VISUAL_CURSOR_LOAD(create_shader, gl_create_shader_fn, "glCreateShader");
    DFU_VISUAL_CURSOR_LOAD(shader_source, gl_shader_source_fn, "glShaderSource");
    DFU_VISUAL_CURSOR_LOAD(compile_shader, gl_compile_shader_fn, "glCompileShader");
    DFU_VISUAL_CURSOR_LOAD(get_shader_iv, gl_get_shader_iv_fn, "glGetShaderiv");
    DFU_VISUAL_CURSOR_LOAD(get_shader_info_log, gl_get_shader_info_log_fn,
                           "glGetShaderInfoLog");
    DFU_VISUAL_CURSOR_LOAD(delete_shader, gl_delete_shader_fn, "glDeleteShader");
    DFU_VISUAL_CURSOR_LOAD(create_program, gl_create_program_fn, "glCreateProgram");
    DFU_VISUAL_CURSOR_LOAD(attach_shader, gl_attach_shader_fn, "glAttachShader");
    DFU_VISUAL_CURSOR_LOAD(link_program, gl_link_program_fn, "glLinkProgram");
    DFU_VISUAL_CURSOR_LOAD(get_program_iv, gl_get_program_iv_fn, "glGetProgramiv");
    DFU_VISUAL_CURSOR_LOAD(get_program_info_log, gl_get_program_info_log_fn,
                           "glGetProgramInfoLog");
    DFU_VISUAL_CURSOR_LOAD(delete_program, gl_delete_program_fn, "glDeleteProgram");
    DFU_VISUAL_CURSOR_LOAD(use_program, gl_use_program_fn, "glUseProgram");
    DFU_VISUAL_CURSOR_LOAD(get_attrib_location, gl_get_attrib_location_fn,
                           "glGetAttribLocation");
    DFU_VISUAL_CURSOR_LOAD(get_uniform_location, gl_get_uniform_location_fn,
                           "glGetUniformLocation");
    DFU_VISUAL_CURSOR_LOAD(uniform_2f, gl_uniform_2f_fn, "glUniform2f");
    DFU_VISUAL_CURSOR_LOAD(uniform_4f, gl_uniform_4f_fn, "glUniform4f");
    DFU_VISUAL_CURSOR_LOAD(gen_buffers, gl_gen_buffers_fn, "glGenBuffers");
    DFU_VISUAL_CURSOR_LOAD(delete_buffers, gl_delete_buffers_fn,
                           "glDeleteBuffers");
    DFU_VISUAL_CURSOR_LOAD(bind_buffer, gl_bind_buffer_fn, "glBindBuffer");
DFU_VISUAL_CURSOR_LOAD(bind_framebuffer, gl_bind_framebuffer_fn,
                       "glBindFramebuffer");
    DFU_VISUAL_CURSOR_LOAD(buffer_data, gl_buffer_data_fn, "glBufferData");
    DFU_VISUAL_CURSOR_LOAD(enable_vertex_attrib_array,
                           gl_enable_vertex_attrib_array_fn,
                           "glEnableVertexAttribArray");
    DFU_VISUAL_CURSOR_LOAD(disable_vertex_attrib_array,
                           gl_disable_vertex_attrib_array_fn,
                           "glDisableVertexAttribArray");
    DFU_VISUAL_CURSOR_LOAD(vertex_attrib_pointer, gl_vertex_attrib_pointer_fn,
                           "glVertexAttribPointer");
    DFU_VISUAL_CURSOR_LOAD(get_vertex_attrib_iv, gl_get_vertex_attrib_iv_fn,
                           "glGetVertexAttribiv");
    DFU_VISUAL_CURSOR_LOAD(get_vertex_attrib_pointer_v,
                           gl_get_vertex_attrib_pointer_v_fn,
                           "glGetVertexAttribPointerv");
    DFU_VISUAL_CURSOR_LOAD(draw_arrays, gl_draw_arrays_fn, "glDrawArrays");
    DFU_VISUAL_CURSOR_LOAD(viewport, gl_viewport_fn, "glViewport");
    DFU_VISUAL_CURSOR_LOAD(enable, gl_enable_fn, "glEnable");
    DFU_VISUAL_CURSOR_LOAD(disable, gl_disable_fn, "glDisable");
    DFU_VISUAL_CURSOR_LOAD(blend_func, gl_blend_func_fn, "glBlendFunc");
    DFU_VISUAL_CURSOR_LOAD(blend_func_separate, gl_blend_func_separate_fn,
                           "glBlendFuncSeparate");
    DFU_VISUAL_CURSOR_LOAD(depth_mask, gl_depth_mask_fn, "glDepthMask");
    DFU_VISUAL_CURSOR_LOAD(color_mask, gl_color_mask_fn, "glColorMask");
#undef DFU_VISUAL_CURSOR_LOAD
}

static int dfu_visual_cursor_gl_api_complete(void)
{
    return dfu_visual_cursor_gl.get_integerv &&
           dfu_visual_cursor_gl.get_boolean_v &&
           dfu_visual_cursor_gl.create_shader &&
           dfu_visual_cursor_gl.shader_source &&
           dfu_visual_cursor_gl.compile_shader &&
           dfu_visual_cursor_gl.get_shader_iv &&
           dfu_visual_cursor_gl.get_shader_info_log &&
           dfu_visual_cursor_gl.delete_shader &&
           dfu_visual_cursor_gl.create_program &&
           dfu_visual_cursor_gl.attach_shader &&
           dfu_visual_cursor_gl.link_program &&
           dfu_visual_cursor_gl.get_program_iv &&
           dfu_visual_cursor_gl.get_program_info_log &&
           dfu_visual_cursor_gl.delete_program &&
           dfu_visual_cursor_gl.use_program &&
           dfu_visual_cursor_gl.get_attrib_location &&
           dfu_visual_cursor_gl.get_uniform_location &&
           dfu_visual_cursor_gl.uniform_2f &&
           dfu_visual_cursor_gl.uniform_4f &&
           dfu_visual_cursor_gl.gen_buffers &&
           dfu_visual_cursor_gl.bind_buffer &&
           dfu_visual_cursor_gl.buffer_data &&
           dfu_visual_cursor_gl.enable_vertex_attrib_array &&
           dfu_visual_cursor_gl.disable_vertex_attrib_array &&
           dfu_visual_cursor_gl.vertex_attrib_pointer &&
           dfu_visual_cursor_gl.get_vertex_attrib_iv &&
           dfu_visual_cursor_gl.get_vertex_attrib_pointer_v &&
           dfu_visual_cursor_gl.draw_arrays && dfu_visual_cursor_gl.viewport &&
           dfu_visual_cursor_gl.enable && dfu_visual_cursor_gl.disable &&
           dfu_visual_cursor_gl.blend_func &&
           dfu_visual_cursor_gl.blend_func_separate &&
           dfu_visual_cursor_gl.depth_mask &&
           dfu_visual_cursor_gl.color_mask;
}

static void dfu_visual_cursor_shader_log(const char *kind, dfu_gl_uint object,
                                         int program)
{
    char log[512];
    dfu_gl_int length = 0;

    memset(log, 0, sizeof(log));
    if (program) {
        dfu_visual_cursor_gl.get_program_info_log(object, (dfu_gl_sizei)
            (sizeof(log) - 1u), &length, log);
    } else {
        dfu_visual_cursor_gl.get_shader_info_log(object, (dfu_gl_sizei)
            (sizeof(log) - 1u), &length, log);
    }
    if (length > 0) {
        log[sizeof(log) - 1u] = '\0';
        dfu_visual_cursor_diag(log);
    } else {
        dfu_visual_cursor_diag(kind);
    }
}

static dfu_gl_uint dfu_visual_cursor_compile_shader(unsigned type,
                                                    const char *source)
{
    dfu_gl_uint shader;
    dfu_gl_int compiled = 0;
    const char *sources[1] = { source };

    shader = dfu_visual_cursor_gl.create_shader(type);
    if (!shader)
        return 0;
    dfu_visual_cursor_gl.shader_source(shader, 1, sources, NULL);
    dfu_visual_cursor_gl.compile_shader(shader);
    dfu_visual_cursor_gl.get_shader_iv(shader, DFU_GL_COMPILE_STATUS,
                                       &compiled);
    if (!compiled) {
        dfu_visual_cursor_shader_log("shader-compile-failed", shader, 0);
        dfu_visual_cursor_gl.delete_shader(shader);
        return 0;
    }
    return shader;
}

static dfu_gl_uint dfu_visual_cursor_build_program(const char *vertex_source,
                                                   const char *fragment_source)
{
    dfu_gl_uint vertex;
    dfu_gl_uint fragment;
    dfu_gl_uint program;
    dfu_gl_int linked = 0;

    vertex = dfu_visual_cursor_compile_shader(DFU_GL_VERTEX_SHADER,
                                              vertex_source);
    fragment = dfu_visual_cursor_compile_shader(DFU_GL_FRAGMENT_SHADER,
                                                fragment_source);
    if (!vertex || !fragment) {
        if (vertex)
            dfu_visual_cursor_gl.delete_shader(vertex);
        if (fragment)
            dfu_visual_cursor_gl.delete_shader(fragment);
        return 0;
    }
    program = dfu_visual_cursor_gl.create_program();
    if (!program) {
        dfu_visual_cursor_gl.delete_shader(vertex);
        dfu_visual_cursor_gl.delete_shader(fragment);
        return 0;
    }
    dfu_visual_cursor_gl.attach_shader(program, vertex);
    dfu_visual_cursor_gl.attach_shader(program, fragment);
    dfu_visual_cursor_gl.link_program(program);
    dfu_visual_cursor_gl.get_program_iv(program, DFU_GL_LINK_STATUS, &linked);
    dfu_visual_cursor_gl.delete_shader(vertex);
    dfu_visual_cursor_gl.delete_shader(fragment);
    if (!linked) {
        dfu_visual_cursor_shader_log("program-link-failed", program, 1);
        dfu_visual_cursor_gl.delete_program(program);
        return 0;
    }
    return program;
}

static int dfu_visual_cursor_init_renderer(void)
{
    if (dfu_visual_cursor_program && dfu_visual_cursor_vbo)
        return 1;
    dfu_visual_cursor_load_gl_api();
    if (!dfu_visual_cursor_gl_api_complete()) {
        dfu_visual_cursor_diag("draw-failed=required-gles-entry-point-missing");
        return 0;
    }
    if (!dfu_visual_cursor_program) {
        dfu_visual_cursor_program = dfu_visual_cursor_build_program(
            dfu_visual_cursor_vertex_shader_es3,
            dfu_visual_cursor_fragment_shader_es3);
        if (!dfu_visual_cursor_program)
            dfu_visual_cursor_program = dfu_visual_cursor_build_program(
                dfu_visual_cursor_vertex_shader_es2,
                dfu_visual_cursor_fragment_shader_es2);
        if (!dfu_visual_cursor_program) {
            dfu_visual_cursor_diag("draw-failed=shader-program");
            return 0;
        }
        dfu_visual_cursor_position_location =
            dfu_visual_cursor_gl.get_attrib_location(
                dfu_visual_cursor_program, "a_position");
        dfu_visual_cursor_resolution_location =
            dfu_visual_cursor_gl.get_uniform_location(
                dfu_visual_cursor_program, "u_resolution");
        dfu_visual_cursor_color_location =
            dfu_visual_cursor_gl.get_uniform_location(
                dfu_visual_cursor_program, "u_color");
        if (dfu_visual_cursor_position_location < 0 ||
            dfu_visual_cursor_resolution_location < 0 ||
            dfu_visual_cursor_color_location < 0) {
            dfu_visual_cursor_gl.delete_program(dfu_visual_cursor_program);
            dfu_visual_cursor_program = 0;
            dfu_visual_cursor_diag("draw-failed=shader-interface");
            return 0;
        }
    }
    if (!dfu_visual_cursor_vbo)
        dfu_visual_cursor_gl.gen_buffers(1, &dfu_visual_cursor_vbo);
    if (!dfu_visual_cursor_vbo) {
        dfu_visual_cursor_diag("draw-failed=vertex-buffer");
        return 0;
    }
    return 1;
}

static int dfu_visual_cursor_save_state(dfu_visual_cursor_gl_state *state)
{
    dfu_gl_boolean color_mask[4] = { DFU_GL_TRUE, DFU_GL_TRUE,
                                     DFU_GL_TRUE, DFU_GL_TRUE };
    void *pointer = NULL;

    if (!state)
        return 0;
    memset(state, 0, sizeof(*state));
    dfu_visual_cursor_gl.get_integerv(DFU_GL_VIEWPORT, state->viewport);
    dfu_visual_cursor_gl.get_integerv(DFU_GL_FRAMEBUFFER_BINDING,
                                      &state->framebuffer);
    /* The renderer requires an ES3 context, so the read binding is a distinct
     * object.  Binding GL_FRAMEBUFFER below collapses it; remember it first so
     * the guest's glReadPixels/glBlitFramebuffer target survives the overlay. */
    dfu_visual_cursor_gl.get_integerv(DFU_GL_READ_FRAMEBUFFER_BINDING,
                                      &state->read_framebuffer);
    /* Overlays belong on the default framebuffer.  Unity can leave an
     * offscreen RenderTexture bound at the swap boundary; drawing into it both
     * hides the overlay and corrupts the guest's target. */
    if (dfu_visual_cursor_gl.bind_framebuffer)
        dfu_visual_cursor_gl.bind_framebuffer(DFU_GL_FRAMEBUFFER, 0);
    dfu_visual_cursor_gl.get_integerv(DFU_GL_CURRENT_PROGRAM,
                                      &state->current_program);
    dfu_visual_cursor_gl.get_integerv(DFU_GL_ARRAY_BUFFER_BINDING,
                                      &state->array_buffer);
    dfu_visual_cursor_gl.get_integerv(DFU_GL_BLEND_SRC_RGB,
                                      &state->blend_src_rgb);
    dfu_visual_cursor_gl.get_integerv(DFU_GL_BLEND_DST_RGB,
                                      &state->blend_dst_rgb);
    dfu_visual_cursor_gl.get_integerv(DFU_GL_BLEND_SRC_ALPHA,
                                      &state->blend_src_alpha);
    dfu_visual_cursor_gl.get_integerv(DFU_GL_BLEND_DST_ALPHA,
                                      &state->blend_dst_alpha);
    dfu_visual_cursor_gl.get_integerv(DFU_GL_BLEND, &state->blend_enabled);
    dfu_visual_cursor_gl.get_integerv(DFU_GL_DEPTH_TEST, &state->depth_enabled);
    dfu_visual_cursor_gl.get_integerv(DFU_GL_CULL_FACE, &state->cull_enabled);
    dfu_visual_cursor_gl.get_integerv(DFU_GL_SCISSOR_TEST,
                                      &state->scissor_enabled);
    dfu_visual_cursor_gl.get_integerv(DFU_GL_STENCIL_TEST,
                                      &state->stencil_enabled);
    dfu_visual_cursor_gl.get_boolean_v(0x0B72u, &state->depth_mask);
    dfu_visual_cursor_gl.get_boolean_v(DFU_GL_COLOR_WRITEMASK, color_mask);
    memcpy(state->color_mask, color_mask, sizeof(state->color_mask));
    dfu_visual_cursor_gl.get_vertex_attrib_iv(
        (dfu_gl_uint)dfu_visual_cursor_position_location,
        DFU_GL_VERTEX_ATTRIB_ARRAY_ENABLED, &state->vertex_attrib_enabled);
    dfu_visual_cursor_gl.get_vertex_attrib_iv(
        (dfu_gl_uint)dfu_visual_cursor_position_location,
        DFU_GL_VERTEX_ATTRIB_ARRAY_SIZE, &state->vertex_attrib_size);
    dfu_visual_cursor_gl.get_vertex_attrib_iv(
        (dfu_gl_uint)dfu_visual_cursor_position_location,
        DFU_GL_VERTEX_ATTRIB_ARRAY_TYPE, &state->vertex_attrib_type);
    dfu_visual_cursor_gl.get_vertex_attrib_iv(
        (dfu_gl_uint)dfu_visual_cursor_position_location,
        DFU_GL_VERTEX_ATTRIB_ARRAY_NORMALIZED,
        &state->vertex_attrib_normalized);
    dfu_visual_cursor_gl.get_vertex_attrib_iv(
        (dfu_gl_uint)dfu_visual_cursor_position_location,
        DFU_GL_VERTEX_ATTRIB_ARRAY_STRIDE, &state->vertex_attrib_stride);
    dfu_visual_cursor_gl.get_vertex_attrib_pointer_v(
        (dfu_gl_uint)dfu_visual_cursor_position_location,
        DFU_GL_VERTEX_ATTRIB_ARRAY_POINTER, &pointer);
    state->vertex_attrib_pointer = pointer;
    return 1;
}

static void dfu_visual_cursor_restore_state(
    const dfu_visual_cursor_gl_state *state)
{
    if (!state)
        return;
    dfu_visual_cursor_gl.bind_buffer(DFU_GL_ARRAY_BUFFER,
                                     (dfu_gl_uint)state->array_buffer);
    if (dfu_visual_cursor_gl.bind_framebuffer) {
        dfu_visual_cursor_gl.bind_framebuffer(DFU_GL_DRAW_FRAMEBUFFER,
                                              (dfu_gl_uint)state->framebuffer);
        dfu_visual_cursor_gl.bind_framebuffer(DFU_GL_READ_FRAMEBUFFER,
                                              (dfu_gl_uint)state->read_framebuffer);
    }
    dfu_visual_cursor_gl.vertex_attrib_pointer(
        (dfu_gl_uint)dfu_visual_cursor_position_location,
        state->vertex_attrib_size, (unsigned)state->vertex_attrib_type,
        (dfu_gl_boolean)state->vertex_attrib_normalized,
        state->vertex_attrib_stride, state->vertex_attrib_pointer);
    if (state->vertex_attrib_enabled)
        dfu_visual_cursor_gl.enable_vertex_attrib_array(
            (dfu_gl_uint)dfu_visual_cursor_position_location);
    else
        dfu_visual_cursor_gl.disable_vertex_attrib_array(
            (dfu_gl_uint)dfu_visual_cursor_position_location);
    dfu_visual_cursor_gl.use_program((dfu_gl_uint)state->current_program);
    dfu_visual_cursor_gl.blend_func_separate(
        (unsigned)state->blend_src_rgb, (unsigned)state->blend_dst_rgb,
        (unsigned)state->blend_src_alpha, (unsigned)state->blend_dst_alpha);
    dfu_visual_cursor_gl.depth_mask(state->depth_mask);
    dfu_visual_cursor_gl.color_mask(state->color_mask[0], state->color_mask[1],
                                    state->color_mask[2], state->color_mask[3]);
    if (state->blend_enabled)
        dfu_visual_cursor_gl.enable(DFU_GL_BLEND);
    else
        dfu_visual_cursor_gl.disable(DFU_GL_BLEND);
    if (state->depth_enabled)
        dfu_visual_cursor_gl.enable(DFU_GL_DEPTH_TEST);
    else
        dfu_visual_cursor_gl.disable(DFU_GL_DEPTH_TEST);
    if (state->cull_enabled)
        dfu_visual_cursor_gl.enable(DFU_GL_CULL_FACE);
    else
        dfu_visual_cursor_gl.disable(DFU_GL_CULL_FACE);
    if (state->scissor_enabled)
        dfu_visual_cursor_gl.enable(DFU_GL_SCISSOR_TEST);
    else
        dfu_visual_cursor_gl.disable(DFU_GL_SCISSOR_TEST);
    if (state->stencil_enabled)
        dfu_visual_cursor_gl.enable(DFU_GL_STENCIL_TEST);
    else
        dfu_visual_cursor_gl.disable(DFU_GL_STENCIL_TEST);
    dfu_visual_cursor_gl.viewport(state->viewport[0], state->viewport[1],
                                  state->viewport[2], state->viewport[3]);
}

static void dfu_visual_cursor_draw_vertices_alpha(
    const dfu_visual_cursor_vertex *vertices, size_t vertex_count,
    float red, float green, float blue, float alpha)
{
    dfu_visual_cursor_gl.buffer_data(
        DFU_GL_ARRAY_BUFFER,
        (dfu_gl_sizeiptr)(vertex_count * sizeof(*vertices)), vertices,
        DFU_GL_STREAM_DRAW);
    dfu_visual_cursor_gl.uniform_4f(dfu_visual_cursor_color_location, red,
                                    green, blue, alpha);
    dfu_visual_cursor_gl.draw_arrays(DFU_GL_TRIANGLES, 0,
                                     (dfu_gl_sizei)vertex_count);
}

static void dfu_visual_cursor_draw_vertices(
    const dfu_visual_cursor_vertex *vertices, size_t vertex_count,
    float red, float green, float blue)
{
    dfu_visual_cursor_draw_vertices_alpha(vertices, vertex_count, red, green,
                                          blue, 1.0f);
}

static void dfu_visual_cursor_draw(void)
{
    dfu_visual_cursor_geometry geometry;
    dfu_visual_cursor_gl_state state;
    dfu_pointer_state pointer;
    char detail[512];
    int draw_width;
    int draw_height;
    float scale_x;
    float scale_y;

    if (!dfu_visual_cursor_is_enabled() || !dfu_input_pointer_mode ||
        !sdl_facade_active ||
        dfu_ui_snap_controller_cursor_dormant(&dfu_input_ui_snap))
        return;
    draw_width = sdl_drawable_width;
    draw_height = sdl_drawable_height;
    if (draw_width <= 0 || draw_height <= 0) {
        dfu_visual_cursor_diag("draw-skipped=invalid-drawable");
        return;
    }
    /* Read the pump thread's published frame, never the live structure it is
     * mutating.  A publication that is being replaced is retried, and this
     * frame simply keeps the previous overlay otherwise. */
    if (!dfu_input_pointer_frame_snapshot(&pointer)) {
        dfu_visual_cursor_diag("draw-skipped=pointer-snapshot-busy");
        return;
    }
    /* The bridge integrates the cursor in SDL-window space, the overlay draws
     * in physical drawable space.  Convert instead of refusing to draw: the
     * former pointer/drawable equality test switched the cursor off for good
     * after a mode change. */
    if (pointer.width != draw_width || pointer.height != draw_height) {
        scale_x = pointer.width > 0
                      ? (float)draw_width / (float)pointer.width
                      : 0.0f;
        scale_y = pointer.height > 0
                      ? (float)draw_height / (float)pointer.height
                      : 0.0f;
        if (scale_x <= 0.0f || scale_y <= 0.0f) {
            dfu_visual_cursor_diag("draw-skipped=pointer-drawable-mismatch");
            return;
        }
        pointer.x *= scale_x;
        pointer.y *= scale_y;
        pointer.width = draw_width;
        pointer.height = draw_height;
    }
    if (!dfu_visual_cursor_build(&pointer, &geometry)) {
        dfu_visual_cursor_diag("draw-skipped=invalid-pointer-bounds");
        return;
    }
    if (!dfu_visual_cursor_init_renderer() ||
        !dfu_visual_cursor_save_state(&state))
        return;

    /* Unity sometimes leaves a 1920x1440 guest viewport on the 640x480
     * window.  The overlay deliberately uses the live physical drawable
     * viewport, then restores the exact guest viewport before the host swap. */
    dfu_visual_cursor_gl.viewport(0, 0, draw_width, draw_height);
    dfu_visual_cursor_gl.use_program(dfu_visual_cursor_program);
    dfu_visual_cursor_gl.uniform_2f(dfu_visual_cursor_resolution_location,
                                    (float)draw_width, (float)draw_height);
    dfu_visual_cursor_gl.bind_buffer(DFU_GL_ARRAY_BUFFER,
                                     dfu_visual_cursor_vbo);
    dfu_visual_cursor_gl.enable_vertex_attrib_array(
        (dfu_gl_uint)dfu_visual_cursor_position_location);
    dfu_visual_cursor_gl.vertex_attrib_pointer(
        (dfu_gl_uint)dfu_visual_cursor_position_location, 2, DFU_GL_FLOAT,
        DFU_GL_FALSE, (dfu_gl_sizei)sizeof(dfu_visual_cursor_vertex), NULL);
    dfu_visual_cursor_gl.disable(DFU_GL_BLEND);
    dfu_visual_cursor_gl.disable(DFU_GL_DEPTH_TEST);
    dfu_visual_cursor_gl.disable(DFU_GL_CULL_FACE);
    dfu_visual_cursor_gl.disable(DFU_GL_SCISSOR_TEST);
    dfu_visual_cursor_gl.disable(DFU_GL_STENCIL_TEST);
    dfu_visual_cursor_gl.depth_mask(DFU_GL_FALSE);
    dfu_visual_cursor_gl.color_mask(DFU_GL_TRUE, DFU_GL_TRUE, DFU_GL_TRUE,
                                    DFU_GL_TRUE);
    dfu_visual_cursor_draw_vertices(geometry.outer,
                                    geometry.outer_vertex_count, 0.0f, 0.0f,
                                    0.0f);
    dfu_visual_cursor_draw_vertices(geometry.inner,
                                    geometry.inner_vertex_count, 1.0f, 1.0f,
                                    1.0f);
    dfu_visual_cursor_restore_state(&state);

    if (!dfu_visual_cursor_last_draw_valid ||
        dfu_visual_cursor_last_x != geometry.pointer_x ||
        dfu_visual_cursor_last_y != geometry.pointer_y) {
        (void)snprintf(detail, sizeof(detail),
                       "draw=1 pointer_x=%.2f pointer_y=%.2f overlay_x=%.2f "
                       "overlay_y=%.2f drawable=%dx%d viewport=0,0,%d,%d "
                       "framebuffer=%d",
                       (double)geometry.pointer_x, (double)geometry.pointer_y,
                       (double)geometry.pointer_x, (double)geometry.pointer_y,
                       draw_width, draw_height, draw_width, draw_height,
                       state.framebuffer);
        dfu_visual_cursor_diag(detail);
        dfu_visual_cursor_last_draw_valid = 1;
        dfu_visual_cursor_last_x = geometry.pointer_x;
        dfu_visual_cursor_last_y = geometry.pointer_y;
    }
}

/* The OSK deliberately shares the already-qualified cursor renderer and
 * framebuffer boundary.  Its labels use a tiny bitmap font so the overlay
 * does not introduce a second window, font library, or host presentation. */
static const unsigned char dfu_osk_font[128][7] = {
    [' '] = { 0, 0, 0, 0, 0, 0, 0 },
    ['!'] = { 4, 4, 4, 4, 4, 0, 4 },
    ['"'] = { 10, 10, 0, 0, 0, 0, 0 },
    ['#'] = { 10, 31, 10, 10, 31, 10, 0 },
    ['$'] = { 4, 15, 20, 14, 5, 30, 4 },
    ['%'] = { 17, 2, 4, 8, 17, 0, 0 },
    ['&'] = { 12, 18, 20, 8, 21, 18, 13 },
    ['\''] = { 6, 6, 4, 0, 0, 0, 0 },
    ['('] = { 2, 4, 8, 8, 8, 4, 2 },
    [')'] = { 8, 4, 2, 2, 2, 4, 8 },
    ['*'] = { 0, 4, 21, 14, 21, 4, 0 },
    [','] = { 0, 0, 0, 0, 0, 6, 4 },
    ['-'] = { 0, 0, 0, 31, 0, 0, 0 },
    ['.'] = { 0, 0, 0, 0, 0, 0, 4 },
    ['/'] = { 1, 2, 4, 8, 16, 0, 0 },
    ['0'] = { 14, 17, 19, 21, 25, 17, 14 },
    ['1'] = { 4, 12, 4, 4, 4, 4, 14 },
    ['2'] = { 14, 17, 1, 2, 4, 8, 31 },
    ['3'] = { 30, 1, 1, 14, 1, 1, 30 },
    ['4'] = { 2, 6, 10, 18, 31, 2, 2 },
    ['5'] = { 31, 16, 16, 30, 1, 1, 30 },
    ['6'] = { 14, 16, 16, 30, 17, 17, 14 },
    ['7'] = { 31, 1, 2, 4, 8, 8, 8 },
    ['8'] = { 14, 17, 17, 14, 17, 17, 14 },
    ['9'] = { 14, 17, 17, 15, 1, 1, 14 },
    [':'] = { 0, 4, 0, 0, 0, 4, 0 },
    [';'] = { 0, 4, 0, 0, 0, 6, 4 },
    ['?'] = { 14, 17, 1, 2, 4, 0, 4 },
    ['@'] = { 14, 17, 1, 13, 21, 21, 14 },
    ['A'] = { 14, 17, 17, 31, 17, 17, 17 },
    ['B'] = { 30, 17, 17, 30, 17, 17, 30 },
    ['C'] = { 14, 17, 16, 16, 16, 17, 14 },
    ['D'] = { 30, 17, 17, 17, 17, 17, 30 },
    ['E'] = { 31, 16, 16, 30, 16, 16, 31 },
    ['F'] = { 31, 16, 16, 30, 16, 16, 16 },
    ['G'] = { 14, 17, 16, 23, 17, 17, 14 },
    ['H'] = { 17, 17, 17, 31, 17, 17, 17 },
    ['I'] = { 31, 4, 4, 4, 4, 4, 31 },
    ['J'] = { 31, 2, 2, 2, 2, 18, 12 },
    ['K'] = { 17, 18, 20, 24, 20, 18, 17 },
    ['L'] = { 16, 16, 16, 16, 16, 16, 31 },
    ['M'] = { 17, 27, 21, 21, 17, 17, 17 },
    ['N'] = { 17, 25, 21, 19, 17, 17, 17 },
    ['O'] = { 14, 17, 17, 17, 17, 17, 14 },
    ['P'] = { 30, 17, 17, 30, 16, 16, 16 },
    ['Q'] = { 14, 17, 17, 17, 21, 18, 13 },
    ['R'] = { 30, 17, 17, 30, 20, 18, 17 },
    ['S'] = { 15, 16, 16, 14, 1, 1, 30 },
    ['T'] = { 31, 4, 4, 4, 4, 4, 4 },
    ['U'] = { 17, 17, 17, 17, 17, 17, 14 },
    ['V'] = { 17, 17, 17, 17, 10, 10, 4 },
    ['W'] = { 17, 17, 21, 21, 21, 27, 17 },
    ['X'] = { 17, 10, 4, 4, 10, 17, 17 },
    ['Y'] = { 17, 10, 4, 4, 4, 4, 4 },
    ['Z'] = { 31, 1, 2, 4, 8, 16, 31 },
    ['a'] = { 0, 0, 14, 1, 15, 17, 15 },
    ['b'] = { 16, 16, 30, 17, 17, 17, 30 },
    ['c'] = { 0, 0, 14, 16, 16, 16, 14 },
    ['d'] = { 1, 1, 15, 17, 17, 17, 15 },
    ['e'] = { 0, 0, 14, 17, 31, 16, 14 },
    ['f'] = { 6, 9, 8, 28, 8, 8, 8 },
    ['g'] = { 0, 0, 15, 17, 15, 1, 14 },
    ['h'] = { 16, 16, 30, 17, 17, 17, 17 },
    ['i'] = { 4, 0, 12, 4, 4, 4, 14 },
    ['j'] = { 2, 0, 6, 2, 2, 18, 12 },
    ['k'] = { 16, 16, 18, 20, 24, 20, 18 },
    ['l'] = { 12, 4, 4, 4, 4, 4, 14 },
    ['m'] = { 0, 0, 26, 21, 21, 21, 21 },
    ['n'] = { 0, 0, 30, 17, 17, 17, 17 },
    ['o'] = { 0, 0, 14, 17, 17, 17, 14 },
    ['p'] = { 0, 0, 30, 17, 30, 16, 16 },
    ['q'] = { 0, 0, 15, 17, 15, 1, 1 },
    ['r'] = { 0, 0, 22, 25, 16, 16, 16 },
    ['s'] = { 0, 0, 15, 16, 14, 1, 30 },
    ['t'] = { 8, 8, 28, 8, 8, 9, 6 },
    ['u'] = { 0, 0, 17, 17, 17, 19, 13 },
    ['v'] = { 0, 0, 17, 17, 17, 10, 4 },
    ['w'] = { 0, 0, 17, 21, 21, 21, 10 },
    ['x'] = { 0, 0, 17, 10, 4, 10, 17 },
    ['y'] = { 0, 0, 17, 17, 15, 1, 14 },
    ['z'] = { 0, 0, 31, 2, 4, 8, 31 },
    ['_'] = { 0, 0, 0, 0, 0, 0, 31 },
    ['|'] = { 4, 4, 4, 4, 4, 4, 4 },
};

static int dfu_osk_add_rect(size_t *count, float x, float y, float width,
                            float height)
{
    dfu_visual_cursor_vertex *vertices;

    if (!count || *count + 6u > DFU_OSK_GL_VERTEX_CAPACITY || width <= 0.0f ||
        height <= 0.0f)
        return 0;
    vertices = dfu_osk_vertices + *count;
    vertices[0] = (dfu_visual_cursor_vertex){ x, y };
    vertices[1] = (dfu_visual_cursor_vertex){ x + width, y };
    vertices[2] = (dfu_visual_cursor_vertex){ x + width, y + height };
    vertices[3] = (dfu_visual_cursor_vertex){ x, y };
    vertices[4] = (dfu_visual_cursor_vertex){ x + width, y + height };
    vertices[5] = (dfu_visual_cursor_vertex){ x, y + height };
    *count += 6u;
    return 1;
}

static int dfu_osk_add_line(size_t *count, float x0, float y0, float x1,
                            float y1, float thickness)
{
    float dx;
    float dy;
    float length;
    float nx;
    float ny;
    dfu_visual_cursor_vertex *vertices;

    if (!count || *count + 6u > DFU_OSK_GL_VERTEX_CAPACITY ||
        thickness <= 0.0f)
        return 0;
    dx = x1 - x0;
    dy = y1 - y0;
    length = sqrtf(dx * dx + dy * dy);
    if (length <= 0.001f)
        return dfu_osk_add_rect(count, x0 - thickness * 0.5f,
                                y0 - thickness * 0.5f, thickness, thickness);
    nx = -dy / length * thickness * 0.5f;
    ny = dx / length * thickness * 0.5f;
    vertices = dfu_osk_vertices + *count;
    vertices[0] = (dfu_visual_cursor_vertex){ x0 + nx, y0 + ny };
    vertices[1] = (dfu_visual_cursor_vertex){ x1 + nx, y1 + ny };
    vertices[2] = (dfu_visual_cursor_vertex){ x1 - nx, y1 - ny };
    vertices[3] = (dfu_visual_cursor_vertex){ x0 + nx, y0 + ny };
    vertices[4] = (dfu_visual_cursor_vertex){ x1 - nx, y1 - ny };
    vertices[5] = (dfu_visual_cursor_vertex){ x0 - nx, y0 - ny };
    *count += 6u;
    return 1;
}

static unsigned char dfu_osk_font_row(char value, unsigned row)
{
    unsigned char code;

    if (row >= 7u)
        return 0;
    code = (unsigned char)value;
    if (code >= 128u)
        code = (unsigned char)'?';
    return dfu_osk_font[code][row];
}

static void dfu_osk_draw_text(size_t *count, const char *text, size_t length,
                              float box_x, float box_y, float box_width,
                              float box_height, float scale)
{
    size_t first = 0;
    size_t visible;
    size_t index;
    float glyph_width;
    float text_width;
    float x;
    float y;

    if (!count || !text || length == 0 || scale <= 0.0f)
        return;
    glyph_width = 6.0f * scale;
    visible = (size_t)((box_width + scale) / glyph_width);
    if (visible == 0)
        return;
    if (length > visible)
        first = length - visible;
    length -= first;
    text_width = (float)length * glyph_width - scale;
    x = box_x + (box_width - text_width) * 0.5f;
    y = box_y + (box_height - 7.0f * scale) * 0.5f;
    for (index = first; index < first + length; ++index) {
        for (unsigned row = 0; row < 7u; ++row) {
            unsigned char bits = dfu_osk_font_row(text[index], row);
            for (unsigned column = 0; column < 5u; ++column) {
                if (bits & (unsigned char)(1u << (4u - column)))
                    (void)dfu_osk_add_rect(
                        count, x + (float)column * scale,
                        y + (float)row * scale, scale, scale);
            }
        }
        x += glyph_width;
    }
}

static int dfu_osk_key_rect(unsigned key, int numeric, float width,
                            float panel_y, float padding, float preview_height,
                            float key_width, float key_height, float *x,
                            float *y, float *key_w)
{
    unsigned row;
    unsigned column;
    float grid_top = panel_y + padding + preview_height + padding;

    (void)width;

    if (numeric) {
        unsigned numeric_index;

        if (key < DFU_OSK_NUMERIC_KEY_BASE ||
            key >= DFU_OSK_NUMERIC_TOTAL_KEY_COUNT)
            return 0;
        numeric_index = key - DFU_OSK_NUMERIC_KEY_BASE;
        row = numeric_index / DFU_OSK_NUMERIC_COLUMN_COUNT;
        column = numeric_index % DFU_OSK_NUMERIC_COLUMN_COUNT;
        *x = padding + (float)column * (key_width + padding);
        *y = grid_top + padding + (float)row * (key_height + padding);
        *key_w = key_width;
        return 1;
    }

    if (key < DFU_OSK_CHARACTER_ROW_COUNT * DFU_OSK_COLUMN_COUNT) {
        row = key / DFU_OSK_COLUMN_COUNT;
        column = key % DFU_OSK_COLUMN_COUNT;
        *x = padding + (float)column * (key_width + padding);
        *y = grid_top + padding + (float)row * (key_height + padding);
        *key_w = key_width;
        return 1;
    }
    if (key >= DFU_OSK_KEY_COUNT)
        return 0;
    row = DFU_OSK_CHARACTER_ROW_COUNT;
    column = key - DFU_OSK_CHARACTER_ROW_COUNT * DFU_OSK_COLUMN_COUNT;
    if (column == 0u) {
        *x = padding;
        *key_w = 2.0f * key_width + padding;
    } else if (column == 1u) {
        *x = padding + 2.0f * (key_width + padding);
        *key_w = 5.0f * key_width + 4.0f * padding;
    } else if (column == 2u) {
        *x = padding + 7.0f * (key_width + padding);
        *key_w = 2.0f * key_width + padding;
    } else {
        *x = padding + 9.0f * (key_width + padding);
        *key_w = key_width;
    }
    *y = grid_top + padding + (float)row * (key_height + padding);
    return 1;
}

/* 500 ms on, 500 ms off: a caret that visibly blinks instead of a static bar
 * that reads like a cursor artefact in a long command. */
static int dfu_osk_caret_visible(void)
{
    return ((dfu_graphics_monotonic_nanos() / UINT64_C(500000000)) % 2u) == 0u;
}

static void dfu_osk_draw_preview(size_t *count,
                                 const dfu_osk_snapshot *snapshot,
                                 float box_x, float box_y, float box_width,
                                 float box_height)
{
    const float scale = 2.0f;
    float x = box_x + 8.0f;
    float y = box_y + (box_height - 14.0f) * 0.5f;
    float advance = 12.0f;
    size_t first = 0;
    size_t visible;

    if (!count || !snapshot)
        return;
    visible = (size_t)((box_width - 8.0f + 2.0f) / advance);
    if (visible == 0)
        return;
    if (snapshot->preview_length > visible)
        first = snapshot->preview_length - visible;
    for (size_t index = first; index <= snapshot->preview_length; ++index) {
        if (index == snapshot->cursor_position && dfu_osk_caret_visible()) {
            (void)dfu_osk_add_rect(count, x - 1.0f, y, 2.0f, 14.0f);
        }
        if (index == snapshot->preview_length)
            break;
        if (index > first + visible)
            break;
        {
            char value = snapshot->preview[index];
            if ((unsigned char)value < 32u || (unsigned char)value > 126u)
                value = '?';
            {
                char text[2] = { value, '\0' };
                dfu_osk_draw_text(count, text, 1, x, box_y, advance,
                                  box_height, scale);
            }
        }
        x += advance;
    }
}

/* One frame of OSK state.  The pump thread owns the live model; the overlay is
 * rendered by the presenting thread.  Instead of letting the overlay read the
 * model while the pump mutates it, the pump publishes a complete copy -- key
 * table, shifted/numeric, selection and preview -- once per frame under this
 * lock, and the overlay draws only from its own copy of that publication.
 * The live model itself is therefore only ever read by the thread that owns
 * it, and no mutation site needs to take a lock. */
typedef struct dfu_osk_draw_state {
    dfu_osk_snapshot snapshot;
    unsigned key_count;
    char character[DFU_OSK_NUMERIC_TOTAL_KEY_COUNT];
} dfu_osk_draw_state;

static dfu_osk_draw_state dfu_osk_published_state;
static int dfu_osk_published_valid;

/* Owning (pump) thread only. */
static void dfu_osk_copy_model_state(dfu_osk_draw_state *draw)
{
    unsigned key;
    unsigned numeric_index;

    memset(draw, 0, sizeof(*draw));
    if (!dfu_input_osk)
        return;
    dfu_osk_get_snapshot(dfu_input_osk, &draw->snapshot);
    draw->key_count = dfu_osk_model_key_count(&dfu_input_osk->model);
    for (key = 0; key < DFU_OSK_CHARACTER_ROW_COUNT * DFU_OSK_COLUMN_COUNT;
         ++key) {
        draw->character[key] = dfu_osk_model_character_at(
            &dfu_input_osk->model, key / DFU_OSK_COLUMN_COUNT,
            key % DFU_OSK_COLUMN_COUNT);
    }
    for (numeric_index = 0; numeric_index < 9u; ++numeric_index) {
        draw->character[DFU_OSK_NUMERIC_KEY_BASE + numeric_index] =
            dfu_osk_model_character_at(
                &dfu_input_osk->model,
                numeric_index / DFU_OSK_NUMERIC_COLUMN_COUNT,
                numeric_index % DFU_OSK_NUMERIC_COLUMN_COUNT);
    }
}

static void dfu_osk_publish_draw_state(void)
{
    dfu_osk_draw_state staged;

    dfu_osk_copy_model_state(&staged);
    pthread_mutex_lock(&dfu_osk_model_lock);
    dfu_osk_published_state = staged;
    dfu_osk_published_valid = 1;
    pthread_mutex_unlock(&dfu_osk_model_lock);
}

static int dfu_osk_take_draw_state(dfu_osk_draw_state *draw)
{
    int valid;

    if (!draw)
        return 0;
    pthread_mutex_lock(&dfu_osk_model_lock);
    valid = dfu_osk_published_valid;
    if (valid)
        *draw = dfu_osk_published_state;
    pthread_mutex_unlock(&dfu_osk_model_lock);
    return valid;
}

static void dfu_osk_draw(void)
{
    dfu_osk_draw_state draw;
    dfu_visual_cursor_gl_state state;
    size_t count;
    int draw_width;
    int draw_height;
    int layout_width;
    int layout_height;
    int viewport_x;
    int viewport_width;
    int viewport_height;
    float panel_y;
    float panel_height;
    float padding;
    float preview_height;
    float grid_top;
    float grid_height;
    float key_width;
    float key_height;
    float x;
    float y;
    float key_w;
    unsigned selected_key;
    unsigned key_count;
    int numeric;
    char label[2];

    if (!dfu_input_osk || !dfu_osk_is_visible(dfu_input_osk) ||
        !sdl_facade_active)
        return;
    draw_width = sdl_drawable_width;
    draw_height = sdl_drawable_height;
    if (draw_width <= 0 || draw_height <= 0)
        return;
    /* Keep the proven 640x480 layout as the reference.  Above that size the
     * whole layer is scaled by height and centered, so the keys keep their
     * shape instead of stretching across a wide panel. */
    layout_width = draw_width;
    layout_height = draw_height;
    viewport_x = 0;
    viewport_width = draw_width;
    viewport_height = draw_height;
    if (draw_width > 640 && draw_height > 480) {
        float scale = (float)draw_height / 480.0f;
        layout_width = 640;
        layout_height = 480;
        viewport_width = (int)(640.0f * scale + 0.5f);
        if (viewport_width > draw_width)
            viewport_width = draw_width;
        viewport_x = (draw_width - viewport_width) / 2;
        viewport_height = draw_height;
    }
    if (!dfu_osk_take_draw_state(&draw) || !draw.snapshot.visible ||
        !dfu_visual_cursor_init_renderer() ||
        !dfu_visual_cursor_save_state(&state))
        return;

    panel_y = (float)layout_height * 0.60f;
    panel_height = (float)layout_height - panel_y;
    padding = (float)layout_width / 320.0f;
    if (padding < 2.0f)
        padding = 2.0f;
    if (padding > 6.0f)
        padding = 6.0f;
    preview_height = (panel_height - padding * 7.0f) / 6.0f;
    grid_top = panel_y + padding + preview_height + padding;
    grid_height = panel_height - (grid_top - panel_y);
    numeric = draw.snapshot.numeric != 0;
    key_width = numeric ? ((float)layout_width - padding * 4.0f) / 3.0f
                        : ((float)layout_width - padding * 11.0f) / 10.0f;
    key_height = numeric ? (grid_height - padding * 4.0f) / 4.0f
                         : (grid_height - padding * 5.0f) / 5.0f;
    if (key_width <= 0.0f || key_height <= 0.0f) {
        dfu_visual_cursor_restore_state(&state);
        return;
    }

    dfu_visual_cursor_gl.viewport(viewport_x, 0, viewport_width,
                                  viewport_height);
    dfu_visual_cursor_gl.use_program(dfu_visual_cursor_program);
    dfu_visual_cursor_gl.uniform_2f(dfu_visual_cursor_resolution_location,
                                    (float)layout_width, (float)layout_height);
    dfu_visual_cursor_gl.bind_buffer(DFU_GL_ARRAY_BUFFER,
                                     dfu_visual_cursor_vbo);
    dfu_visual_cursor_gl.enable_vertex_attrib_array(
        (dfu_gl_uint)dfu_visual_cursor_position_location);
    dfu_visual_cursor_gl.vertex_attrib_pointer(
        (dfu_gl_uint)dfu_visual_cursor_position_location, 2, DFU_GL_FLOAT,
        DFU_GL_FALSE, (dfu_gl_sizei)sizeof(dfu_visual_cursor_vertex), NULL);
    dfu_visual_cursor_gl.disable(DFU_GL_BLEND);
    dfu_visual_cursor_gl.disable(DFU_GL_DEPTH_TEST);
    dfu_visual_cursor_gl.disable(DFU_GL_CULL_FACE);
    dfu_visual_cursor_gl.disable(DFU_GL_SCISSOR_TEST);
    dfu_visual_cursor_gl.disable(DFU_GL_STENCIL_TEST);
    dfu_visual_cursor_gl.depth_mask(DFU_GL_FALSE);
    dfu_visual_cursor_gl.color_mask(DFU_GL_TRUE, DFU_GL_TRUE, DFU_GL_TRUE,
                                    DFU_GL_TRUE);

    count = 0;
    (void)dfu_osk_add_rect(&count, 0.0f, panel_y, (float)layout_width,
                           panel_height);
    dfu_visual_cursor_draw_vertices(dfu_osk_vertices, count, 0.025f, 0.035f,
                                    0.055f);
    count = 0;
    (void)dfu_osk_add_rect(&count, padding * 2.0f, panel_y + padding,
                           (float)layout_width - padding * 4.0f,
                           preview_height);
    dfu_visual_cursor_draw_vertices(dfu_osk_vertices, count, 0.07f, 0.08f,
                                    0.10f);

    selected_key = draw.snapshot.selected_key;
    key_count = draw.key_count;
    if (key_count > DFU_OSK_KEY_COUNT)
        key_count = DFU_OSK_KEY_COUNT;
    count = 0;
    for (unsigned key = numeric ? DFU_OSK_NUMERIC_KEY_BASE : 0u;
         key < (numeric ? DFU_OSK_NUMERIC_TOTAL_KEY_COUNT : key_count);
         ++key) {
        if (key == selected_key)
            continue;
        if (dfu_osk_key_rect(key, numeric, (float)layout_width, panel_y, padding,
                             preview_height, key_width, key_height, &x, &y,
                             &key_w))
            (void)dfu_osk_add_rect(&count, x, y, key_w, key_height);
    }
    dfu_visual_cursor_draw_vertices(dfu_osk_vertices, count, 0.10f, 0.13f,
                                    0.18f);
    count = 0;
    if (dfu_osk_key_rect(selected_key, numeric, (float)layout_width, panel_y,
                         padding, preview_height, key_width, key_height, &x, &y,
                         &key_w))
        (void)dfu_osk_add_rect(&count, x, y, key_w, key_height);
    dfu_visual_cursor_draw_vertices(dfu_osk_vertices, count, 0.18f, 0.50f,
                                    0.30f);

    count = 0;
    dfu_osk_draw_preview(&count, &draw.snapshot, padding * 2.0f,
                         panel_y + padding,
                         (float)layout_width - padding * 4.0f, preview_height);
    if (numeric) {
        for (unsigned numeric_index = 0; numeric_index < 9u;
             ++numeric_index) {
            label[0] = draw.character[DFU_OSK_NUMERIC_KEY_BASE + numeric_index];
            label[1] = '\0';
            if (dfu_osk_key_rect(
                    DFU_OSK_NUMERIC_KEY_BASE + numeric_index, numeric,
                    (float)layout_width, panel_y, padding, preview_height,
                    key_width, key_height, &x, &y, &key_w))
                dfu_osk_draw_text(&count, label, 1, x, y, key_w, key_height,
                                  2.2f);
        }
        {
            static const char *const numeric_special_labels[3] = {
                "Backspace", "0", "Done",
            };
            for (unsigned special = 0; special < 3u; ++special) {
                const char *text = numeric_special_labels[special];

                if (dfu_osk_key_rect(
                        DFU_OSK_NUMERIC_KEY_BASE + 9u + special, numeric,
                        (float)layout_width, panel_y, padding, preview_height,
                        key_width, key_height, &x, &y, &key_w))
                    dfu_osk_draw_text(&count, text, strlen(text), x, y,
                                      key_w, key_height,
                                      special == 0u ? 1.25f : 1.8f);
            }
        }
    } else {
        for (unsigned key = 0; key < DFU_OSK_CHARACTER_ROW_COUNT *
                                      DFU_OSK_COLUMN_COUNT;
             ++key) {
            label[0] = draw.character[key];
            label[1] = '\0';
            if (dfu_osk_key_rect(key, numeric, (float)layout_width, panel_y,
                                 padding, preview_height, key_width, key_height,
                                 &x, &y, &key_w))
                dfu_osk_draw_text(&count, label, 1, x, y, key_w, key_height,
                                  2.0f);
        }
        {
            static const char *const special_labels[4] = {
                "Shift", "Space", "Bksp", "Done",
            };
            for (unsigned special = 0; special < 4u; ++special) {
                const char *text = special_labels[special];
                if (special == 0 && draw.snapshot.shifted)
                    text = "SHIFT";
                if (dfu_osk_key_rect(40u + special, numeric,
                                     (float)layout_width, panel_y, padding,
                                     preview_height, key_width, key_height, &x,
                                     &y, &key_w))
                    dfu_osk_draw_text(&count, text, strlen(text), x, y,
                                      key_w, key_height,
                                      special == 2u ? 1.4f : 1.8f);
            }
        }
    }
    dfu_visual_cursor_draw_vertices(dfu_osk_vertices, count, 0.95f, 0.95f,
                                    0.95f);
    dfu_visual_cursor_restore_state(&state);
}



int dfu_graphics_splash_frame(const char *title, const char *phase,
                              const char *detail, float fraction)
{
    size_t count;
    int draw_width = sdl_drawable_width;
    int draw_height = sdl_drawable_height;
    float padding;
    float bar_width;
    float bar_height;
    float bar_y;
    float filled;

    if (!sdl_facade_active || draw_width <= 0 || draw_height <= 0)
        return -1;
    if (!dfu_visual_cursor_init_renderer())
        return -1;

    dfu_visual_cursor_gl.viewport(0, 0, draw_width, draw_height);
    dfu_visual_cursor_gl.use_program(dfu_visual_cursor_program);
    dfu_visual_cursor_gl.uniform_2f(dfu_visual_cursor_resolution_location,
                                    (float)draw_width, (float)draw_height);
    dfu_visual_cursor_gl.bind_buffer(DFU_GL_ARRAY_BUFFER,
                                     dfu_visual_cursor_vbo);
    dfu_visual_cursor_gl.enable_vertex_attrib_array(
        (dfu_gl_uint)dfu_visual_cursor_position_location);
    dfu_visual_cursor_gl.vertex_attrib_pointer(
        (dfu_gl_uint)dfu_visual_cursor_position_location, 2, DFU_GL_FLOAT,
        DFU_GL_FALSE, (dfu_gl_sizei)sizeof(dfu_visual_cursor_vertex), NULL);
    dfu_visual_cursor_gl.disable(DFU_GL_BLEND);
    dfu_visual_cursor_gl.disable(DFU_GL_DEPTH_TEST);
    dfu_visual_cursor_gl.disable(DFU_GL_CULL_FACE);
    dfu_visual_cursor_gl.disable(DFU_GL_SCISSOR_TEST);
    dfu_visual_cursor_gl.disable(DFU_GL_STENCIL_TEST);
    dfu_visual_cursor_gl.depth_mask(DFU_GL_FALSE);
    dfu_visual_cursor_gl.color_mask(DFU_GL_TRUE, DFU_GL_TRUE, DFU_GL_TRUE,
                                    DFU_GL_TRUE);

    count = 0;
    (void)dfu_osk_add_rect(&count, 0.0f, 0.0f, (float)draw_width,
                           (float)draw_height);
    dfu_visual_cursor_draw_vertices(dfu_osk_vertices, count, 0.02f, 0.03f,
                                    0.05f);

    padding = (float)draw_width / 20.0f;
    if (padding < 8.0f)
        padding = 8.0f;
    bar_width = (float)draw_width - padding * 2.0f;
    bar_height = (float)draw_height / 30.0f;
    if (bar_height < 6.0f)
        bar_height = 6.0f;
    bar_y = (float)draw_height * 0.62f;
    filled = fraction < 0.0f ? 0.0f : (fraction > 1.0f ? 1.0f : fraction);

    count = 0;
    (void)dfu_osk_add_rect(&count, padding, bar_y, bar_width, bar_height);
    dfu_visual_cursor_draw_vertices(dfu_osk_vertices, count, 0.10f, 0.12f,
                                    0.16f);
    if (filled > 0.0f) {
        count = 0;
        (void)dfu_osk_add_rect(&count, padding, bar_y, bar_width * filled,
                               bar_height);
        dfu_visual_cursor_draw_vertices(dfu_osk_vertices, count, 0.35f, 0.62f,
                                        0.90f);
    }

    if (title && *title) {
        count = 0;
        dfu_osk_draw_text(&count, title, strlen(title), padding,
                          (float)draw_height * 0.28f, bar_width, 28.0f, 2.0f);
        if (count)
            dfu_visual_cursor_draw_vertices(dfu_osk_vertices, count, 0.90f,
                                            0.92f, 0.96f);
    }
    if (phase && *phase) {
        count = 0;
        dfu_osk_draw_text(&count, phase, strlen(phase), padding,
                          bar_y - 34.0f, bar_width, 24.0f, 2.0f);
        if (count)
            dfu_visual_cursor_draw_vertices(dfu_osk_vertices, count, 0.72f,
                                            0.76f, 0.82f);
    }
    if (detail && *detail) {
        count = 0;
        dfu_osk_draw_text(&count, detail, strlen(detail), padding,
                          bar_y + bar_height + 14.0f, bar_width, 20.0f, 1.0f);
        if (count)
            dfu_visual_cursor_draw_vertices(dfu_osk_vertices, count, 0.52f,
                                            0.56f, 0.62f);
    }

    if (sdl_gl_swap_window_pointer && sdl_gl_get_current_window_pointer) {
        void *window = sdl_gl_get_current_window_pointer();

        if (!window) {
            dfu_visual_cursor_diag(
                "splash-present=failed reason=no-current-window");
            return -1;
        }
        /* Present through the same TLS-guarded wrapper the guest swap uses.
         * The splash must not call the raw SDL entry point behind that
         * boundary, and a present it cannot issue is a failure. */
        if (dfu_present_queue_active())
            return 0; /* the queue owns the panel; never swap behind it */
        dfu_sdl_gl_swap_window(window);
        return 0;
    }
    dfu_visual_cursor_diag("splash-present=failed reason=no-swap-entry");
    return -1;
}

static int dfu_performance_osd_begin_renderer(
    int layout_width, int layout_height, int viewport_width,
    int viewport_height, dfu_visual_cursor_gl_state *state)
{
    if (!state || layout_width <= 0 || layout_height <= 0 ||
        viewport_width <= 0 || viewport_height <= 0 ||
        !dfu_visual_cursor_init_renderer() ||
        !dfu_visual_cursor_save_state(state))
        return 0;
    dfu_visual_cursor_gl.viewport(0, 0, viewport_width, viewport_height);
    dfu_visual_cursor_gl.use_program(dfu_visual_cursor_program);
    dfu_visual_cursor_gl.uniform_2f(dfu_visual_cursor_resolution_location,
                                    (float)layout_width, (float)layout_height);
    dfu_visual_cursor_gl.bind_buffer(DFU_GL_ARRAY_BUFFER,
                                     dfu_visual_cursor_vbo);
    dfu_visual_cursor_gl.enable_vertex_attrib_array(
        (dfu_gl_uint)dfu_visual_cursor_position_location);
    dfu_visual_cursor_gl.vertex_attrib_pointer(
        (dfu_gl_uint)dfu_visual_cursor_position_location, 2, DFU_GL_FLOAT,
        DFU_GL_FALSE, (dfu_gl_sizei)sizeof(dfu_visual_cursor_vertex), NULL);
    dfu_visual_cursor_gl.enable(DFU_GL_BLEND);
    dfu_visual_cursor_gl.blend_func_separate(
        DFU_GL_SRC_ALPHA, DFU_GL_ONE_MINUS_SRC_ALPHA, DFU_GL_SRC_ALPHA,
        DFU_GL_ONE_MINUS_SRC_ALPHA);
    dfu_visual_cursor_gl.disable(DFU_GL_DEPTH_TEST);
    dfu_visual_cursor_gl.disable(DFU_GL_CULL_FACE);
    dfu_visual_cursor_gl.disable(DFU_GL_SCISSOR_TEST);
    dfu_visual_cursor_gl.disable(DFU_GL_STENCIL_TEST);
    dfu_visual_cursor_gl.depth_mask(DFU_GL_FALSE);
    dfu_visual_cursor_gl.color_mask(DFU_GL_TRUE, DFU_GL_TRUE, DFU_GL_TRUE,
                                    DFU_GL_TRUE);
    return 1;
}

#if defined(DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME)
static const dfu_controller_settings_rect *
dfu_controller_settings_find_rect(const dfu_controller_settings_layout *layout,
                                  dfu_controller_settings_target target,
                                  size_t argument)
{
    if (!layout)
        return NULL;
    for (size_t index = 0; index < layout->rect_count; ++index) {
        const dfu_controller_settings_rect *rect = &layout->rects[index];
        if (rect->target == target && rect->argument == argument)
            return rect;
    }
    return NULL;
}

static void dfu_controller_settings_draw_rect(
    size_t *count, const dfu_controller_settings_layout *layout,
    float x, float y, float width, float height)
{
    if (!layout)
        return;
    (void)dfu_osk_add_rect(
        count, layout->origin_x + x * layout->scale,
        layout->origin_y + y * layout->scale, width * layout->scale,
        height * layout->scale);
}

static void dfu_controller_settings_draw_text(
    const dfu_controller_settings_layout *layout, const char *text,
    float x, float y, float width, float height, float virtual_scale,
    float red, float green, float blue)
{
    size_t count = 0;

    if (!layout || !text || !*text)
        return;
    dfu_osk_draw_text(
        &count, text, strlen(text),
        layout->origin_x + x * layout->scale,
        layout->origin_y + y * layout->scale,
        width * layout->scale, height * layout->scale,
        virtual_scale * layout->scale);
    if (count)
        dfu_visual_cursor_draw_vertices(dfu_osk_vertices, count, red, green,
                                        blue);
}

static void dfu_controller_settings_draw_button(
    const dfu_controller_settings_layout *layout,
    dfu_controller_settings_target target, const char *label, int enabled)
{
    const dfu_controller_settings_rect *rect =
        dfu_controller_settings_find_rect(layout, target, 0u);
    size_t count = 0;

    if (!rect)
        return;
    (void)dfu_osk_add_rect(&count, rect->x, rect->y, rect->width,
                           rect->height);
    dfu_visual_cursor_draw_vertices_alpha(
        dfu_osk_vertices, count, enabled ? 0.08f : 0.07f,
        enabled ? 0.24f : 0.09f, enabled ? 0.16f : 0.10f, 0.96f);
    dfu_controller_settings_draw_text(
        layout, label, (rect->x - layout->origin_x) / layout->scale,
        (rect->y - layout->origin_y) / layout->scale,
        rect->width / layout->scale, rect->height / layout->scale, 0.78f,
        enabled ? 0.95f : 0.45f, enabled ? 0.96f : 0.48f,
        enabled ? 0.95f : 0.52f);
}

static void dfu_controller_settings_draw_dialog(
    const dfu_controller_settings *settings,
    const dfu_controller_settings_layout *layout)
{
    size_t count = 0;
    char chord[DFU_CONTROLLER_PROFILE_MAX_CHORD * 8u + 1u];
    const char *title = "Controller Settings";

    dfu_controller_settings_draw_rect(&count, layout, 55.0f, 69.0f,
                                      210.0f, 67.0f);
    dfu_visual_cursor_draw_vertices_alpha(dfu_osk_vertices, count, 0.015f,
                                          0.025f, 0.04f, 0.98f);
    if (settings->view == DFU_CONTROLLER_SETTINGS_CAPTURE)
        title = "Capture Binding";
    else if (settings->view == DFU_CONTROLLER_SETTINGS_PREVIEW)
        title = "Confirm Binding";
    else if (settings->view == DFU_CONTROLLER_SETTINGS_CONFLICT)
        title = "Binding Conflict";
    else if (settings->view ==
             DFU_CONTROLLER_SETTINGS_RESERVED_CONFLICT)
        title = "Reserved Shortcut";
    else if (settings->view == DFU_CONTROLLER_SETTINGS_DISCARD_CONFIRM)
        title = "Discard Changes?";
    else if (settings->view == DFU_CONTROLLER_SETTINGS_DELETE_CONFIRM)
        title = "Delete Profile?";
    dfu_controller_settings_draw_text(layout, title, 60.0f, 75.0f, 200.0f,
                                      12.0f, 1.15f, 0.96f, 0.97f, 1.0f);
    dfu_controller_settings_draw_text(
        layout, settings->message, 62.0f, 89.0f, 196.0f, 12.0f, 0.82f,
        0.91f, 0.93f, 0.96f);
    if (settings->view == DFU_CONTROLLER_SETTINGS_PREVIEW &&
        dfu_controller_chord_format(&settings->preview, chord,
                                    sizeof(chord)) == 0)
        dfu_controller_settings_draw_text(layout, chord, 62.0f, 100.0f,
                                          196.0f, 10.0f, 0.72f, 0.48f,
                                          0.98f, 0.62f);
    dfu_controller_settings_draw_button(
        layout, DFU_CONTROLLER_SETTINGS_TARGET_CAPTURE_CONFIRM, "Confirm", 1);
    dfu_controller_settings_draw_button(
        layout, DFU_CONTROLLER_SETTINGS_TARGET_CAPTURE_RETRY, "Retry", 1);
    dfu_controller_settings_draw_button(
        layout, DFU_CONTROLLER_SETTINGS_TARGET_CAPTURE_CANCEL, "Cancel", 1);
    dfu_controller_settings_draw_button(
        layout, DFU_CONTROLLER_SETTINGS_TARGET_CONFLICT_REPLACE,
        "Replace", 1);
    dfu_controller_settings_draw_button(
        layout, DFU_CONTROLLER_SETTINGS_TARGET_CONFLICT_KEEP_BOTH,
        "Keep Both", 1);
    dfu_controller_settings_draw_button(
        layout, DFU_CONTROLLER_SETTINGS_TARGET_CONFLICT_CANCEL,
        "Cancel", 1);
    dfu_controller_settings_draw_button(
        layout, DFU_CONTROLLER_SETTINGS_TARGET_DISCARD_CONFIRM,
        "Discard", 1);
    dfu_controller_settings_draw_button(
        layout, DFU_CONTROLLER_SETTINGS_TARGET_DISCARD_CANCEL,
        "Continue", 1);
    dfu_controller_settings_draw_button(
        layout, DFU_CONTROLLER_SETTINGS_TARGET_DELETE_CONFIRM,
        "Delete", 1);
    dfu_controller_settings_draw_button(
        layout, DFU_CONTROLLER_SETTINGS_TARGET_DELETE_CANCEL,
        "Cancel", 1);
    dfu_controller_settings_draw_button(
        layout, DFU_CONTROLLER_SETTINGS_TARGET_RESERVED_CANCEL,
        "Cancel", 1);
}

static void dfu_controller_settings_draw(void)
{
    dfu_controller_settings *settings = &dfu_input_controller_settings;
    dfu_controller_settings_layout layout;
    dfu_visual_cursor_gl_state gl_state;
    int draw_width = sdl_drawable_width;
    int draw_height = sdl_drawable_height;
    int modal_open = dfu_controller_settings_is_open(settings);
    int profile_available = dfu_input_controller_profile_directory[0] != '\0';
    size_t count = 0;

    if ((!dfu_input_setup_options_active || dfu_input_setup_suppress_next_swap ||
         !profile_available) && !modal_open) {
        dfu_setup_gate_diag_draw(
            dfu_input_setup_options_active, modal_open,
            dfu_input_setup_suppress_next_swap, profile_available,
            DFU_SETUP_GATE_DRAW_PREDICATE_REJECTED);
        return;
    }
    if (!sdl_facade_active || draw_width <= 0 || draw_height <= 0) {
        dfu_setup_gate_diag_draw(
            dfu_input_setup_options_active, modal_open,
            dfu_input_setup_suppress_next_swap, profile_available,
            DFU_SETUP_GATE_DRAW_BACKEND_UNAVAILABLE);
        return;
    }
    if (dfu_controller_settings_layout_compute(settings, draw_width,
                                               draw_height,
                                               dfu_input_nonmodal_controls_entry_disabled,
                                               &layout) != 0) {
        dfu_setup_gate_diag_draw(
            dfu_input_setup_options_active, modal_open,
            dfu_input_setup_suppress_next_swap, profile_available,
            DFU_SETUP_GATE_DRAW_LAYOUT_UNAVAILABLE);
        return;
    }
    if (!dfu_performance_osd_begin_renderer(draw_width, draw_height,
                                            draw_width, draw_height,
                                            &gl_state)) {
        dfu_setup_gate_diag_draw(
            dfu_input_setup_options_active, modal_open,
            dfu_input_setup_suppress_next_swap, profile_available,
            DFU_SETUP_GATE_DRAW_RENDERER_UNAVAILABLE);
        return;
    }
    if (modal_open) {
        dfu_setup_gate_diag_draw(
            dfu_input_setup_options_active, modal_open,
            dfu_input_setup_suppress_next_swap, profile_available,
            DFU_SETUP_GATE_DRAW_MODAL_ADMITTED);
        dfu_controller_settings_draw_rect(&count, &layout, 0.0f, 0.0f,
                                          320.0f, 200.0f);
        dfu_visual_cursor_draw_vertices_alpha(dfu_osk_vertices, count, 0.0f,
                                              0.0f, 0.0f, 0.50f);
        count = 0;
        dfu_controller_settings_draw_rect(&count, &layout, 12.0f, 8.0f,
                                          296.0f, 184.0f);
        dfu_visual_cursor_draw_vertices_alpha(dfu_osk_vertices, count, 0.025f,
                                              0.035f, 0.055f, 0.98f);
        if (settings->view == DFU_CONTROLLER_SETTINGS_MAIN) {
            char label[96];
            char profile_label[24];
            size_t profile_name_length = strlen(settings->pending.name);
            if (profile_name_length > 18u) {
                memcpy(profile_label, settings->pending.name, 18u);
                memcpy(profile_label + 18u, "...", 4u);
            } else {
                memcpy(profile_label, settings->pending.name,
                       profile_name_length + 1u);
            }
            dfu_controller_settings_draw_text(
                &layout, "Controller Settings", 18.0f, 12.0f, 284.0f,
                12.0f, 1.2f, 0.96f, 0.97f, 1.0f);
            dfu_controller_settings_draw_button(
                &layout, DFU_CONTROLLER_SETTINGS_TARGET_PROFILE_PREVIOUS,
                "<", !settings->builtin_selected || settings->profile_count > 1u);
            dfu_controller_settings_draw_button(
                &layout, DFU_CONTROLLER_SETTINGS_TARGET_PROFILE_NEXT,
                ">", settings->profile_count > 1u);
            dfu_controller_settings_draw_text(
                &layout, profile_label, 30.0f, 27.0f, 130.0f,
                12.0f, 1.0f, 0.93f, 0.95f, 0.98f);
            dfu_controller_settings_draw_button(
                &layout, DFU_CONTROLLER_SETTINGS_TARGET_CREATE, "Create", 1);
            dfu_controller_settings_draw_button(
                &layout, DFU_CONTROLLER_SETTINGS_TARGET_RENAME, "Rename",
                !settings->builtin_selected && !settings->new_profile);
            dfu_controller_settings_draw_button(
                &layout, DFU_CONTROLLER_SETTINGS_TARGET_DELETE, "Delete",
                !settings->builtin_selected && !settings->new_profile);
            for (size_t index = 0; index < layout.rect_count; ++index) {
                const dfu_controller_settings_rect *rect =
                    &layout.rects[index];
                if (rect->target != DFU_CONTROLLER_SETTINGS_TARGET_ACTION_ROW &&
                    rect->target !=
                        DFU_CONTROLLER_SETTINGS_TARGET_BINDING_ROW)
                    continue;
                dfu_controller_action action =
                    (dfu_controller_action)rect->argument;
                const dfu_controller_chord *binding =
                    &settings->pending.bindings[action];
                if (rect->target ==
                    DFU_CONTROLLER_SETTINGS_TARGET_ACTION_ROW) {
                    const char *name = dfu_controller_action_name(action);
                    count = 0;
                    (void)dfu_osk_add_rect(&count, rect->x, rect->y,
                                           rect->width, rect->height);
                    dfu_visual_cursor_draw_vertices_alpha(
                        dfu_osk_vertices, count,
                        action == settings->selected_action ? 0.08f : 0.05f,
                        action == settings->selected_action ? 0.28f : 0.10f,
                        action == settings->selected_action ? 0.17f : 0.15f,
                        0.98f);
                    dfu_controller_settings_draw_text(
                        &layout, name ? name : "Action",
                        (rect->x - layout.origin_x) / layout.scale,
                        (rect->y - layout.origin_y) / layout.scale,
                        rect->width / layout.scale,
                        rect->height / layout.scale, 0.90f, 0.94f, 0.95f,
                        0.97f);
                } else {
                    if (dfu_controller_chord_format(binding, label,
                                                    sizeof(label)) != 0)
                        (void)snprintf(label, sizeof(label), "?");
                    count = 0;
                    (void)dfu_osk_add_rect(&count, rect->x, rect->y,
                                           rect->width, rect->height);
                    dfu_visual_cursor_draw_vertices_alpha(
                        dfu_osk_vertices, count,
                        action == settings->selected_action ? 0.06f : 0.04f,
                        action == settings->selected_action ? 0.20f : 0.08f,
                        action == settings->selected_action ? 0.13f : 0.12f,
                        0.98f);
                    dfu_controller_settings_draw_text(
                        &layout, label,
                        (rect->x - layout.origin_x) / layout.scale,
                        (rect->y - layout.origin_y) / layout.scale,
                        rect->width / layout.scale,
                        rect->height / layout.scale, 0.50f, 0.90f, 0.93f,
                        0.96f);
                }
            }
            dfu_controller_settings_draw_button(
                &layout, DFU_CONTROLLER_SETTINGS_TARGET_LIST_UP, "UP", 1);
            dfu_controller_settings_draw_button(
                &layout, DFU_CONTROLLER_SETTINGS_TARGET_LIST_DOWN, "DOWN", 1);
            if (settings->message[0])
                dfu_controller_settings_draw_text(
                    &layout, settings->message, 18.0f, 132.0f, 284.0f,
                    14.0f, 0.78f, 0.94f, 0.91f, 0.72f);
            else if (settings->builtin_selected)
                dfu_controller_settings_draw_text(
                    &layout, "Built-in profile is read-only", 18.0f, 132.0f,
                    284.0f, 14.0f, 0.78f, 0.90f, 0.91f, 0.94f);
            dfu_controller_settings_draw_button(
                &layout, DFU_CONTROLLER_SETTINGS_TARGET_RESTORE_DEFAULTS,
                "Restore Defaults", !settings->builtin_selected);
            dfu_controller_settings_draw_button(
                &layout, DFU_CONTROLLER_SETTINGS_TARGET_SAVE, "Save", 1);
            dfu_controller_settings_draw_button(
                &layout, DFU_CONTROLLER_SETTINGS_TARGET_BACK, "Back", 1);
            dfu_controller_settings_draw_text(
                &layout, "Locked: FN+X/Y, FN+L1/R1, FN+START, SELECT+START",
                18.0f, 171.0f, 284.0f, 8.0f, 0.62f, 0.72f, 0.76f, 0.82f);
            dfu_controller_settings_draw_text(
                &layout, "L2/R2 analog bindings are not in profile schema v1",
                18.0f, 181.0f, 284.0f, 8.0f, 0.62f, 0.72f, 0.76f, 0.82f);
        } else {
            dfu_controller_settings_draw_dialog(settings, &layout);
        }
    } else {
        const dfu_controller_settings_rect *button =
            dfu_controller_settings_find_rect(
                &layout, DFU_CONTROLLER_SETTINGS_TARGET_CONTROLS, 0u);
        if (button) {
            dfu_setup_gate_diag_draw(
                dfu_input_setup_options_active, modal_open,
                dfu_input_setup_suppress_next_swap, profile_available,
                DFU_SETUP_GATE_DRAW_LABEL_ADMITTED);
            (void)dfu_osk_add_rect(&count, button->x, button->y,
                                   button->width, button->height);
            dfu_visual_cursor_draw_vertices_alpha(
                dfu_osk_vertices, count, 0.0f, 0.38f, 0.08f, 0.82f);
            dfu_controller_settings_draw_text(
                &layout, "CONTROLS",
                (button->x - layout.origin_x) / layout.scale,
                (button->y - layout.origin_y) / layout.scale,
                button->width / layout.scale,
                button->height / layout.scale, 0.82f, 0.98f, 0.99f,
                0.98f);
        } else
            dfu_setup_gate_diag_draw(
                dfu_input_setup_options_active, modal_open,
                dfu_input_setup_suppress_next_swap, profile_available,
                DFU_SETUP_GATE_DRAW_TARGET_RECT_MISSING);
    }
    dfu_visual_cursor_restore_state(&gl_state);
}
#endif

static size_t dfu_performance_osd_ring_slot(size_t next, size_t count,
                                            size_t capacity, size_t point,
                                            size_t points)
{
    size_t oldest;
    size_t source;

    if (!capacity || !count || point >= points)
        return 0;
    oldest = (next + capacity - count) % capacity;
    source = points > 1u
                 ? (point * (count - 1u)) / (points - 1u)
                 : count - 1u;
    return (oldest + source) % capacity;
}

static double dfu_performance_osd_series_max(const float *values,
                                             const unsigned char *valid,
                                             size_t count, double minimum)
{
    double maximum = minimum;

    for (size_t index = 0; index < count; ++index) {
        if (valid[index] && (double)values[index] > maximum)
            maximum = values[index];
    }
    return maximum;
}

static void dfu_performance_osd_draw_series(const float *values,
                                            const unsigned char *valid,
                                            size_t count, float x, float y,
                                            float width, float height,
                                            float minimum, float maximum,
                                            float red, float green, float blue)
{
    size_t vertex_count = 0;

    if (!values || !valid || count == 0u || maximum <= minimum ||
        width <= 0.0f || height <= 0.0f)
        return;
    for (size_t index = 1; index < count; ++index) {
        float x0;
        float x1;
        float y0;
        float y1;

        if (!valid[index - 1u] || !valid[index])
            continue;
        x0 = x + width * (float)(index - 1u) /
                       (float)(count > 1u ? count - 1u : 1u);
        x1 = x + width * (float)index /
                       (float)(count > 1u ? count - 1u : 1u);
        y0 = y + height -
             height * ((values[index - 1u] - minimum) /
                       (maximum - minimum));
        y1 = y + height -
             height * ((values[index] - minimum) / (maximum - minimum));
        if (y0 < y)
            y0 = y;
        if (y0 > y + height)
            y0 = y + height;
        if (y1 < y)
            y1 = y;
        if (y1 > y + height)
            y1 = y + height;
        (void)dfu_osk_add_line(&vertex_count, x0, y0, x1, y1, 1.5f);
    }
    if (vertex_count > 0u)
        dfu_visual_cursor_draw_vertices(dfu_osk_vertices, vertex_count, red,
                                        green, blue);
}

static void dfu_performance_osd_draw_graph_grid(size_t *count, float x,
                                                float y, float width,
                                                float height)
{
    if (!count)
        return;
    for (unsigned index = 0; index <= 4u; ++index) {
        float line_y = y + height * (float)index / 4.0f;
        float line_x = x + width * (float)index / 4.0f;

        (void)dfu_osk_add_line(count, x, line_y, x + width, line_y, 1.0f);
        (void)dfu_osk_add_line(count, line_x, y, line_x, y + height, 1.0f);
    }
}

static void dfu_performance_osd_draw_label(const char *text, float x, float y,
                                           float width, float height,
                                           float scale, float red, float green,
                                           float blue)
{
    size_t count = 0;

    if (!text || width <= 0.0f || height <= 0.0f)
        return;
    dfu_osk_draw_text(&count, text, strlen(text), x, y, width, height, scale);
    if (count > 0u)
        dfu_visual_cursor_draw_vertices(dfu_osk_vertices, count, red, green,
                                        blue);
}

enum {
    DFU_PERFORMANCE_OSD_OVERVIEW_POINTS = 120u,
};

static void dfu_performance_osd_format_short_count(
    char *destination, size_t capacity, uint64_t value)
{
    if (!destination || capacity == 0u)
        return;
    if (value >= UINT64_C(1000000))
        (void)snprintf(destination, capacity, "%.1fM",
                       (double)value / 1000000.0);
    else if (value >= UINT64_C(1000))
        (void)snprintf(destination, capacity, "%.0fK",
                       (double)value / 1000.0);
    else
        (void)snprintf(destination, capacity, "%" PRIu64, value);
}

static void dfu_performance_osd_draw_overview_panel(
    float panel_x, float panel_y, float panel_width, float panel_height,
    const char *title, const char *value, float title_red, float title_green,
    float title_blue)
{
    float graph_x = panel_x + 8.0f;
    float graph_y = panel_y + 48.0f;
    float graph_width = panel_width - 16.0f;
    float graph_height = panel_height - 56.0f;
    size_t vertex_count = 0;

    if (!title || !value || panel_width <= 24.0f || panel_height <= 64.0f ||
        graph_width <= 0.0f || graph_height <= 0.0f)
        return;
    (void)dfu_osk_add_rect(&vertex_count, panel_x, panel_y, panel_width,
                           panel_height);
    dfu_visual_cursor_draw_vertices_alpha(dfu_osk_vertices, vertex_count,
                                          0.008f, 0.014f, 0.028f, 0.36f);
    vertex_count = 0;
    dfu_performance_osd_draw_graph_grid(&vertex_count, graph_x, graph_y,
                                        graph_width, graph_height);
    dfu_visual_cursor_draw_vertices_alpha(dfu_osk_vertices, vertex_count,
                                          0.20f, 0.27f, 0.38f, 0.44f);
    dfu_performance_osd_draw_label(
        title, panel_x + 8.0f, panel_y + 5.0f, panel_width - 16.0f, 17.0f,
        1.12f, title_red, title_green, title_blue);
    dfu_performance_osd_draw_label(
        value, panel_x + 8.0f, panel_y + 24.0f, panel_width - 16.0f, 18.0f,
        1.20f, 0.92f, 0.96f, 1.0f);
}

static void dfu_performance_osd_draw_overview(
    const dfu_performance_osd_snapshot *snapshot,
    const dfu_performance_osd_graph_view *view,
    const dfu_performance_osd_graph_layout *layout)
{
    float panel_width;
    float panel_height;
    float panel_x[2];
    float panel_y[2];
    float panel_top;
    float inner_left;
    float inner_bottom;
    float gap = 8.0f;
    float render_y;
    float render_height;
    float render_scale;
    float values_a[DFU_PERFORMANCE_OSD_OVERVIEW_POINTS];
    float values_b[DFU_PERFORMANCE_OSD_OVERVIEW_POINTS];
    float values_c[DFU_PERFORMANCE_OSD_OVERVIEW_POINTS];
    unsigned char valid_a[DFU_PERFORMANCE_OSD_OVERVIEW_POINTS];
    unsigned char valid_b[DFU_PERFORMANCE_OSD_OVERVIEW_POINTS];
    unsigned char valid_c[DFU_PERFORMANCE_OSD_OVERVIEW_POINTS];
    size_t count;
    size_t points;
    char value[64];
    char draw_text[32];
    char triangle_text[32];
    char gpu_text[32];
    char swap_text[32];
    size_t vertex_count;

    if (!snapshot || !view || !layout || layout->width < 480 ||
        layout->height < 360)
        return;
    inner_left = (float)layout->plot_panel_x + gap;
    inner_bottom = (float)layout->plot_panel_y +
                   (float)layout->plot_panel_height - gap;
    panel_width = ((float)layout->plot_panel_width - gap * 3.0f) * 0.5f;
    panel_top = (float)layout->plot_panel_y + gap;
    panel_height = 127.0f;
    {
        /* Fit the two overview rows plus the render strip into the plot
         * area.  At 480x360 the fixed 127-unit cells used to push the strip
         * below the panel and the whole page drew nothing. */
        float max_panel = (inner_bottom - panel_top - gap * 3.0f - 32.0f) *
                          0.5f;
        if (panel_height > max_panel)
            panel_height = max_panel;
    }
    panel_x[0] = inner_left;
    panel_x[1] = inner_left + panel_width + gap;
    panel_y[0] = panel_top;
    panel_y[1] = panel_top + panel_height + gap;
    render_y = panel_y[1] + panel_height + gap;
    render_height = inner_bottom - render_y;
    if (panel_width <= 24.0f || panel_height <= 64.0f || render_height <= 32.0f)
        return;
    /* The render strip was authored for a 600-unit row. On a 480x360
     * drawable the last field would otherwise sit past the right edge. */
    render_scale = ((float)layout->plot_panel_width - gap * 2.0f) / 600.0f;
    if (render_scale > 1.0f)
        render_scale = 1.0f;

    if (snapshot->metrics.frame_ms > 0.0)
        (void)snprintf(value, sizeof(value), "NOW %.0f ms",
                       snapshot->metrics.frame_ms);
    else
        (void)snprintf(value, sizeof(value), "NOW N/A");
    dfu_performance_osd_draw_overview_panel(
        panel_x[0], panel_y[0], panel_width, panel_height, "FRAME TIME", value,
        0.30f, 0.92f, 0.56f);
    memset(values_a, 0, sizeof(values_a));
    memset(valid_a, 0, sizeof(valid_a));
    count = view->frame_history_count;
    if (count > DFU_PERFORMANCE_OSD_HISTORY)
        count = DFU_PERFORMANCE_OSD_HISTORY;
    points = count < DFU_PERFORMANCE_OSD_OVERVIEW_POINTS
                 ? count
                 : DFU_PERFORMANCE_OSD_OVERVIEW_POINTS;
    for (size_t index = 0; index < points; ++index) {
        size_t slot = dfu_performance_osd_ring_slot(
            view->frame_history_next, count, DFU_PERFORMANCE_OSD_HISTORY,
            index, points);
        values_a[index] = (float)view->frame_history_ns[slot] / 1000000.0f;
        valid_a[index] = view->frame_history_ns[slot] > 0u;
    }
    {
        double maximum = dfu_performance_osd_series_max(
            values_a, valid_a, points, 33.3);
        maximum *= 1.10;
        if (maximum < 33.3)
            maximum = 33.3;
        dfu_performance_osd_draw_series(
            values_a, valid_a, points, panel_x[0] + 8.0f,
            panel_y[0] + 48.0f, panel_width - 16.0f, panel_height - 56.0f,
            0.0f, (float)maximum, 0.30f, 0.92f, 0.56f);
    }

    if (snapshot->metrics.process_cpu_available &&
        snapshot->metrics.gpu_util_available)
        (void)snprintf(value, sizeof(value),
                       "CPU LOAD %.0f%%  GPU LOAD %.0f%%",
                       snapshot->metrics.process_cpu_percent,
                       snapshot->metrics.gpu_util_percent);
    else
        (void)snprintf(value, sizeof(value), "CPU LOAD/GPU LOAD N/A");
    dfu_performance_osd_draw_overview_panel(
        panel_x[1], panel_y[0], panel_width, panel_height, "CPU / GPU", value,
        0.30f, 0.66f, 1.0f);
    memset(values_a, 0, sizeof(values_a));
    memset(values_b, 0, sizeof(values_b));
    memset(valid_a, 0, sizeof(valid_a));
    memset(valid_b, 0, sizeof(valid_b));
    count = view->system_history_count;
    if (count > DFU_PERFORMANCE_OSD_SYSTEM_HISTORY)
        count = DFU_PERFORMANCE_OSD_SYSTEM_HISTORY;
    points = count < DFU_PERFORMANCE_OSD_OVERVIEW_POINTS
                 ? count
                 : DFU_PERFORMANCE_OSD_OVERVIEW_POINTS;
    for (size_t index = 0; index < points; ++index) {
        size_t slot = dfu_performance_osd_ring_slot(
            view->system_history_next, count,
            DFU_PERFORMANCE_OSD_SYSTEM_HISTORY, index, points);
        const dfu_performance_osd_system_sample *sample =
            &view->system_history[slot];
        values_a[index] = (float)sample->cpu_percent;
        values_b[index] = (float)sample->gpu_percent;
        valid_a[index] = (sample->available & DFU_PERFORMANCE_OSD_SYSTEM_CPU) !=
                         0u;
        valid_b[index] = (sample->available & DFU_PERFORMANCE_OSD_SYSTEM_GPU) !=
                         0u;
    }
    dfu_performance_osd_draw_series(
        values_a, valid_a, points, panel_x[1] + 8.0f, panel_y[0] + 48.0f,
        panel_width - 16.0f, panel_height - 56.0f, 0.0f, 100.0f, 0.30f,
        0.66f, 1.0f);
    dfu_performance_osd_draw_series(
        values_b, valid_b, points, panel_x[1] + 8.0f, panel_y[0] + 48.0f,
        panel_width - 16.0f, panel_height - 56.0f, 0.0f, 100.0f, 1.0f,
        0.62f, 0.22f);

    if (snapshot->metrics.cpu_frequency_available &&
        snapshot->metrics.gpu_frequency_available &&
        snapshot->metrics.temperature_available)
        (void)snprintf(value, sizeof(value),
                       "CPU CLK %.0f  GPU CLK %.0f  TEMP %.0f C",
                       snapshot->metrics.cpu_frequency_mhz,
                       snapshot->metrics.gpu_frequency_mhz,
                       snapshot->metrics.temperature_c);
    else
        (void)snprintf(value, sizeof(value), "CLOCK/TEMP N/A");
    dfu_performance_osd_draw_overview_panel(
        panel_x[0], panel_y[1], panel_width, panel_height, "CLOCKS / TEMP",
        value, 1.0f, 0.62f, 0.22f);
    memset(values_a, 0, sizeof(values_a));
    memset(values_b, 0, sizeof(values_b));
    memset(values_c, 0, sizeof(values_c));
    memset(valid_a, 0, sizeof(valid_a));
    memset(valid_b, 0, sizeof(valid_b));
    memset(valid_c, 0, sizeof(valid_c));
    for (size_t index = 0; index < points; ++index) {
        size_t slot = dfu_performance_osd_ring_slot(
            view->system_history_next, count,
            DFU_PERFORMANCE_OSD_SYSTEM_HISTORY, index, points);
        const dfu_performance_osd_system_sample *sample =
            &view->system_history[slot];
        values_a[index] = (float)sample->cpu_frequency_mhz;
        values_b[index] = (float)sample->gpu_frequency_mhz;
        values_c[index] = (float)sample->temperature_c;
        valid_a[index] = (sample->available &
                          DFU_PERFORMANCE_OSD_SYSTEM_CPU_FREQ) != 0u;
        valid_b[index] = (sample->available &
                          DFU_PERFORMANCE_OSD_SYSTEM_GPU_FREQ) != 0u;
        valid_c[index] = (sample->available &
                          DFU_PERFORMANCE_OSD_SYSTEM_TEMP) != 0u;
    }
    {
        double cpu_max = dfu_performance_osd_series_max(
            values_a, valid_a, points, 100.0);
        double gpu_max = dfu_performance_osd_series_max(
            values_b, valid_b, points, 100.0);
        double temp_max = dfu_performance_osd_series_max(
            values_c, valid_c, points, 100.0);

        for (size_t index = 0; index < points; ++index) {
            if (valid_a[index])
                values_a[index] = (float)((double)values_a[index] * 100.0 /
                                          cpu_max);
            if (valid_b[index])
                values_b[index] = (float)((double)values_b[index] * 100.0 /
                                          gpu_max);
            if (valid_c[index])
                values_c[index] = (float)((double)values_c[index] * 100.0 /
                                          temp_max);
        }
    }
    dfu_performance_osd_draw_series(
        values_a, valid_a, points, panel_x[0] + 8.0f, panel_y[1] + 48.0f,
        panel_width - 16.0f, panel_height - 56.0f, 0.0f, 100.0f, 0.30f,
        0.66f, 1.0f);
    dfu_performance_osd_draw_series(
        values_b, valid_b, points, panel_x[0] + 8.0f, panel_y[1] + 48.0f,
        panel_width - 16.0f, panel_height - 56.0f, 0.0f, 100.0f, 1.0f,
        0.62f, 0.22f);
    dfu_performance_osd_draw_series(
        values_c, valid_c, points, panel_x[0] + 8.0f, panel_y[1] + 48.0f,
        panel_width - 16.0f, panel_height - 56.0f, 0.0f, 100.0f, 1.0f,
        0.35f, 0.72f);

    if (snapshot->metrics.rss_available &&
        snapshot->metrics.mem_available_available)
        (void)snprintf(value, sizeof(value), "RSS %.0f  AVAIL %.0f MiB",
                       (double)snapshot->metrics.rss_bytes / 1048576.0,
                       (double)snapshot->metrics.mem_available_bytes /
                           1048576.0);
    else
        (void)snprintf(value, sizeof(value), "MEMORY N/A");
    dfu_performance_osd_draw_overview_panel(
        panel_x[1], panel_y[1], panel_width, panel_height, "MEMORY", value,
        0.35f, 0.70f, 1.0f);
    memset(values_a, 0, sizeof(values_a));
    memset(values_b, 0, sizeof(values_b));
    memset(valid_a, 0, sizeof(valid_a));
    memset(valid_b, 0, sizeof(valid_b));
    for (size_t index = 0; index < points; ++index) {
        size_t slot = dfu_performance_osd_ring_slot(
            view->system_history_next, count,
            DFU_PERFORMANCE_OSD_SYSTEM_HISTORY, index, points);
        const dfu_performance_osd_system_sample *sample =
            &view->system_history[slot];
        values_a[index] = (float)sample->rss_bytes / 1048576.0f;
        values_b[index] = (float)sample->mem_available_bytes / 1048576.0f;
        valid_a[index] = (sample->available & DFU_PERFORMANCE_OSD_SYSTEM_RSS) !=
                         0u;
        valid_b[index] = (sample->available &
                          DFU_PERFORMANCE_OSD_SYSTEM_MEMORY) != 0u;
    }
    {
        double maximum = dfu_performance_osd_series_max(values_a, valid_a,
                                                        points, 1.0);
        double second = dfu_performance_osd_series_max(values_b, valid_b,
                                                       points, 1.0);
        if (second > maximum)
            maximum = second;
        maximum *= 1.10;
        dfu_performance_osd_draw_series(
            values_a, valid_a, points, panel_x[1] + 8.0f,
            panel_y[1] + 48.0f, panel_width - 16.0f, panel_height - 56.0f,
            0.0f, (float)maximum, 0.34f, 0.92f, 0.63f);
        dfu_performance_osd_draw_series(
            values_b, valid_b, points, panel_x[1] + 8.0f,
            panel_y[1] + 48.0f, panel_width - 16.0f, panel_height - 56.0f,
            0.0f, (float)maximum, 0.35f, 0.70f, 1.0f);
    }

    if (snapshot->metrics.render_available &
        DFU_PERFORMANCE_OSD_RENDER_COUNTERS) {
        dfu_performance_osd_format_short_count(
            value, sizeof(value), snapshot->metrics.draw_calls);
        (void)snprintf(draw_text, sizeof(draw_text), "DRAW %.20s", value);
        dfu_performance_osd_format_short_count(
            value, sizeof(value), snapshot->metrics.triangles);
        (void)snprintf(triangle_text, sizeof(triangle_text), "TRI %.20s", value);
    } else {
        (void)snprintf(draw_text, sizeof(draw_text), "DRAW N/A");
        (void)snprintf(triangle_text, sizeof(triangle_text), "TRI N/A");
    }
    if (snapshot->metrics.render_available &
        DFU_PERFORMANCE_OSD_RENDER_GPU_TIME)
        (void)snprintf(gpu_text, sizeof(gpu_text), "GPU TIME %.1f ms",
                       (double)snapshot->metrics.gpu_time_ns / 1000000.0);
    else
        (void)snprintf(gpu_text, sizeof(gpu_text), "GPU TIME N/A");
    if (snapshot->metrics.render_available & DFU_PERFORMANCE_OSD_RENDER_SWAP)
        (void)snprintf(swap_text, sizeof(swap_text), "SWAP %.1f ms",
                       (double)snapshot->metrics.swap_ns / 1000000.0);
    else
        (void)snprintf(swap_text, sizeof(swap_text), "SWAP N/A");
    vertex_count = 0;
    (void)dfu_osk_add_rect(&vertex_count, inner_left, render_y,
                           (float)layout->plot_panel_width - gap * 2.0f,
                           render_height);
    dfu_visual_cursor_draw_vertices_alpha(dfu_osk_vertices, vertex_count,
                                          0.008f, 0.014f, 0.028f, 0.36f);
    dfu_performance_osd_draw_label(
        "RENDER", inner_left + 8.0f * render_scale, render_y + 5.0f,
        72.0f * render_scale, 20.0f, 1.08f, 1.0f, 1.0f, 1.0f);
    dfu_performance_osd_draw_label(
        draw_text, inner_left + 82.0f * render_scale, render_y + 5.0f,
        100.0f * render_scale, 20.0f, 1.02f, 0.30f, 0.66f, 1.0f);
    dfu_performance_osd_draw_label(
        triangle_text, inner_left + 184.0f * render_scale, render_y + 5.0f,
        100.0f * render_scale, 20.0f, 1.02f, 1.0f, 0.62f, 0.22f);
    dfu_performance_osd_draw_label(
        gpu_text, inner_left + 286.0f * render_scale, render_y + 5.0f,
        140.0f * render_scale, 20.0f, 1.02f, 0.34f, 0.92f, 0.63f);
    dfu_performance_osd_draw_label(
        swap_text, inner_left + 428.0f * render_scale, render_y + 5.0f,
        172.0f * render_scale, 20.0f, 1.02f, 0.82f, 0.90f, 0.98f);
}

static void dfu_performance_osd_draw_graph(
    const dfu_performance_osd_snapshot *snapshot,
    const dfu_performance_osd_graph_view *view, int draw_width, int draw_height)
{
    dfu_performance_osd_graph_layout layout;
    float graph_x;
    float graph_y;
    float graph_width;
    float graph_height;
    float values_a[DFU_PERFORMANCE_OSD_GRAPH_POINTS];
    float values_b[DFU_PERFORMANCE_OSD_GRAPH_POINTS];
    float values_c[DFU_PERFORMANCE_OSD_GRAPH_POINTS];
    unsigned char valid_a[DFU_PERFORMANCE_OSD_GRAPH_POINTS];
    unsigned char valid_b[DFU_PERFORMANCE_OSD_GRAPH_POINTS];
    unsigned char valid_c[DFU_PERFORMANCE_OSD_GRAPH_POINTS];
    size_t count;
    size_t points;
    size_t vertex_count = 0;
    char label[48];
    int overview;

    if (!snapshot || !view ||
        !dfu_performance_osd_compute_graph_layout(draw_width, draw_height,
                                                  &layout))
        return;
    graph_x = (float)layout.plot_x;
    graph_y = (float)layout.plot_y;
    graph_width = (float)layout.plot_width;
    graph_height = (float)layout.plot_height;
    overview = snapshot->screen == DFU_PERFORMANCE_OSD_SCREEN_OVERVIEW;
    dfu_visual_cursor_gl.enable(DFU_GL_BLEND);
    dfu_visual_cursor_gl.blend_func_separate(
        DFU_GL_SRC_ALPHA, DFU_GL_ONE_MINUS_SRC_ALPHA, DFU_GL_SRC_ALPHA,
        DFU_GL_ONE_MINUS_SRC_ALPHA);
    if (!overview) {
        (void)dfu_osk_add_rect(&vertex_count, (float)layout.plot_panel_x,
                               (float)layout.plot_panel_y,
                               (float)layout.plot_panel_width,
                               (float)layout.plot_panel_height);
        dfu_visual_cursor_draw_vertices_alpha(dfu_osk_vertices, vertex_count,
                                              0.018f, 0.026f, 0.048f, 0.34f);
        vertex_count = 0;
        dfu_performance_osd_draw_graph_grid(&vertex_count, graph_x, graph_y,
                                            graph_width, graph_height);
        dfu_visual_cursor_draw_vertices_alpha(dfu_osk_vertices, vertex_count,
                                              0.20f, 0.27f, 0.38f, 0.58f);
    }

    memset(values_a, 0, sizeof(values_a));
    memset(values_b, 0, sizeof(values_b));
    memset(values_c, 0, sizeof(values_c));
    memset(valid_a, 0, sizeof(valid_a));
    memset(valid_b, 0, sizeof(valid_b));
    memset(valid_c, 0, sizeof(valid_c));
    count = 0;
    if (overview) {
        dfu_performance_osd_draw_overview(snapshot, view, &layout);
    } else if (snapshot->screen == DFU_PERFORMANCE_OSD_SCREEN_FRAME_TIME) {
        count = view->frame_history_count;
        if (count > DFU_PERFORMANCE_OSD_HISTORY)
            count = DFU_PERFORMANCE_OSD_HISTORY;
        points = count < DFU_PERFORMANCE_OSD_GRAPH_POINTS
                     ? count
                     : DFU_PERFORMANCE_OSD_GRAPH_POINTS;
        for (size_t index = 0; index < points; ++index) {
            size_t slot = dfu_performance_osd_ring_slot(
                view->frame_history_next, count,
                DFU_PERFORMANCE_OSD_HISTORY, index, points);
            values_a[index] = (float)view->frame_history_ns[slot] / 1000000.0f;
            valid_a[index] = view->frame_history_ns[slot] > 0u;
        }
        {
            double maximum = dfu_performance_osd_series_max(
                values_a, valid_a, points, 100.0);
            maximum *= 1.10;
            if (maximum < 100.0)
                maximum = 100.0;
            if (maximum > 1000.0)
                maximum = 1000.0;
            dfu_performance_osd_draw_series(
                values_a, valid_a, points, graph_x, graph_y, graph_width,
                graph_height, 0.0f, (float)maximum, 0.28f, 0.92f, 0.56f);
            {
                static const float reference_ms[] = {
                    16.7f, 33.3f, 50.0f, 100.0f,
                };

                for (size_t index = 0;
                     index < sizeof(reference_ms) / sizeof(reference_ms[0]);
                     ++index) {
                    float guide_y;

                    if ((double)reference_ms[index] >= maximum)
                        continue;
                    guide_y = graph_y + graph_height -
                              graph_height * reference_ms[index] /
                                  (float)maximum;
                    vertex_count = 0;
                    (void)dfu_osk_add_line(&vertex_count, graph_x, guide_y,
                                           graph_x + graph_width, guide_y,
                                           1.0f);
                    dfu_visual_cursor_draw_vertices(
                        dfu_osk_vertices, vertex_count, 0.18f, 0.25f, 0.34f);
                }
            }
            (void)snprintf(label, sizeof(label), "%.0f ms", maximum);
            dfu_performance_osd_draw_label(label, 2.0f, graph_y - 6.0f,
                                           graph_x - 5.0f, 16.0f, 1.05f,
                                           0.65f, 0.78f, 0.88f);
            dfu_performance_osd_draw_label("0", 2.0f, graph_y + graph_height -
                                                   6.0f,
                                           graph_x - 5.0f, 16.0f, 1.05f,
                                           0.65f, 0.78f, 0.88f);
        }
    } else if (snapshot->screen == DFU_PERFORMANCE_OSD_SCREEN_CPU_GPU) {
        count = view->system_history_count;
        if (count > DFU_PERFORMANCE_OSD_SYSTEM_HISTORY)
            count = DFU_PERFORMANCE_OSD_SYSTEM_HISTORY;
        points = count < DFU_PERFORMANCE_OSD_GRAPH_POINTS
                     ? count
                     : DFU_PERFORMANCE_OSD_GRAPH_POINTS;
        for (size_t index = 0; index < points; ++index) {
            size_t slot = dfu_performance_osd_ring_slot(
                view->system_history_next, count,
                DFU_PERFORMANCE_OSD_SYSTEM_HISTORY, index, points);
            const dfu_performance_osd_system_sample *sample =
                &view->system_history[slot];
            values_a[index] = (float)sample->cpu_percent;
            values_b[index] = (float)sample->gpu_percent;
            valid_a[index] = (sample->available & DFU_PERFORMANCE_OSD_SYSTEM_CPU)
                             != 0u;
            valid_b[index] = (sample->available & DFU_PERFORMANCE_OSD_SYSTEM_GPU)
                             != 0u;
        }
        dfu_performance_osd_draw_series(values_a, valid_a, points, graph_x,
                                        graph_y, graph_width, graph_height,
                                        0.0f, 100.0f, 0.30f, 0.66f, 1.0f);
        dfu_performance_osd_draw_series(values_b, valid_b, points, graph_x,
                                        graph_y, graph_width, graph_height,
                                        0.0f, 100.0f, 1.0f, 0.62f, 0.22f);
        dfu_performance_osd_draw_label("100%", 0.0f, graph_y - 6.0f,
                                       graph_x - 5.0f, 16.0f, 1.05f, 0.65f,
                                       0.78f, 0.88f);
        dfu_performance_osd_draw_label("0%", 2.0f, graph_y + graph_height -
                                               6.0f,
                                       graph_x - 5.0f, 16.0f, 1.05f, 0.65f,
                                       0.78f, 0.88f);
    } else if (snapshot->screen ==
               DFU_PERFORMANCE_OSD_SCREEN_CLOCKS_THERMAL) {
        double cpu_max = 100.0;
        double gpu_max = 100.0;
        double temp_max = 100.0;

        count = view->system_history_count;
        if (count > DFU_PERFORMANCE_OSD_SYSTEM_HISTORY)
            count = DFU_PERFORMANCE_OSD_SYSTEM_HISTORY;
        points = count < DFU_PERFORMANCE_OSD_GRAPH_POINTS
                     ? count
                     : DFU_PERFORMANCE_OSD_GRAPH_POINTS;
        for (size_t index = 0; index < points; ++index) {
            size_t slot = dfu_performance_osd_ring_slot(
                view->system_history_next, count,
                DFU_PERFORMANCE_OSD_SYSTEM_HISTORY, index, points);
            const dfu_performance_osd_system_sample *sample =
                &view->system_history[slot];
            values_a[index] = (float)sample->cpu_frequency_mhz;
            values_b[index] = (float)sample->gpu_frequency_mhz;
            values_c[index] = (float)sample->temperature_c;
            valid_a[index] = (sample->available &
                              DFU_PERFORMANCE_OSD_SYSTEM_CPU_FREQ) != 0u;
            valid_b[index] = (sample->available &
                              DFU_PERFORMANCE_OSD_SYSTEM_GPU_FREQ) != 0u;
            valid_c[index] = (sample->available &
                              DFU_PERFORMANCE_OSD_SYSTEM_TEMP) != 0u;
        }
        cpu_max = dfu_performance_osd_series_max(values_a, valid_a, points,
                                                 cpu_max);
        gpu_max = dfu_performance_osd_series_max(values_b, valid_b, points,
                                                 gpu_max);
        temp_max = dfu_performance_osd_series_max(values_c, valid_c, points,
                                                  temp_max);
        for (size_t index = 0; index < points; ++index) {
            if (valid_a[index])
                values_a[index] = (float)((double)values_a[index] * 100.0 /
                                          cpu_max);
            if (valid_b[index])
                values_b[index] = (float)((double)values_b[index] * 100.0 /
                                          gpu_max);
            if (valid_c[index])
                values_c[index] = (float)((double)values_c[index] * 100.0 /
                                          temp_max);
        }
        dfu_performance_osd_draw_series(values_a, valid_a, points, graph_x,
                                        graph_y, graph_width, graph_height,
                                        0.0f, 100.0f, 0.30f, 0.66f, 1.0f);
        dfu_performance_osd_draw_series(values_b, valid_b, points, graph_x,
                                        graph_y, graph_width, graph_height,
                                        0.0f, 100.0f, 1.0f, 0.62f, 0.22f);
        dfu_performance_osd_draw_series(values_c, valid_c, points, graph_x,
                                        graph_y, graph_width, graph_height,
                                        0.0f, 100.0f, 1.0f, 0.35f, 0.72f);
        dfu_performance_osd_draw_label("100%", 0.0f, graph_y - 6.0f,
                                       graph_x - 5.0f, 16.0f, 1.05f, 0.65f,
                                       0.78f, 0.88f);
        dfu_performance_osd_draw_label("0%", 2.0f, graph_y + graph_height -
                                               6.0f,
                                       graph_x - 5.0f, 16.0f, 1.05f, 0.65f,
                                       0.78f, 0.88f);
    } else if (snapshot->screen == DFU_PERFORMANCE_OSD_SCREEN_MEMORY) {
        double maximum;

        count = view->system_history_count;
        if (count > DFU_PERFORMANCE_OSD_SYSTEM_HISTORY)
            count = DFU_PERFORMANCE_OSD_SYSTEM_HISTORY;
        points = count < DFU_PERFORMANCE_OSD_GRAPH_POINTS
                     ? count
                     : DFU_PERFORMANCE_OSD_GRAPH_POINTS;
        for (size_t index = 0; index < points; ++index) {
            size_t slot = dfu_performance_osd_ring_slot(
                view->system_history_next, count,
                DFU_PERFORMANCE_OSD_SYSTEM_HISTORY, index, points);
            const dfu_performance_osd_system_sample *sample =
                &view->system_history[slot];
            values_a[index] = (float)sample->rss_bytes / 1048576.0f;
            values_b[index] = (float)sample->mem_available_bytes / 1048576.0f;
            valid_a[index] = (sample->available & DFU_PERFORMANCE_OSD_SYSTEM_RSS)
                             != 0u;
            valid_b[index] = (sample->available &
                              DFU_PERFORMANCE_OSD_SYSTEM_MEMORY) != 0u;
        }
        maximum = dfu_performance_osd_series_max(values_a, valid_a, points,
                                                 1.0);
        {
            double second = dfu_performance_osd_series_max(values_b, valid_b,
                                                            points, 1.0);
            if (second > maximum)
                maximum = second;
        }
        maximum *= 1.10;
        dfu_performance_osd_draw_series(values_a, valid_a, points, graph_x,
                                        graph_y, graph_width, graph_height,
                                        0.0f, (float)maximum, 0.34f, 0.92f,
                                        0.63f);
        dfu_performance_osd_draw_series(values_b, valid_b, points, graph_x,
                                        graph_y, graph_width, graph_height,
                                        0.0f, (float)maximum, 0.35f, 0.70f,
                                        1.0f);
        (void)snprintf(label, sizeof(label), "%.0f MiB", maximum);
        dfu_performance_osd_draw_label(label, 0.0f, graph_y - 6.0f,
                                       graph_x - 5.0f, 16.0f, 1.05f, 0.65f,
                                       0.78f, 0.88f);
        dfu_performance_osd_draw_label("0", 2.0f, graph_y + graph_height -
                                               6.0f,
                                       graph_x - 5.0f, 16.0f, 1.05f, 0.65f,
                                       0.78f, 0.88f);
    } else if (snapshot->screen == DFU_PERFORMANCE_OSD_SCREEN_RENDER) {
        double draws_max = 1.0;
        double triangles_max = 1.0;
        double swap_max = 16.7;

        count = view->render_history_count;
        if (count > DFU_PERFORMANCE_OSD_HISTORY)
            count = DFU_PERFORMANCE_OSD_HISTORY;
        points = count < DFU_PERFORMANCE_OSD_GRAPH_POINTS
                     ? count
                     : DFU_PERFORMANCE_OSD_GRAPH_POINTS;
        for (size_t index = 0; index < points; ++index) {
            size_t slot = dfu_performance_osd_ring_slot(
                view->render_history_next, count,
                DFU_PERFORMANCE_OSD_HISTORY, index, points);
            const dfu_performance_osd_render_sample *sample =
                &view->render_history[slot];
            values_a[index] = (float)sample->draw_calls;
            values_b[index] = (float)sample->triangles;
            values_c[index] = (float)sample->swap_ns / 1000000.0f;
            valid_a[index] = (sample->available &
                              DFU_PERFORMANCE_OSD_RENDER_COUNTERS) != 0u;
            valid_b[index] = valid_a[index];
            valid_c[index] = (sample->available &
                              DFU_PERFORMANCE_OSD_RENDER_SWAP) != 0u;
        }
        draws_max = dfu_performance_osd_series_max(values_a, valid_a, points,
                                                   draws_max);
        triangles_max = dfu_performance_osd_series_max(
            values_b, valid_b, points, triangles_max);
        swap_max = dfu_performance_osd_series_max(values_c, valid_c, points,
                                                  swap_max);
        draws_max *= 1.10;
        triangles_max *= 1.10;
        swap_max *= 1.10;
        dfu_performance_osd_draw_series(values_a, valid_a, points, graph_x,
                                        graph_y, graph_width, graph_height,
                                        0.0f, (float)draws_max, 0.30f, 0.66f,
                                        1.0f);
        dfu_performance_osd_draw_series(values_b, valid_b, points, graph_x,
                                        graph_y, graph_width, graph_height,
                                        0.0f, (float)triangles_max, 1.0f,
                                        0.62f, 0.22f);
        dfu_performance_osd_draw_series(values_c, valid_c, points, graph_x,
                                        graph_y, graph_width, graph_height,
                                        0.0f, (float)swap_max, 0.34f, 0.92f,
                                        0.63f);
        (void)snprintf(label, sizeof(label), "%.0f", draws_max);
        dfu_performance_osd_draw_label(label, 0.0f, graph_y - 6.0f,
                                       graph_x - 5.0f, 12.0f, 0.75f, 0.65f,
                                       0.78f, 0.88f);
        dfu_performance_osd_draw_label("0", 2.0f, graph_y + graph_height -
                                               6.0f,
                                       graph_x - 5.0f, 12.0f, 0.85f, 0.65f,
                                       0.78f, 0.88f);
    }

    {
        char title[64];
        char current[96];
        char stats[96];
        float large_scale = draw_width >= 480 ? 1.45f : 1.10f;
        float value_scale = draw_width >= 480 ? 1.22f : 1.00f;
        float stats_scale = draw_width >= 480 ? 1.02f : 0.82f;
        float footer_scale = draw_width >= 480 ? 1.02f : 0.78f;

        (void)snprintf(title, sizeof(title), "PERF GRAPH | %s",
                       dfu_performance_osd_screen_name(snapshot->screen));
        (void)snprintf(stats, sizeof(stats), "FPS %.0f  AVG %.1f ms",
                       snapshot->metrics.fps_smooth,
                       snapshot->metrics.average_frame_ms);
        switch (snapshot->screen) {
        case DFU_PERFORMANCE_OSD_SCREEN_FRAME_TIME:
            (void)snprintf(current, sizeof(current), "NOW %.1f ms  P95 %.1f",
                           snapshot->metrics.frame_ms,
                           snapshot->metrics.p95_frame_ms);
            break;
        case DFU_PERFORMANCE_OSD_SCREEN_CPU_GPU:
            (void)snprintf(
                current, sizeof(current), "CPU LOAD %s  GPU LOAD %s",
                snapshot->metrics.process_cpu_available ? "LIVE" : "N/A",
                snapshot->metrics.gpu_util_available ? "LIVE" : "N/A");
            if (snapshot->metrics.process_cpu_available &&
                snapshot->metrics.gpu_util_available)
                (void)snprintf(current, sizeof(current),
                               "CPU LOAD %.0f%%  GPU LOAD %.0f%%",
                               snapshot->metrics.process_cpu_percent,
                               snapshot->metrics.gpu_util_percent);
            break;
        case DFU_PERFORMANCE_OSD_SCREEN_CLOCKS_THERMAL:
            (void)snprintf(
                current, sizeof(current),
                "CPU CLK %.0f  GPU CLK %.0f MHz",
                snapshot->metrics.cpu_frequency_available
                    ? snapshot->metrics.cpu_frequency_mhz
                    : 0.0,
                snapshot->metrics.gpu_frequency_available
                    ? snapshot->metrics.gpu_frequency_mhz
                    : 0.0);
            if (!snapshot->metrics.cpu_frequency_available ||
                !snapshot->metrics.gpu_frequency_available)
                (void)snprintf(current, sizeof(current),
                               "CPU CLK N/A  GPU CLK N/A");
            (void)snprintf(stats, sizeof(stats), "TEMP %s",
                           snapshot->metrics.temperature_available ? "LIVE"
                                                                   : "N/A");
            if (snapshot->metrics.temperature_available)
                (void)snprintf(stats, sizeof(stats), "TEMP %.1f C",
                               snapshot->metrics.temperature_c);
            break;
        case DFU_PERFORMANCE_OSD_SCREEN_MEMORY:
            (void)snprintf(current, sizeof(current), "RSS %.0f  AVAIL %.0f MiB",
                           snapshot->metrics.rss_available
                               ? (double)snapshot->metrics.rss_bytes / 1048576.0
                               : 0.0,
                           snapshot->metrics.mem_available_available
                               ? (double)snapshot->metrics.mem_available_bytes /
                                     1048576.0
                               : 0.0);
            if (!snapshot->metrics.rss_available ||
                !snapshot->metrics.mem_available_available)
                (void)snprintf(current, sizeof(current), "MEMORY N/A");
            break;
        case DFU_PERFORMANCE_OSD_SCREEN_OVERVIEW:
            (void)snprintf(current, sizeof(current), "FPS %.0f  FRAME %.0f ms",
                           snapshot->metrics.fps_smooth,
                           snapshot->metrics.frame_ms);
            if (snapshot->metrics.process_cpu_available &&
                snapshot->metrics.gpu_util_available)
                (void)snprintf(stats, sizeof(stats),
                               "CPU LOAD %.0f%%  GPU LOAD %.0f%%",
                               snapshot->metrics.process_cpu_percent,
                               snapshot->metrics.gpu_util_percent);
            else
                (void)snprintf(stats, sizeof(stats),
                               "CPU LOAD N/A  GPU LOAD N/A");
            break;
        case DFU_PERFORMANCE_OSD_SCREEN_RENDER:
        default:
            if (snapshot->metrics.render_available &
                DFU_PERFORMANCE_OSD_RENDER_COUNTERS)
                (void)snprintf(current, sizeof(current), "DRAW %" PRIu64
                               "  TRI %" PRIu64,
                               snapshot->metrics.draw_calls,
                               snapshot->metrics.triangles);
            else
                (void)snprintf(current, sizeof(current), "DRAW/TRI N/A");
            if ((snapshot->metrics.render_available &
                 (DFU_PERFORMANCE_OSD_RENDER_GPU_TIME |
                  DFU_PERFORMANCE_OSD_RENDER_SWAP)) ==
                (DFU_PERFORMANCE_OSD_RENDER_GPU_TIME |
                 DFU_PERFORMANCE_OSD_RENDER_SWAP))
                (void)snprintf(stats, sizeof(stats),
                               "GPU TIME %.1f ms  SWAP %.1f ms",
                               (double)snapshot->metrics.gpu_time_ns / 1000000.0,
                               (double)snapshot->metrics.swap_ns / 1000000.0);
            else if (snapshot->metrics.render_available &
                     DFU_PERFORMANCE_OSD_RENDER_GPU_TIME)
                (void)snprintf(stats, sizeof(stats), "GPU TIME %.1f ms  SWAP N/A",
                               (double)snapshot->metrics.gpu_time_ns / 1000000.0);
            else if (snapshot->metrics.render_available &
                     DFU_PERFORMANCE_OSD_RENDER_SWAP)
                (void)snprintf(stats, sizeof(stats), "GPU TIME N/A  SWAP %.1f ms",
                               (double)snapshot->metrics.swap_ns / 1000000.0);
            else
                (void)snprintf(stats, sizeof(stats), "GPU TIME N/A  SWAP N/A");
            break;
        }

        vertex_count = 0;
        (void)dfu_osk_add_rect(&vertex_count, (float)layout.top_x,
                               (float)layout.top_y, (float)layout.top_width,
                               (float)layout.top_height);
        (void)dfu_osk_add_rect(&vertex_count, (float)layout.footer_x,
                               (float)layout.footer_y,
                               (float)layout.footer_width,
                               (float)layout.footer_height);
        dfu_visual_cursor_draw_vertices_alpha(
            dfu_osk_vertices, vertex_count, 0.008f, 0.014f, 0.028f, 0.76f);
        dfu_performance_osd_draw_label(
            title, (float)layout.top_x + 10.0f, (float)layout.top_y + 5.0f,
            (float)layout.top_width - 20.0f, 20.0f, large_scale, 1.0f, 1.0f,
            1.0f);
        dfu_performance_osd_draw_label(
            current, (float)layout.top_x + 10.0f,
            (float)layout.top_y + 28.0f, (float)layout.top_width - 20.0f,
            18.0f, value_scale, 0.88f, 0.95f, 1.0f);
        if (draw_height >= 360)
            dfu_performance_osd_draw_label(
                stats, (float)layout.top_x + 10.0f,
                (float)layout.top_y + 47.0f, (float)layout.top_width - 20.0f,
                15.0f, stats_scale, 0.68f, 0.82f, 0.92f);
        dfu_performance_osd_draw_label(
            snapshot->frozen ? "FROZEN | FN+START RESUME"
                             : "LIVE | GAMEPLAY PASS-THROUGH",
            (float)layout.footer_x + 10.0f, (float)layout.footer_y + 5.0f,
            (float)layout.footer_width - 20.0f, 17.0f, footer_scale, 1.0f,
            0.90f, 0.60f);
        dfu_performance_osd_draw_label(
            "PAGE FN+L1/R1 or L2+R-STICK   FN+START FREEZE   CLOSE FN+X, L2+R3",
            (float)layout.footer_x + 10.0f,
            (float)layout.footer_y + 26.0f,
            (float)layout.footer_width - 20.0f, 17.0f, footer_scale, 0.82f,
            0.90f, 0.98f);
    }
    if (!overview && snapshot->screen == DFU_PERFORMANCE_OSD_SCREEN_CPU_GPU) {
        dfu_performance_osd_draw_label("CPU LOAD", graph_x + 8.0f,
                                       graph_y + 4.0f, 76.0f, 16.0f, 1.05f,
                                       0.30f, 0.66f, 1.0f);
        dfu_performance_osd_draw_label("GPU LOAD", graph_x + 100.0f,
                                       graph_y + 4.0f, 82.0f, 16.0f, 1.05f,
                                       1.0f, 0.62f, 0.22f);
    } else if (!overview && snapshot->screen ==
                             DFU_PERFORMANCE_OSD_SCREEN_CLOCKS_THERMAL) {
        dfu_performance_osd_draw_label("CPU CLK", graph_x + 8.0f,
                                       graph_y + 4.0f, 70.0f, 16.0f, 1.05f,
                                       0.30f, 0.66f, 1.0f);
        dfu_performance_osd_draw_label("GPU CLK", graph_x + 94.0f,
                                       graph_y + 4.0f, 76.0f, 16.0f, 1.05f,
                                       1.0f, 0.62f, 0.22f);
        dfu_performance_osd_draw_label("TEMP", graph_x + 186.0f,
                                       graph_y + 4.0f, 56.0f, 16.0f, 1.05f,
                                       1.0f, 0.35f, 0.72f);
    } else if (!overview && snapshot->screen ==
                                  DFU_PERFORMANCE_OSD_SCREEN_MEMORY) {
        dfu_performance_osd_draw_label("RSS", graph_x + 8.0f, graph_y + 4.0f,
                                       48.0f, 16.0f, 1.05f, 0.34f, 0.92f,
                                       0.63f);
        dfu_performance_osd_draw_label("AVAIL", graph_x + 72.0f,
                                       graph_y + 4.0f, 64.0f, 16.0f, 1.05f,
                                       0.35f, 0.70f, 1.0f);
    } else if (!overview && snapshot->screen ==
                                  DFU_PERFORMANCE_OSD_SCREEN_RENDER) {
        dfu_performance_osd_draw_label("DRAW", graph_x + 8.0f,
                                       graph_y + 4.0f, 56.0f, 16.0f, 1.05f,
                                       0.30f, 0.66f, 1.0f);
        dfu_performance_osd_draw_label("TRI", graph_x + 80.0f,
                                       graph_y + 4.0f, 40.0f, 16.0f, 1.05f,
                                       1.0f, 0.62f, 0.22f);
        dfu_performance_osd_draw_label("SWAP", graph_x + 136.0f,
                                       graph_y + 4.0f, 56.0f, 16.0f, 1.05f,
                                       0.34f, 0.92f, 0.63f);
    }
}

static void dfu_performance_osd_draw_text_panel(
    const dfu_performance_osd_snapshot *snapshot, int draw_width,
    int draw_height)
{
    size_t count = 0;
    dfu_performance_osd_text_layout layout;
    float font_scale;

    if (!snapshot || snapshot->line_count == 0u ||
        !dfu_performance_osd_compute_text_layout(
            draw_width, draw_height, snapshot->screen, snapshot->line_count,
            &layout))
        return;
    font_scale = (float)layout.font_scale_milli / 1000.0f;
    (void)dfu_osk_add_rect(&count, (float)layout.panel_x,
                           (float)layout.panel_y,
                           (float)layout.panel_width,
                           (float)layout.panel_height);
    dfu_visual_cursor_draw_vertices_alpha(
        dfu_osk_vertices, count, 0.015f, 0.025f, 0.045f, 0.56f);
    for (size_t index = 0; index < snapshot->line_count; ++index) {
        float text_y = (float)layout.text_y +
                       (float)index * (float)layout.line_height;

        /* Keep every text line in its own bounded batch.  The shared OSK
         * glyph store is fixed-size and fails closed at its capacity. */
        count = 0;
        dfu_osk_draw_text(&count, snapshot->lines[index],
                          strlen(snapshot->lines[index]), (float)layout.text_x,
                          text_y, (float)layout.text_width,
                          (float)layout.line_height, font_scale);
        if (count > 0u)
            dfu_visual_cursor_draw_vertices(dfu_osk_vertices, count, 0.90f,
                                            0.94f, 0.98f);
    }
}

/* Performance telemetry is drawn into the already-present guest framebuffer
 * immediately before SDL_GL_SwapWindow.  It therefore has the same drawable
 * ownership, GL-state save/restore, and teardown boundary as the qualified
 * cursor and OSK overlays. */
static void dfu_performance_osd_draw(void)
{
    dfu_performance_osd_snapshot snapshot;
    dfu_performance_osd_graph_view graph;
    dfu_visual_cursor_gl_state state;
    uint64_t start_ns;
    uint64_t end_ns;
    int draw_width;
    int draw_height;
    int layout_width;
    int layout_height;

    if (!dfu_performance_osd_is_visible(&dfu_input_performance))
        return;
    start_ns = dfu_graphics_monotonic_nanos();
    dfu_performance_osd_get_snapshot(&dfu_input_performance, &snapshot);
    if (!sdl_facade_active || !snapshot.visible ||
        snapshot.line_count == 0u || sdl_drawable_width <= 0 ||
        sdl_drawable_height <= 0) {
        dfu_performance_osd_note_draw_cost(&dfu_input_performance, 0);
        return;
    }
    draw_width = sdl_drawable_width;
    draw_height = sdl_drawable_height;
    /* The OSD keeps the proven 480-line layout and is stretched uniformly.
     * At 16:9 the virtual width follows the real aspect ratio, so the graph
     * still fills the screen while every label and line grows together. */
    layout_width = draw_width;
    layout_height = draw_height;
    if (draw_width > 640 && draw_height > 480) {
        layout_height = 480;
        layout_width = (int)((float)draw_width * 480.0f /
                                 (float)draw_height + 0.5f);
        if (layout_width < 1)
            layout_width = 1;
    }
    if (!dfu_performance_osd_begin_renderer(layout_width, layout_height,
                                            draw_width, draw_height, &state)) {
        end_ns = dfu_graphics_monotonic_nanos();
        dfu_performance_osd_note_draw_cost(
            &dfu_input_performance,
            end_ns >= start_ns ? end_ns - start_ns : 0);
        return;
    }
    if (snapshot.screen >= DFU_PERFORMANCE_OSD_SCREEN_FRAME_TIME &&
        snapshot.screen < DFU_PERFORMANCE_OSD_SCREEN_COUNT) {
        dfu_performance_osd_get_graph_view(&dfu_input_performance, &graph);
        dfu_performance_osd_draw_graph(&snapshot, &graph, layout_width,
                                       layout_height);
    } else {
        dfu_performance_osd_draw_text_panel(&snapshot, layout_width,
                                            layout_height);
    }
    dfu_visual_cursor_restore_state(&state);
    end_ns = dfu_graphics_monotonic_nanos();
    dfu_performance_osd_note_draw_cost(
        &dfu_input_performance,
        end_ns >= start_ns ? end_ns - start_ns : 0);
}

static void dfu_performance_osd_note_render_counters(void)
{
    dfu_performance_osd_screen screen;
    dfu_performance_osd_render_sample sample;
    dfu_perf_live_frame_snapshot live;
    int dashboard_samples_render;

    if (!dfu_performance_osd_is_visible(&dfu_input_performance))
        return;
    screen = dfu_performance_osd_screen_get(&dfu_input_performance);
    dashboard_samples_render =
        screen == DFU_PERFORMANCE_OSD_SCREEN_DETAILED ||
        (screen >= DFU_PERFORMANCE_OSD_SCREEN_FRAME_TIME &&
         screen < DFU_PERFORMANCE_OSD_SCREEN_COUNT);
    if (!dashboard_samples_render)
        return;
    memset(&sample, 0, sizeof(sample));
    /* The fixed live veneer publishes these counters in memory while the
     * dashboard is visible.  It deliberately does not imply JSONL capture or
     * change the formal observatory activation contract. */
    memset(&live, 0, sizeof(live));
    dfu_perf_observatory_get_live_frame_snapshot(&live);
    {
        /* One receipt per process: proves whether the live counters reach the
         * dashboard at all on this exact payload. */
        static int live_receipt_done;
        if (!live_receipt_done) {
            live_receipt_done = 1;
            (void)fprintf(stderr,
                          "PERF_OSD_RENDER live_valid=%d available=0x%x "
                          "draws=%" PRIu64 " triangles=%" PRIu64 "\n",
                          live.valid, (unsigned)live.available,
                          live.draw_calls, live.triangles);
        }
    }
    if (live.valid && (live.available & DFU_PERF_LIVE_RENDER_COUNTERS)) {
        sample.available |= DFU_PERFORMANCE_OSD_RENDER_COUNTERS;
        sample.draw_calls = live.draw_calls;
        sample.triangles = live.triangles;
        sample.program_switches = live.program_switches;
        sample.texture_binds = live.texture_binds;
        sample.framebuffer_switches = live.framebuffer_switches;
        sample.state_calls = live.state_calls;
        sample.redundant_state_calls = live.redundant_state_calls;
        sample.texture_upload_bytes = live.texture_upload_bytes;
        sample.buffer_upload_bytes = live.buffer_upload_bytes;
        sample.blended_draws = live.blended_draws;
        if (live.available & DFU_PERF_LIVE_GPU_TIME) {
            sample.available |= DFU_PERFORMANCE_OSD_RENDER_GPU_TIME;
            sample.gpu_time_ns = live.gpu_time_ns;
        }
    }
    /* Swap duration is noted after the host provider returns, so this sample
     * intentionally receives it through dfu_performance_osd_note_swap_time. */
    dfu_performance_osd_note_render(&dfu_input_performance, &sample);
}

/* Every prepare/cleanup cycle rebuilds the overlay renderer, so the previous
 * program and vertex buffer must be deleted before their handles are dropped;
 * otherwise each cycle leaks one program and one buffer on the Mali driver. */
static void dfu_visual_cursor_release_gl_objects(void)
{
    int have_context = sdl_gl_get_current_context_pointer &&
                       sdl_gl_get_current_context_pointer() != NULL;

    if (!dfu_visual_cursor_gl_loaded ||
        (!dfu_visual_cursor_program && !dfu_visual_cursor_vbo))
        return;
    if (!have_context) {
        dfu_visual_cursor_diag("release-skipped=no-current-context");
        return;
    }
    if (dfu_visual_cursor_program && dfu_visual_cursor_gl.delete_program) {
        dfu_visual_cursor_gl.delete_program(dfu_visual_cursor_program);
        dfu_visual_cursor_program = 0;
    }
    if (dfu_visual_cursor_vbo && dfu_visual_cursor_gl.delete_buffers) {
        dfu_visual_cursor_gl.delete_buffers(1, &dfu_visual_cursor_vbo);
        dfu_visual_cursor_vbo = 0;
    }
    if (dfu_visual_cursor_program || dfu_visual_cursor_vbo)
        dfu_visual_cursor_diag("release-incomplete=delete-entry-point-missing");
}

static void dfu_visual_cursor_renderer_reset(void)
{
    dfu_visual_cursor_release_gl_objects();
    memset(&dfu_visual_cursor_gl, 0, sizeof(dfu_visual_cursor_gl));
    dfu_visual_cursor_gl_loaded = 0;
    dfu_visual_cursor_program = 0;
    dfu_visual_cursor_vbo = 0;
    dfu_visual_cursor_position_location = -1;
    dfu_visual_cursor_resolution_location = -1;
    dfu_visual_cursor_color_location = -1;
    dfu_visual_cursor_enabled_state = -1;
    dfu_visual_cursor_diag_count = 0;
    dfu_visual_cursor_last_draw_valid = 0;
    dfu_visual_cursor_last_x = 0.0f;
    dfu_visual_cursor_last_y = 0.0f;
}

/* The active AArch64 NextOS nxgl adapters preserve the Bionic stack-canary
 * slot around host SDL GL calls.  On glibc/Mali that TPIDR_EL0+0x28 location
 * can be touched by the host graphics stack while an Android guest function
 * is still active.  The executable first-TLS pad makes the slot addressable;
 * these wrappers keep the guest-visible value stable across the same four
 * graphics calls used by Chrono's proven AArch64 adapter. */
#if defined(__aarch64__)
static uintptr_t dfu_tls_guard_save(void)
{
    uintptr_t thread_pointer;
    __asm__ volatile("mrs %0, tpidr_el0" : "=r"(thread_pointer));
    return *(uintptr_t *)(thread_pointer + (uintptr_t)0x28u);
}

static void dfu_tls_guard_restore(uintptr_t guard)
{
    uintptr_t thread_pointer;
    __asm__ volatile("mrs %0, tpidr_el0" : "=r"(thread_pointer));
    *(uintptr_t *)(thread_pointer + (uintptr_t)0x28u) = guard;
}
#else
static uintptr_t dfu_tls_guard_save(void)
{
    return 0;
}

static void dfu_tls_guard_restore(uintptr_t guard)
{
    (void)guard;
}
#endif

static void *dfu_sdl_gl_create_context(void *window)
{
    uintptr_t guard;
    void *result;
    if (!sdl_gl_create_context_pointer)
        return NULL;
    guard = dfu_tls_guard_save();
    result = sdl_gl_create_context_pointer(window);
    dfu_tls_guard_restore(guard);
    return result;
}

static int dfu_sdl_gl_make_current(void *window, void *context)
{
    uintptr_t guard;
    int result;
    if (!sdl_gl_make_current_pointer)
        return -1;
    guard = dfu_tls_guard_save();
    result = sdl_gl_make_current_pointer(window, context);
    dfu_tls_guard_restore(guard);
    return result;
}

static void dfu_sdl_gl_delete_context(void *context)
{
    uintptr_t guard;
    if (!sdl_gl_delete_context_pointer)
        return;
    guard = dfu_tls_guard_save();
    sdl_gl_delete_context_pointer(context);
    dfu_tls_guard_restore(guard);
}

static void dfu_gl_finish_before_swap(void)
{
    static int state = -1; /* -1 unset, 0 off, 1 on */
    static void (*finish_fn)(void);
    if (state < 0) {
        const char *value = getenv("DFU_GLFINISH_BEFORE_SWAP");
        state = value && value[0] == '1' && value[1] == '\0' ? 1 : 0;
    }
    if (!state)
        return;
    if (!finish_fn)
        finish_fn = (void (*)(void))dlsym(RTLD_DEFAULT, "glFinish");
    if (finish_fn)
        finish_fn();
}

static void dfu_sdl_gl_swap_window(void *window)
{
    uintptr_t guard;
    if (!sdl_gl_swap_window_pointer)
        return;
    /* Lab decomposition: drain the GPU before the present call so the swap
     * wait can be attributed to the display rather than to unfinished work. */
    dfu_gl_finish_before_swap();
    guard = dfu_tls_guard_save();
    sdl_gl_swap_window_pointer(window);
    dfu_tls_guard_restore(guard);
}

/* The guest declares a new render size on its window before it draws the
 * frames for that size.  Refreshing the scaling target here, at the bind that
 * starts such a frame, keeps it in step with the guest; refreshing only at the
 * next swap would let one frame render at the new size into a target sized for
 * the old one, which shows as the image shrinking into a corner. */
static void dfu_present_refresh_guest_size(void)
{
    int guest_width = 0;
    int guest_height = 0;

    if (!dfu_android_guest_surface_size(&guest_width, &guest_height))
        return;
    dfu_present_queue_set_guest_size(guest_width, guest_height,
                                     sdl_drawable_width, sdl_drawable_height);
}

/* Guest FBO 0 is redirected to the current queue slot so the guest never
 * renders into the SDL window back buffer while the queue owns presentation. */
static void dfu_present_bind_framebuffer_guest(unsigned int target,
                                               unsigned int framebuffer)
{
    unsigned int mapped;

    dfu_present_refresh_guest_size();
    mapped = dfu_present_queue_map_fbo(framebuffer);

    /* This veneer replaces the wrapped GL symbol, so it must keep the
     * observatory's FBO accounting in step itself. */
    dfu_perf_account_bind_framebuffer(target, mapped);
    dfu_perf_render_graph_bind_framebuffer(target, mapped);
    dfu_present_queue_bind_raw(target, mapped);
}

static void *sdl_window;
static void *sdl_root_context;
static int sdl_video_initialized_by_loader;
static int sdl_gl_library_loaded_by_loader;
static int sdl_selector_video_owned;
static int sdl_selector_egl_owned;
static int sdl_selector_gl_owned;
static unsigned char sdl_display_tag;
static unsigned char sdl_config_tag;
static pthread_mutex_t sdl_context_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t sdl_swap_lock = PTHREAD_MUTEX_INITIALIZER;
static _Thread_local dfu_sdl_context *sdl_current_context;
/* Unity may unbind the EGL context after surface setup and expect the next
 * render/present boundary to restore the most recently bound context.  The
 * active Oceanhorn AArch64 shim keeps the same per-thread last_context
 * fallback; clearing it on every unbind makes the first present silently
 * disappear even though nativeRender completed. */
static _Thread_local dfu_sdl_context *sdl_last_context;
/* Destroying a context frees it on the destroying thread; other threads keep
 * the pointer in their TLS.  The generation invalidates those copies before
 * the swap thread can dereference one. */
static uint64_t sdl_context_generation;
static _Thread_local uint64_t sdl_current_context_generation;
static _Thread_local uint64_t sdl_last_context_generation;

static dfu_sdl_context *dfu_live_current_context(void)
{
    dfu_sdl_context *context = sdl_current_context;

    if (context &&
        sdl_current_context_generation !=
            __atomic_load_n(&sdl_context_generation, __ATOMIC_RELAXED)) {
        sdl_current_context = NULL;
        sdl_current_context_generation = 0;
        return NULL;
    }
    return context;
}

/* The retained handoff pointer must obey the same generation rule as the
 * current binding; otherwise a thread that ever bound a now-destroyed context
 * dereferences freed memory on every swap. */
static dfu_sdl_context *dfu_live_last_context(void)
{
    dfu_sdl_context *context = sdl_last_context;

    if (context &&
        sdl_last_context_generation !=
            __atomic_load_n(&sdl_context_generation, __ATOMIC_RELAXED)) {
        sdl_last_context = NULL;
        sdl_last_context_generation = 0;
        return NULL;
    }
    return context;
}
/* The render/present boundary is not guaranteed to run on the thread that
 * last bound Unity's window context.  Oceanhorn keeps an explicit window
 * owner in addition to each thread's current/last context; retain the same
 * semantic boundary for the SDL-owned DFU facade.  Pbuffer bindings never
 * replace this handoff. */
static dfu_sdl_context *sdl_window_context;
/* A successful guest eglSwapBuffers is the authentic page-flip boundary in
 * the active Oceanhorn path.  DFU checks that result after nativeRender
 * returns, so retain it across the caller/thread boundary instead of issuing
 * a second synthetic flip. */
static int sdl_window_presented;
/* Keep the first host call single-shot without publishing presentation before
 * SDL_GL_SwapWindow has actually returned.  The observer must not turn an
 * entered-but-incomplete host call into a present receipt. */
static int sdl_window_swap_inflight;
/* Always-on handoff accounting.  The guest-visible result of a failed
 * cross-thread make_current stays EGL_TRUE (the retained context presents on
 * its own thread), but the missed present and the displaced-binding restore
 * are counted so a silently dropped frame is visible in the receipt. */
static uint64_t sdl_swap_handoff_attempts;
static uint64_t sdl_swap_handoff_failures;
static uint64_t sdl_swap_handoff_restores;
static uint64_t sdl_swap_handoff_restore_failures;
static uint64_t sdl_guest_swap_calls;
static uint64_t sdl_host_swap_calls;
static uint64_t sdl_first_guest_swap_ns;
static uint64_t sdl_last_guest_swap_ns;
static uint64_t sdl_first_host_swap_ns;
static uint64_t sdl_last_host_swap_ns;
static uint64_t sdl_events_pumped;
static uint64_t sdl_input_diag_button_events;
static uint64_t sdl_input_diag_axis_events;
static uint64_t sdl_input_diag_pump_calls;
static unsigned sdl_input_diag_snapshot_count;
static int sdl_input_diag_active;
static int sdl_input_diag_pump_reported;
static int sdl_input_diag_device_reported;
static uint64_t sdl_quit_events;
static uint64_t sdl_focus_lost_events;
static uint64_t sdl_focus_gained_events;
static uint64_t sdl_device_removed_events;
static uint64_t sdl_drawable_resize_events;
static _Thread_local EGLint sdl_facade_error = EGL_SUCCESS;

/* The earlier revision uses the managed UI-stack pop as a one-way barrier. The guest
 * keeps rendering, but the post-pop readback is not requested until the
 * first three host swaps have returned and the managed pop timestamp is at
 * least 500 ms old. These fields are diagnostic-only and remain inert for
 * ordinary launches. */
static int phase24_pop_barrier_seen;
static uint64_t phase24_pop_timestamp_ns;
static uint64_t phase24_pop_frame;
static unsigned phase24_post_pop_present_count;
static uint64_t phase24_first_post_pop_frame;
static uint64_t phase24_third_post_pop_frame;
static int phase24_post_pop_capture_requested;

/* The framebuffer node is not an authoritative witness on the R36S KMSDRM
 * path: the Mali backbuffer may be live while /dev/fb0 still reads as zero.
 * Match the active NextOS nxgl proof mechanism, but keep it opt-in and outside
 * guest semantics.  The remote harness sets DFU_FRAME_PROOF_DIR only for a
 * controlled diagnostic run; ordinary launches do no readback or file I/O. */
static int dfu_frame_proof_mode = -1;
static volatile unsigned dfu_frame_proof_requests;

enum {
    DFU_FRAME_PROOF_CURSOR_BEFORE_RIGHT = 1u << 0,
    DFU_FRAME_PROOF_CURSOR_RIGHT_START = 1u << 1,
    DFU_FRAME_PROOF_CURSOR_DISPLACED = 1u << 2,
    DFU_FRAME_PROOF_CURSOR_INTERIOR = 1u << 3,
    DFU_FRAME_PROOF_CURSOR_NEUTRAL_INTERIOR = 1u << 4,
    DFU_FRAME_PROOF_CURSOR_VERTICAL_START = 1u << 5,
    DFU_FRAME_PROOF_CURSOR_VERTICAL_DISPLACED = 1u << 6,
    DFU_FRAME_PROOF_CURSOR_NEUTRAL_AFTER = 1u << 7,
    DFU_FRAME_PROOF_CURSOR_CENTER_BASELINE = 1u << 8,
    DFU_FRAME_PROOF_CURSOR_CENTER_TARGET = 1u << 9,
    DFU_FRAME_PROOF_CURSOR_CENTER_AFTER = 1u << 10,
    DFU_FRAME_PROOF_PHASE24_INITIAL_OPTIONS_PLAY = 1u << 11,
    DFU_FRAME_PROOF_PHASE24_AFTER_PLAY_ACCEPTED = 1u << 12,
    DFU_FRAME_PROOF_PHASE24_BLACK_VIDPLAYER = 1u << 13,
    DFU_FRAME_PROOF_PHASE24_AFTER_DIAGNOSTIC_A = 1u << 14,
    DFU_FRAME_PROOF_PHASE24_AFTER_VIDPLAYER_POP = 1u << 15,
    DFU_FRAME_PROOF_PHASE25_INITIAL_OPTIONS_PLAY = 1u << 16,
    DFU_FRAME_PROOF_PHASE25_AFTER_PLAY_ACCEPTED = 1u << 17,
    DFU_FRAME_PROOF_PHASE25_BLACK_VIDPLAYER = 1u << 18,
    DFU_FRAME_PROOF_PHASE25_AFTER_DIAGNOSTIC_A = 1u << 19,
    DFU_FRAME_PROOF_PHASE25_STARTWINDOW_500MS = 1u << 20,
    DFU_FRAME_PROOF_PHASE25_STARTWINDOW_2S = 1u << 21,
    DFU_FRAME_PROOF_PHASE25_STARTWINDOW_5S = 1u << 22,
    DFU_FRAME_PROOF_PHASE25_STARTWINDOW_10S = 1u << 23,
    DFU_FRAME_PROOF_PHASE25_MANUAL_CAPTURE = 1u << 24,
    DFU_FRAME_PROOF_PHASE26_MAPPING_CAPTURE = 1u << 25,
};

static unsigned dfu_graphics_frame_proof_label_bit(const char *label)
{
    if (!label)
        return 0;
    if (strcmp(label, "cursor-before-right") == 0)
        return DFU_FRAME_PROOF_CURSOR_BEFORE_RIGHT;
    if (strcmp(label, "cursor-right-start") == 0)
        return DFU_FRAME_PROOF_CURSOR_RIGHT_START;
    if (strcmp(label, "cursor-displaced") == 0)
        return DFU_FRAME_PROOF_CURSOR_DISPLACED;
    if (strcmp(label, "cursor-interior") == 0)
        return DFU_FRAME_PROOF_CURSOR_INTERIOR;
    if (strcmp(label, "cursor-neutral-interior") == 0)
        return DFU_FRAME_PROOF_CURSOR_NEUTRAL_INTERIOR;
    if (strcmp(label, "cursor-vertical-start") == 0)
        return DFU_FRAME_PROOF_CURSOR_VERTICAL_START;
    if (strcmp(label, "cursor-vertical-displaced") == 0)
        return DFU_FRAME_PROOF_CURSOR_VERTICAL_DISPLACED;
    if (strcmp(label, "cursor-neutral-after") == 0)
        return DFU_FRAME_PROOF_CURSOR_NEUTRAL_AFTER;
    if (strcmp(label, "cursor-center-baseline") == 0)
        return DFU_FRAME_PROOF_CURSOR_CENTER_BASELINE;
    if (strcmp(label, "cursor-center-target") == 0)
        return DFU_FRAME_PROOF_CURSOR_CENTER_TARGET;
    if (strcmp(label, "cursor-center-after") == 0)
        return DFU_FRAME_PROOF_CURSOR_CENTER_AFTER;
    if (strcmp(label, "phase24-initial-options-play") == 0)
        return DFU_FRAME_PROOF_PHASE24_INITIAL_OPTIONS_PLAY;
    if (strcmp(label, "phase24-after-play-accepted") == 0)
        return DFU_FRAME_PROOF_PHASE24_AFTER_PLAY_ACCEPTED;
    if (strcmp(label, "phase24-black-vidplayer") == 0)
        return DFU_FRAME_PROOF_PHASE24_BLACK_VIDPLAYER;
    if (strcmp(label, "phase24-after-diagnostic-a") == 0)
        return DFU_FRAME_PROOF_PHASE24_AFTER_DIAGNOSTIC_A;
    if (strcmp(label, "phase24-after-vidplayer-pop") == 0)
        return DFU_FRAME_PROOF_PHASE24_AFTER_VIDPLAYER_POP;
    if (strcmp(label, "phase25-initial-options-play") == 0)
        return DFU_FRAME_PROOF_PHASE25_INITIAL_OPTIONS_PLAY;
    if (strcmp(label, "phase25-after-play-accepted") == 0)
        return DFU_FRAME_PROOF_PHASE25_AFTER_PLAY_ACCEPTED;
    if (strcmp(label, "phase25-black-vidplayer") == 0)
        return DFU_FRAME_PROOF_PHASE25_BLACK_VIDPLAYER;
    if (strcmp(label, "phase25-after-diagnostic-a") == 0)
        return DFU_FRAME_PROOF_PHASE25_AFTER_DIAGNOSTIC_A;
    if (strcmp(label, "phase25-startwindow-500ms") == 0)
        return DFU_FRAME_PROOF_PHASE25_STARTWINDOW_500MS;
    if (strcmp(label, "phase25-startwindow-2s") == 0)
        return DFU_FRAME_PROOF_PHASE25_STARTWINDOW_2S;
    if (strcmp(label, "phase25-startwindow-5s") == 0)
        return DFU_FRAME_PROOF_PHASE25_STARTWINDOW_5S;
    if (strcmp(label, "phase25-startwindow-10s") == 0)
        return DFU_FRAME_PROOF_PHASE25_STARTWINDOW_10S;
    if (strcmp(label, "phase25-manual-capture") == 0)
        return DFU_FRAME_PROOF_PHASE25_MANUAL_CAPTURE;
    if (strcmp(label, "phase26-mapping-capture") == 0)
        return DFU_FRAME_PROOF_PHASE26_MAPPING_CAPTURE;
    return 0;
}

static const char *dfu_graphics_frame_proof_label_name(unsigned bit)
{
    switch (bit) {
    case DFU_FRAME_PROOF_CURSOR_BEFORE_RIGHT:
        return "cursor-before-right";
    case DFU_FRAME_PROOF_CURSOR_RIGHT_START:
        return "cursor-right-start";
    case DFU_FRAME_PROOF_CURSOR_DISPLACED:
        return "cursor-displaced";
    case DFU_FRAME_PROOF_CURSOR_INTERIOR:
        return "cursor-interior";
    case DFU_FRAME_PROOF_CURSOR_NEUTRAL_INTERIOR:
        return "cursor-neutral-interior";
    case DFU_FRAME_PROOF_CURSOR_VERTICAL_START:
        return "cursor-vertical-start";
    case DFU_FRAME_PROOF_CURSOR_VERTICAL_DISPLACED:
        return "cursor-vertical-displaced";
    case DFU_FRAME_PROOF_CURSOR_NEUTRAL_AFTER:
        return "cursor-neutral-after";
    case DFU_FRAME_PROOF_CURSOR_CENTER_BASELINE:
        return "cursor-center-baseline";
    case DFU_FRAME_PROOF_CURSOR_CENTER_TARGET:
        return "cursor-center-target";
    case DFU_FRAME_PROOF_CURSOR_CENTER_AFTER:
        return "cursor-center-after";
    case DFU_FRAME_PROOF_PHASE24_INITIAL_OPTIONS_PLAY:
        return "phase24-initial-options-play";
    case DFU_FRAME_PROOF_PHASE24_AFTER_PLAY_ACCEPTED:
        return "phase24-after-play-accepted";
    case DFU_FRAME_PROOF_PHASE24_BLACK_VIDPLAYER:
        return "phase24-black-vidplayer";
    case DFU_FRAME_PROOF_PHASE24_AFTER_DIAGNOSTIC_A:
        return "phase24-after-diagnostic-a";
    case DFU_FRAME_PROOF_PHASE24_AFTER_VIDPLAYER_POP:
        return "phase24-after-vidplayer-pop";
    case DFU_FRAME_PROOF_PHASE25_INITIAL_OPTIONS_PLAY:
        return "phase25-initial-options-play";
    case DFU_FRAME_PROOF_PHASE25_AFTER_PLAY_ACCEPTED:
        return "phase25-after-play-accepted";
    case DFU_FRAME_PROOF_PHASE25_BLACK_VIDPLAYER:
        return "phase25-black-vidplayer";
    case DFU_FRAME_PROOF_PHASE25_AFTER_DIAGNOSTIC_A:
        return "phase25-after-diagnostic-a";
    case DFU_FRAME_PROOF_PHASE25_STARTWINDOW_500MS:
        return "phase25-startwindow-500ms";
    case DFU_FRAME_PROOF_PHASE25_STARTWINDOW_2S:
        return "phase25-startwindow-2s";
    case DFU_FRAME_PROOF_PHASE25_STARTWINDOW_5S:
        return "phase25-startwindow-5s";
    case DFU_FRAME_PROOF_PHASE25_STARTWINDOW_10S:
        return "phase25-startwindow-10s";
    case DFU_FRAME_PROOF_PHASE25_MANUAL_CAPTURE:
        return "phase25-manual-capture";
    case DFU_FRAME_PROOF_PHASE26_MAPPING_CAPTURE:
        return "phase26-mapping-capture";
    default:
        return NULL;
    }
}

static int dfu_graphics_phase24_label(const char *label)
{
    return label && strncmp(label, "phase24-", 8) == 0;
}

static int dfu_graphics_phase25_label(const char *label)
{
    return label && strncmp(label, "phase25-", 8) == 0;
}

void dfu_graphics_request_frame_proof(const char *label)
{
    unsigned bit = dfu_graphics_frame_proof_label_bit(label);

    if (!bit)
        return;
    __atomic_fetch_or(&dfu_frame_proof_requests, bit, __ATOMIC_RELAXED);
    if (dfu_diag_is_active()) {
        char detail[128];
        (void)snprintf(detail, sizeof(detail), "label=%s requested", label);
        dfu_diag_emit("graphics-frame-proof", detail);
    }
}

static EGLBoolean dfu_egl_query_surface(EGLDisplay value, EGLSurface handle,
                                         EGLint attribute, EGLint *result);

enum {
    DFU_INPUT_BUTTON_A = 0,
    DFU_INPUT_BUTTON_B,
    DFU_INPUT_BUTTON_X,
    DFU_INPUT_BUTTON_Y,
    DFU_INPUT_BUTTON_L1,
    DFU_INPUT_BUTTON_R1,
    DFU_INPUT_BUTTON_BACK,
    DFU_INPUT_BUTTON_START,
    DFU_INPUT_BUTTON_L3,
    DFU_INPUT_BUTTON_R3,
    DFU_INPUT_BUTTON_UP,
    DFU_INPUT_BUTTON_DOWN,
    DFU_INPUT_BUTTON_LEFT,
    DFU_INPUT_BUTTON_RIGHT,
    DFU_INPUT_BUTTON_L2,
    DFU_INPUT_BUTTON_R2,
    DFU_INPUT_BUTTON_COUNT,
};

static const int dfu_input_keycodes[DFU_INPUT_BUTTON_COUNT] = {
    96, 97, 99, 100, 102, 103, 109, 108,
    106, 107, 19, 20, 21, 22, 104, 105,
};

/* The owner libunity build maps Android BUTTON_2..BUTTON_5 (189..192) to
 * legacy Unity JoystickButton16..19, which is what KeyBinds binds.  This is a
 * property of the engine build, not of one pad, so every real controller uses
 * it; only the synthetic automated-test pad keeps arrow keycodes because the
 * input tests assert 19..22. */
static const int dfu_input_go_super_dpad_keycodes[4] = {
    189, 190, 191, 192,
};
/* The keycode sent on a D-pad press is latched for its release: L2 can change
 * between press and release, and recomputing would strand the first code. */
static int dfu_input_dpad_sent_keycode[4];
static int dfu_input_go_super_dpad_translation_active;
static int dfu_input_keycode_for_button(int button);

static const int dfu_input_controller_button_map[17] = {
    DFU_INPUT_BUTTON_A, DFU_INPUT_BUTTON_B, DFU_INPUT_BUTTON_X,
    DFU_INPUT_BUTTON_Y, DFU_INPUT_BUTTON_BACK, -1,
    DFU_INPUT_BUTTON_START, DFU_INPUT_BUTTON_L3, DFU_INPUT_BUTTON_R3,
    DFU_INPUT_BUTTON_L1, DFU_INPUT_BUTTON_R1, DFU_INPUT_BUTTON_UP,
    DFU_INPUT_BUTTON_DOWN, DFU_INPUT_BUTTON_LEFT, DFU_INPUT_BUTTON_RIGHT,
    -1, -1,
};

/* SDL keeps the physical GO-Super FN button outside the normal mapped
 * gameplay set.  It is the Guide ordinal in the GameController API and the
 * raw BTN_TRIGGER_HAPPY5 ordinal observed on /dev/input/event2. */
#define DFU_INPUT_SDL_CONTROLLER_FN 5u
#define DFU_INPUT_SDL_RAW_FN 16u

/* This is the same positional fallback used by Oceanhorn for pads that are
 * visible to SDL_Joystick but have no SDL_GameController mapping. */
static const int dfu_input_raw_button_map[16] = {
    DFU_INPUT_BUTTON_A, DFU_INPUT_BUTTON_B, DFU_INPUT_BUTTON_X,
    DFU_INPUT_BUTTON_Y, DFU_INPUT_BUTTON_L1, DFU_INPUT_BUTTON_R1,
    DFU_INPUT_BUTTON_L2, DFU_INPUT_BUTTON_R2, DFU_INPUT_BUTTON_L3,
    DFU_INPUT_BUTTON_R3, -1, -1, -1, -1, DFU_INPUT_BUTTON_BACK,
    DFU_INPUT_BUTTON_START,
};

/* Knulli's rk3326 kernel reports the GO-Super face buttons in a mirrored
 * order (the physical A arrives as BTN_EAST), and its SDL build has no
 * mapping for the pad, so the positional fallback below is used.  The
 * launcher exports DFU_GO_SUPER_FACE_SWAP=1 only on that firmware. */
static int dfu_input_face_swap_enabled(void)
{
    const char *setting = getenv("DFU_GO_SUPER_FACE_SWAP");
    return setting && strcmp(setting, "1") == 0;
}

static int dfu_input_face_button_swap(int button)
{
    switch (button) {
    case DFU_INPUT_BUTTON_A:
        return DFU_INPUT_BUTTON_B;
    case DFU_INPUT_BUTTON_B:
        return DFU_INPUT_BUTTON_A;
    case DFU_INPUT_BUTTON_X:
        return DFU_INPUT_BUTTON_Y;
    case DFU_INPUT_BUTTON_Y:
        return DFU_INPUT_BUTTON_X;
    default:
        return button;
    }
}

static int dfu_input_selected_instance(void)
{
    if (dfu_input_automated_selected_instance >= 0)
        return dfu_input_automated_selected_instance;
    return (sdl_input_controller || sdl_input_joystick)
               ? dfu_input_controller_instance : -1;
}

static dfu_input_button_filter_decision dfu_input_classify_button(
    int controller_event, int event_instance, int mapped)
{
    if (!sdl_input_controller && !sdl_input_joystick)
        return DFU_INPUT_BUTTON_DEVICE_FILTER_REJECTED;
    return dfu_input_button_filter_classify(
        controller_event, sdl_input_controller != NULL,
        dfu_input_controller_instance, dfu_input_selected_instance(),
        event_instance, mapped);
}

static const char *dfu_input_button_name(int button)
{
    switch (button) {
    case DFU_INPUT_BUTTON_A:
        return "A";
    case DFU_INPUT_BUTTON_B:
        return "B";
    case DFU_INPUT_BUTTON_X:
        return "X";
    case DFU_INPUT_BUTTON_Y:
        return "Y";
    case DFU_INPUT_BUTTON_L1:
        return "L1";
    case DFU_INPUT_BUTTON_R1:
        return "R1";
    case DFU_INPUT_BUTTON_BACK:
        return "BACK";
    case DFU_INPUT_BUTTON_START:
        return "START";
    case DFU_INPUT_BUTTON_L3:
        return "L3";
    case DFU_INPUT_BUTTON_R3:
        return "R3";
    case DFU_INPUT_BUTTON_UP:
        return "UP";
    case DFU_INPUT_BUTTON_DOWN:
        return "DOWN";
    case DFU_INPUT_BUTTON_LEFT:
        return "LEFT";
    case DFU_INPUT_BUTTON_RIGHT:
        return "RIGHT";
    case DFU_INPUT_BUTTON_L2:
        return "L2";
    case DFU_INPUT_BUTTON_R2:
        return "R2";
    default:
        return "other";
    }
}

#if defined(DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD)
static dfu_controller_control dfu_input_profile_control_for_button(int button)
{
    switch (button) {
    case DFU_INPUT_BUTTON_A:
        return DFU_CONTROLLER_CONTROL_A;
    case DFU_INPUT_BUTTON_B:
        return DFU_CONTROLLER_CONTROL_B;
    case DFU_INPUT_BUTTON_X:
        return DFU_CONTROLLER_CONTROL_X;
    case DFU_INPUT_BUTTON_Y:
        return DFU_CONTROLLER_CONTROL_Y;
    case DFU_INPUT_BUTTON_L1:
        return DFU_CONTROLLER_CONTROL_L1;
    case DFU_INPUT_BUTTON_R1:
        return DFU_CONTROLLER_CONTROL_R1;
    case DFU_INPUT_BUTTON_BACK:
        return DFU_CONTROLLER_CONTROL_SELECT;
    case DFU_INPUT_BUTTON_START:
        return DFU_CONTROLLER_CONTROL_START;
    case DFU_INPUT_BUTTON_L3:
        return DFU_CONTROLLER_CONTROL_L3;
    case DFU_INPUT_BUTTON_R3:
        return DFU_CONTROLLER_CONTROL_R3;
    case DFU_INPUT_BUTTON_UP:
        return DFU_CONTROLLER_CONTROL_UP;
    case DFU_INPUT_BUTTON_DOWN:
        return DFU_CONTROLLER_CONTROL_DOWN;
    case DFU_INPUT_BUTTON_LEFT:
        return DFU_CONTROLLER_CONTROL_LEFT;
    case DFU_INPUT_BUTTON_RIGHT:
        return DFU_CONTROLLER_CONTROL_RIGHT;
    default:
        return DFU_CONTROLLER_CONTROL_COUNT;
    }
}

static int dfu_input_profile_note_logical_button(int button, int down)
{
    dfu_controller_control control;
    uint64_t now_ns;

    control = dfu_input_profile_control_for_button(button);
    if (control >= DFU_CONTROLLER_CONTROL_COUNT)
        return 0;
#if defined(DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME)
    if (dfu_input_controller_settings_consume_button(button, down))
        return 1;
#endif
    now_ns = dfu_graphics_monotonic_nanos();
    if (dfu_controller_profile_sync_note_button(
            &dfu_input_profile_sync, control, down, now_ns))
        return 1;
    if (!dfu_input_profile_active)
        return 0;
    dfu_controller_profile_input_button(
        &dfu_input_profile_input, control, down, now_ns);
    return 1;
}

static int dfu_input_profile_note_fn(int down, uint64_t now_ns)
{
#if defined(DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME)
    if (dfu_input_controller_settings_consume_button(
            DFU_INPUT_BUTTON_COUNT, down))
        return 1;
#endif
    if (dfu_controller_profile_sync_note_button(
            &dfu_input_profile_sync, DFU_CONTROLLER_CONTROL_FN, down, now_ns))
        return 1;
    if (!dfu_input_profile_active)
        return 0;
    dfu_controller_profile_input_button(
        &dfu_input_profile_input, DFU_CONTROLLER_CONTROL_FN, down, now_ns);
    return 1;
}

/* Profile mode owns FN as a chord modifier, so the independent FN service
 * never sees it.  The profile input state is then the authoritative source
 * for "FN is held" when the D-pad action is dispatched. */
static int dfu_input_profile_fn_held(void)
{
    return dfu_input_profile_active &&
           (dfu_input_profile_input.physical_mask &
            (UINT64_C(1) << DFU_CONTROLLER_CONTROL_FN)) != 0u;
}
#endif

static void dfu_input_phase13_selected_identity(char *detail,
                                                 size_t detail_size)
{
    const char *name = NULL;
    const char *path = NULL;
    uint16_t vendor = 0;
    uint16_t product = 0;
    int index = dfu_input_automated_selected_index;

    if (index >= 0) {
        name = sdl_joystick_name_for_index_pointer
                   ? sdl_joystick_name_for_index_pointer(index)
                   : NULL;
        path = sdl_joystick_path_for_index_pointer
                   ? sdl_joystick_path_for_index_pointer(index)
                   : NULL;
        vendor = sdl_joystick_get_device_vendor_pointer
                     ? sdl_joystick_get_device_vendor_pointer(index)
                     : 0;
        product = sdl_joystick_get_device_product_pointer
                      ? sdl_joystick_get_device_product_pointer(index)
                      : 0;
    }
    (void)snprintf(detail, detail_size,
                   "selected_index=%d selected_instance=%d "
                   "selected_name=%s selected_path=%s "
                   "selected_vid=0x%04x selected_pid=0x%04x",
                   index, dfu_input_automated_selected_instance,
                   name && *name ? name : "unknown", path && *path ? path
                                                                    : "unknown",
                   vendor, product);
}

static void dfu_input_phase13_observe_button_event(
    const dfu_sdl_event *event)
{
    uint32_t type;
    uint32_t instance = 0;
    unsigned ordinal;
    int mapped = -1;
    int controller_event;
    int down;
    const char *api;
    const char *type_name;
    char identity[420];
    char fields[1100];
    dfu_input_button_filter_decision decision;

    if (!event)
        return;
    type = event->type;
    controller_event = type == SDL_CONTROLLERBUTTONDOWN ||
                       type == SDL_CONTROLLERBUTTONUP;
    if (!controller_event && type != SDL_JOYBUTTONDOWN &&
        type != SDL_JOYBUTTONUP)
        return;
    ordinal = event->bytes[12];
    if (controller_event) {
        if (ordinal < sizeof(dfu_input_controller_button_map) /
                           sizeof(dfu_input_controller_button_map[0]))
            mapped = dfu_input_controller_button_map[ordinal];
        api = "SDL_GameController";
        type_name = type == SDL_CONTROLLERBUTTONDOWN
                        ? "SDL_CONTROLLERBUTTONDOWN"
                        : "SDL_CONTROLLERBUTTONUP";
    } else {
        if (ordinal < sizeof(dfu_input_raw_button_map) /
                           sizeof(dfu_input_raw_button_map[0]))
            mapped = dfu_input_raw_button_map[ordinal];
        api = "SDL_Joystick";
        type_name = type == SDL_JOYBUTTONDOWN ? "SDL_JOYBUTTONDOWN"
                                              : "SDL_JOYBUTTONUP";
    }
    memcpy(&instance, event->bytes + 8, sizeof(instance));
    down = type == SDL_CONTROLLERBUTTONDOWN || type == SDL_JOYBUTTONDOWN;
    decision = dfu_input_classify_button(controller_event, (int)instance, mapped);
    dfu_input_phase13_selected_identity(identity, sizeof(identity));
    (void)snprintf(
        fields, sizeof(fields),
        "event_type=%s event_api=%s action=%s ordinal=%u "
        "button_name=%s mapped_button=%d mapped_name=%s "
        "event_instance=%" PRIu32 " decision=%s %s",
        type_name, api, down ? "DOWN" : "UP", ordinal,
        mapped >= 0 ? dfu_input_button_name(mapped) : "unmapped", mapped,
        mapped >= 0 ? dfu_input_button_name(mapped) : "none", instance,
        dfu_input_button_filter_decision_name(decision), identity);
    dfu_automated_input_phase13_note_sdl_button(api, fields);
}

static void dfu_input_phase13_observe_polled_button(int logical_button,
                                                    int ordinal, int down,
                                                    int initial)
{
    char identity[420];
    char fields[1050];

    if (logical_button < DFU_INPUT_BUTTON_A ||
        logical_button > DFU_INPUT_BUTTON_B)
        return;
    dfu_input_phase13_selected_identity(identity, sizeof(identity));
    (void)snprintf(
        fields, sizeof(fields),
        "event_type=SDL_GameControllerGetButton event_api=SDL_GameController "
        "action=%s ordinal=%d button_name=%s mapped_button=%d mapped_name=%s "
        "decision=accepted sample=%s %s",
        down ? "DOWN" : "UP", ordinal, dfu_input_button_name(logical_button),
        ordinal, dfu_input_button_name(logical_button),
        initial ? "initial" : "edge", identity);
    dfu_automated_input_phase13_note_sdl_button("SDL_GameControllerGetButton",
                                                fields);
}

static void dfu_input_diag(const char *detail)
{
    if (!dfu_diag_is_active() || !detail || dfu_input_diag_count >= 64u)
        return;
    ++dfu_input_diag_count;
    dfu_diag_emit("input-bridge", detail);
}

static void dfu_input_console_scroll_diag(const char *source, int16_t raw,
                                          float normalized)
{
    char detail[256];
    const char *deadzone = normalized == 0.0f ? "zero" : "passed";

    if (!dfu_diag_is_active() || !source ||
        dfu_input_console_scroll_diag_count >= 64u)
        return;
    ++dfu_input_console_scroll_diag_count;
    (void)snprintf(detail, sizeof(detail),
                   "source=%s axis=RIGHTY ordinal=%u raw=%d "
                   "normalized=%.4f deadzone=%s osk_visible=1 "
                   "axis_owner=console-modal-candidate",
                   source, DFU_OSK_CONSOLE_AXIS_RIGHT_Y, (int)raw,
                   (double)normalized, deadzone);
    dfu_diag_emit("console-scroll-input", detail);
}

static void dfu_input_button_diag(const char *detail)
{
    if (!dfu_diag_is_active() || !detail || dfu_input_button_diag_count >= 64u)
        return;
    ++dfu_input_button_diag_count;
    dfu_diag_emit("input-bridge", detail);
}

static void dfu_input_key_diag(const char *detail)
{
    if (!dfu_diag_is_active() || !detail || dfu_input_key_diag_count >= 64u)
        return;
    ++dfu_input_key_diag_count;
    dfu_diag_emit("input-bridge", detail);
}

static void dfu_automated_input_diag(const char *detail)
{
    if (dfu_diag_is_active() && detail)
        dfu_diag_emit("automated-input", detail);
}

static void dfu_input_poll_diag(uint64_t poll_sequence, int pointer_mode)
{
    const char *setting = getenv("DFU_INPUT_CONTRACT_DIAGNOSTICS");
    char detail[320];
    int injection_pending;
    int active_sample;

    if (!setting || strcmp(setting, "1") != 0 || !dfu_diag_is_active() ||
        dfu_input_poll_diag_count >= 64u)
        return;
    injection_pending = !pointer_mode && dfu_input_contract_motion_due(
                                               dfu_input_state.sequence,
                                               dfu_input_last_motion_sequence,
                                               poll_sequence,
                                               dfu_input_last_motion_poll_sequence);
    active_sample = pointer_mode || dfu_input_raw_axes[0] != 0 ||
                    dfu_input_raw_axes[1] != 0 || dfu_input_raw_axes[2] != 0 ||
                    dfu_input_raw_axes[3] != 0 || dfu_input_raw_axes[4] != 0 ||
                    dfu_input_raw_axes[5] != 0 || injection_pending;
    if (!active_sample && poll_sequence > 4u && poll_sequence % 60u != 0u)
        return;
    (void)snprintf(
        detail, sizeof(detail),
        "poll=%" PRIu64 " pointer=%d raw_lx=%d raw_ly=%d "
        "lx=%.2f ly=%.2f rx=%.2f ry=%.2f sequence=%" PRIu64
        " last=%" PRIu64 " last_poll=%" PRIu64 " injection_pending=%d",
        poll_sequence, pointer_mode, (int)dfu_input_raw_axes[0],
        (int)dfu_input_raw_axes[1], (double)dfu_input_state.axes[0],
        (double)dfu_input_state.axes[1], (double)dfu_input_state.axes[2],
        (double)dfu_input_state.axes[3], dfu_input_state.sequence,
        dfu_input_last_motion_sequence, dfu_input_last_motion_poll_sequence,
        injection_pending);
    ++dfu_input_poll_diag_count;
    dfu_diag_emit("input-sample", detail);
}

static void dfu_input_resolve_injector(void)
{
    if (!dfu_input_active || !dfu_input_env || !dfu_input_player ||
        dfu_input_inject)
        return;
    dfu_input_inject = dfu_jni_find_native_by_name("nativeInjectEvent");
    if (!dfu_input_inject)
        dfu_input_diag("nativeInjectEvent=unavailable");
    else
        dfu_input_diag("nativeInjectEvent=resolved");
}

static int dfu_input_inject_key_code(int keycode, int scancode, int source,
                                     int device_id, int down)
{
    void *event;
    int consumed;
    int64_t event_time;
    int64_t down_time;

    dfu_input_resolve_injector();
    if (!dfu_input_inject) {
        dfu_automated_input_phase13_note_android_failure(
            keycode, down, source, device_id, -1, "injector-unavailable");
        return 0;
    }
    event = dfu_jni_input_key_event_source(down ? 0 : 1, keycode, scancode,
                                           source, device_id);
    if (!event) {
        dfu_automated_input_phase13_note_android_failure(
            keycode, down, source, device_id, -1, "key-event-construction");
        return 0;
    }
    event_time = dfu_jni_input_event_time(event);
    down_time = dfu_jni_input_down_time(event);
    consumed = ((int (*)(void *, void *, void *, int))dfu_input_inject)(
        dfu_input_env, dfu_input_player, event, 0);
    {
        char detail[320];
        int trace_active = dfu_automated_input_trace_active();
        int detail_active = trace_active || dfu_phase26_mapping_armed() ||
            (dfu_diag_is_active() && dfu_input_key_diag_count < 64u);

        if (detail_active) {
            (void)snprintf(detail, sizeof(detail),
                           "key-event=1 keycode=%d action=%d action_name=%s "
                           "source=0x%x device=%d repeat=0 meta=0 flags=0 "
                           "scancode=%d event_time=%" PRId64
                           " down_time=%" PRId64
                           " nativeInjectEvent_result=%d",
                           keycode, down ? 0 : 1, down ? "DOWN" : "UP", source,
                           device_id, scancode, event_time, down_time, consumed);
            dfu_input_key_diag(detail);
            dfu_phase26_mapping_emit(detail);
        }
        dfu_automated_input_phase11_note_android_key(keycode, down, consumed);
        if (trace_active) {
            char unity_detail[192];

            dfu_automated_input_trace_event("ANDROID", "KeyEvent", detail);
            (void)snprintf(unity_detail, sizeof(unity_detail),
                           "dispatch=nativeInjectEvent keycode=%d action=%s "
                           "result=%d", keycode, down ? "DOWN" : "UP",
                           consumed);
            dfu_automated_input_trace_event("UNITY", "input-dispatch",
                                            unity_detail);
        }
    }
    dfu_phase26_mapping_note_key_event(
        keycode, down, consumed, dfu_jni_input_event_sequence(event));
    return 1;
}

static int dfu_input_fn_dispatch(void *opaque, dfu_fn_service_action action)
{
    int companion = dfu_fn_service_dispatch_button(&dfu_input_fn_service);

    (void)opaque;
    switch (action) {
    case DFU_FN_SERVICE_ACTION_OSD_TOGGLE:
        dfu_input_release_fn_companion(companion);
        dfu_performance_osd_toggle(&dfu_input_performance);
        dfu_perf_observatory_set_dashboard_visible(
            dfu_performance_osd_is_visible(&dfu_input_performance));
        dfu_input_diag("fn=1 combo=X action=performance-osd-toggle");
        return 1;
    case DFU_FN_SERVICE_ACTION_OSD_NEXT:
        dfu_input_release_fn_companion(companion);
        dfu_performance_osd_next_page(&dfu_input_performance);
        dfu_input_diag("fn=1 combo=R1 action=performance-osd-next-page");
        return 1;
    case DFU_FN_SERVICE_ACTION_OSD_PREVIOUS:
        dfu_input_release_fn_companion(companion);
        dfu_performance_osd_previous_page(&dfu_input_performance);
        dfu_input_diag("fn=1 combo=L1 action=performance-osd-previous-page");
        return 1;
    case DFU_FN_SERVICE_ACTION_OSD_FREEZE:
        dfu_input_release_fn_companion(companion);
        dfu_performance_osd_toggle_freeze(&dfu_input_performance);
        dfu_input_diag("fn=1 combo=START action=performance-osd-freeze");
        return 1;
    case DFU_FN_SERVICE_ACTION_OPTIMIZATION_MANAGER:
        /* FN first, then Select.  Declining returns 0 so the edge continues
         * into the ordinary route (for example the OSK, or Rest). */
        if (dfu_input_optimization_manager_open &&
            dfu_input_optimization_manager_open()) {
            dfu_input_diag("fn=1 combo=SELECT action=optimization-manager");
            return 1;
        }
        dfu_input_diag(
            "fn=1 combo=SELECT action=optimization-manager-unavailable");
        return 0;
    case DFU_FN_SERVICE_ACTION_CONSOLE_TOGGLE:
        {
            int console_state = dfu_input_osk
                                    ? dfu_osk_get_console_open_state(
                                          dfu_input_osk)
                                    : -1;
            char detail[192];

            /* The companion is dispatched on FN-down while it is already
             * held, so it may have reached the guest as a DOWN that the FN
             * layer will swallow on release.  Reconcile it before the console
             * transition, like every other service action does. */
            dfu_input_release_fn_companion(companion);
            /* ConsoleController owns the actual transition.  Opening uses
             * its configured BackQuote route.  Once the live ConsoleUI says
             * it is open, invoke the same ConsoleUI.ToggleConsole(false)
             * boundary that its Back-button path reaches.  This keeps the
             * close transition in the owner frame, including pause/raycast
             * restoration, and avoids an injected edge that can be coalesced
             * before ConsoleController observes GetBackButtonDown(). */
            if (console_state == 1 && dfu_input_osk) {
                int closed = dfu_osk_close_console(dfu_input_osk);

                if (closed && dfu_osk_is_visible(dfu_input_osk))
                    dfu_osk_force_close(dfu_input_osk);
                if (console_route_diag_count < 32u) {
                    ++console_route_diag_count;
                    fprintf(stderr,
                            "DFU_SVC_CONSOLE button=%d state=%d owner_close=%d\n",
                            companion, console_state, closed);
                }
                (void)snprintf(
                    detail, sizeof(detail),
                    "fn=1 combo=Y action=owner-console-toggle "
                    "console_state=%d route=%s",
                    console_state,
                    closed ? "owner-console-close-toggle"
                           : "owner-console-close-fallback-backquote");
                dfu_input_diag(detail);
                if (closed)
                    return 1;
                /* The owner refused the close: fall through to the same
                 * BackQuote toggle that opens the console, instead of
                 * leaving the player inside it. */
            } else {
                if (console_route_diag_count < 32u) {
                    ++console_route_diag_count;
                    fprintf(stderr,
                            "DFU_SVC_CONSOLE button=%d state=%d backquote=1\n",
                            companion, console_state);
                }
                (void)snprintf(
                    detail, sizeof(detail),
                    "fn=1 combo=Y action=owner-console-toggle console_state=%d "
                    "route=%s keycode=68",
                    console_state,
                    console_state == 0 ? "owner-console-open-backquote"
                                       : "owner-console-state-unknown-backquote");
                dfu_input_diag(detail);
            }
            dfu_input_inject_key_code(68, 0, 0x01000611, 1, 1);
            dfu_input_inject_key_code(68, 0, 0x01000611, 1, 0);
        }
        return 1;
    case DFU_FN_SERVICE_ACTION_CONSOLE_HISTORY_PREVIOUS:
    case DFU_FN_SERVICE_ACTION_CONSOLE_HISTORY_NEXT:
        {
            int console_state = dfu_input_osk
                                    ? dfu_osk_get_console_open_state(
                                          dfu_input_osk)
                                    : -1;
            int keycode;
            int owner_invoked;
            char detail[192];

            /* Outside an open console the D-pad edge stays ordinary gameplay
             * input; only the open console turns FN+Up/Down into history. */
            if (console_state != 1)
            {
                if (dfu_fn_history_diag_count < 16u)
                {
                    ++dfu_fn_history_diag_count;
                    fprintf(stderr,
                            "DFU_FN_HISTORY action=%s console=%d result=pass-through\n",
                            action == DFU_FN_SERVICE_ACTION_CONSOLE_HISTORY_PREVIOUS
                                ? "UP"
                                : "DOWN",
                            console_state);
                }
                return 0;
            }
            keycode = action == DFU_FN_SERVICE_ACTION_CONSOLE_HISTORY_PREVIOUS
                          ? 19
                          : 20;
            dfu_input_release_fn_companion(companion);
            owner_invoked = dfu_input_osk &&
                dfu_osk_console_history(
                    dfu_input_osk,
                    action == DFU_FN_SERVICE_ACTION_CONSOLE_HISTORY_PREVIOUS);
            if (!owner_invoked) {
                dfu_input_inject_key_code(keycode, 0, 0x01000611, 1, 1);
                dfu_input_inject_key_code(keycode, 0, 0x01000611, 1, 0);
            }
            if (dfu_fn_history_diag_count < 16u)
            {
                ++dfu_fn_history_diag_count;
                fprintf(stderr,
                        "DFU_FN_HISTORY action=%s console=%d result=%s keycode=%d\n",
                        action == DFU_FN_SERVICE_ACTION_CONSOLE_HISTORY_PREVIOUS
                            ? "UP"
                            : "DOWN",
                        console_state,
                        owner_invoked ? "owner-invoked" : "injected",
                        keycode);
            }
            (void)snprintf(detail, sizeof(detail),
                           "fn=1 combo=%s action=console-history "
                           "console_state=%d route=%s keycode=%d",
                           action == DFU_FN_SERVICE_ACTION_CONSOLE_HISTORY_PREVIOUS
                               ? "UP"
                               : "DOWN",
                           console_state,
                           owner_invoked ? "owner-method" : "key-injection",
                           keycode);
            dfu_input_diag(detail);
            return 1;
        }
    case DFU_FN_SERVICE_ACTION_NONE:
    default:
        return 1;
    }
}

/* With L2 held and the performance OSD on screen, the right stick pages the
 * OSD exactly like FN+L1/R1.  It is a latch, not a repeat: the stick has to
 * come back near center before the next page. */
static int dfu_input_osd_stick_latch;

/* L2 and R2 arrive as trigger axes on the controller path, not as buttons.
 * Latch them with a little hysteresis so a resting trigger cannot chatter. */
static int dfu_input_trigger_latch[2];

static int dfu_input_trigger_down(unsigned index, float normalized)
{
    if (index >= sizeof(dfu_input_trigger_latch) /
                     sizeof(dfu_input_trigger_latch[0]))
        return 0;
    if (dfu_input_trigger_latch[index]) {
        if (normalized < 0.35f)
            dfu_input_trigger_latch[index] = 0;
    } else if (normalized > 0.5f) {
        dfu_input_trigger_latch[index] = 1;
    }
    return dfu_input_trigger_latch[index];
}

/* Feeds the L2 service chords.  Only the controller path reports the triggers
 * as axes; a raw joystick reports them as buttons 6 and 7, which already reach
 * the service through dfu_fn_service_handle_button(). */
static void dfu_input_service_trigger_axis(unsigned axis, float normalized)
{
    static int diag_state[2] = {-1, -1};
    static unsigned diag_count;
    unsigned index;
    int down;

    if (!sdl_input_controller)
        return;
    if (axis == DFU_EXIT_GESTURE_AXIS_L2) {
        index = 0;
        down = dfu_input_trigger_down(0, normalized);
        (void)dfu_fn_service_handle_l2(&dfu_input_fn_service, down);
    } else if (axis == 5u) {
        index = 1;
        down = dfu_input_trigger_down(1, normalized);
        (void)dfu_fn_service_handle_button(
            &dfu_input_fn_service, DFU_FN_SERVICE_BUTTON_R2, down);
    } else {
        return;
    }
    if (down != diag_state[index] && diag_count < 32u) {
        ++diag_count;
        diag_state[index] = down;
        fprintf(stderr, "DFU_SVC_TRIGGER axis=%u down=%d value=%.3f\n",
                axis, down, (double)normalized);
    }
}

static void dfu_input_osd_stick_page(unsigned axis, float normalized)
{
    int direction;

    if (axis != 2u)
        return;
    if (!dfu_performance_osd_is_visible(&dfu_input_performance) ||
        !dfu_fn_service_l2_down(&dfu_input_fn_service)) {
        dfu_input_osd_stick_latch = 0;
        return;
    }
    direction = normalized > 0.6f ? 1 : (normalized < -0.6f ? -1 : 0);
    if (direction == 0) {
        dfu_input_osd_stick_latch = 0;
        return;
    }
    if (direction == dfu_input_osd_stick_latch)
        return;
    dfu_input_osd_stick_latch = direction;
    (void)dfu_input_fn_dispatch(NULL,
                                direction > 0
                                    ? DFU_FN_SERVICE_ACTION_OSD_NEXT
                                    : DFU_FN_SERVICE_ACTION_OSD_PREVIOUS);
}

static int dfu_input_fn_companion(int button, int down)
{
    return dfu_fn_service_handle_button(&dfu_input_fn_service, button, down);
}

/* Console history is an owner-level service, not a Unity key binding.  D-pad
 * Up/Down with FN held and L1/R1 inside an open console both route here; the
 * helper only claims an edge when the live console is open, so ordinary
 * gameplay L1/R1 and D-pad input stays untouched. */
static int dfu_input_console_history_edge(int button, int down)
{
    unsigned bit;
    dfu_fn_service_action action;

    switch (button) {
    case DFU_INPUT_BUTTON_UP:
        bit = 1u;
        action = DFU_FN_SERVICE_ACTION_CONSOLE_HISTORY_PREVIOUS;
        break;
    case DFU_INPUT_BUTTON_DOWN:
        bit = 2u;
        action = DFU_FN_SERVICE_ACTION_CONSOLE_HISTORY_NEXT;
        break;
    default:
        return 0;
    }
    if (!down) {
        if ((dfu_fn_history_owned_mask & bit) == 0u)
            return 0;
        dfu_fn_history_owned_mask &= ~bit;
        return 1;
    }
    /* The poll path repeats the same DOWN every frame; only a fresh edge may
     * dispatch, and a consumed press stays owned until its release. */
    if ((dfu_fn_history_owned_mask & bit) != 0u)
        return 1;
    if (!dfu_input_fn_dispatch(NULL, action))
        return 0;
    dfu_fn_history_owned_mask |= bit;
    return 1;
}

static int dfu_input_fn_instance_allowed(uint32_t instance)
{
    return (sdl_input_controller || sdl_input_joystick) &&
           (dfu_input_selected_instance() < 0 ||
            (int)instance == dfu_input_selected_instance());
}

static int dfu_input_handle_fn_event(uint32_t type, unsigned ordinal,
                                     uint32_t instance)
{
    int down;

    if ((type != SDL_CONTROLLERBUTTONDOWN &&
         type != SDL_CONTROLLERBUTTONUP && type != SDL_JOYBUTTONDOWN &&
         type != SDL_JOYBUTTONUP) ||
        (type == SDL_CONTROLLERBUTTONDOWN ||
         type == SDL_CONTROLLERBUTTONUP
             ? ordinal != DFU_INPUT_SDL_CONTROLLER_FN
             : ordinal != DFU_INPUT_SDL_RAW_FN) ||
        !dfu_input_fn_instance_allowed(instance))
        return 0;
    down = type == SDL_CONTROLLERBUTTONDOWN || type == SDL_JOYBUTTONDOWN;
#if defined(DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD)
    if (!dfu_input_profile_note_fn(down, dfu_graphics_monotonic_nanos()))
        (void)dfu_fn_service_handle_fn(&dfu_input_fn_service, down);
#else
    (void)dfu_fn_service_handle_fn(&dfu_input_fn_service, down);
#endif
    return 1;
}

static void dfu_input_inject_key(int button, int down)
{
    int keycode;

    if (button < 0 || button >= DFU_INPUT_BUTTON_COUNT)
        return;
    if (button >= DFU_INPUT_BUTTON_UP && button <= DFU_INPUT_BUTTON_RIGHT) {
        int slot = button - DFU_INPUT_BUTTON_UP;

        if (down) {
            keycode = dfu_input_keycode_for_button(button);
            dfu_input_dpad_sent_keycode[slot] = keycode;
        } else {
            keycode = dfu_input_dpad_sent_keycode[slot];
            if (keycode <= 0)
                keycode = dfu_input_keycode_for_button(button);
            dfu_input_dpad_sent_keycode[slot] = 0;
        }
    } else {
        keycode = dfu_input_keycode_for_button(button);
    }
    if (dfu_input_inject_key_code(keycode, button, 0x01000611, 1, down)) {
        if (down)
            dfu_input_guest_buttons_down |= 1u << (unsigned)button;
        else
            dfu_input_guest_buttons_down &= ~(1u << (unsigned)button);
    }
}

/* If the companion was physically pressed before FN was recognized, its
 * ordinary gameplay edge may already have reached the guest.  Reconcile only
 * that companion before dispatching the FN action; the rest of gameplay stays
 * live while the dashboard is visible. */
static void dfu_input_release_fn_companion(int button)
{
    int was_guest_down;

    if (button < 0 || button >= DFU_INPUT_BUTTON_COUNT)
        return;
    was_guest_down = dfu_input_state.buttons[button] != 0;
    if (!was_guest_down)
        return;
    (void)dfu_input_contract_set_button(&dfu_input_state,
                                        (unsigned)button, 0);
    if (!dfu_input_pointer_mode)
        dfu_input_inject_key(button, 0);
    if (button == DFU_INPUT_BUTTON_R1) {
        dfu_input_travel_physical_r1_down = 0;
        dfu_input_travel_pan_key_down = 0;
    }
}

static int16_t dfu_input_raw_axis_from_normalized(float normalized)
{
    if (!isfinite(normalized) || normalized <= -1.0f)
        return INT16_MIN;
    if (normalized >= 1.0f)
        return INT16_MAX;
    if (normalized < 0.0f)
        return (int16_t)lrintf(normalized * 32768.0f);
    return (int16_t)lrintf(normalized * 32767.0f);
}

static void dfu_input_publish_travel_map_cursor_axes(void)
{
    int travel_active =
        dfu_ui_snap_travel_map_zoomed(&dfu_input_ui_snap);

    if (!travel_active && !dfu_input_travel_cursor_owned)
        return;
    for (unsigned axis = 0; axis < 2u; ++axis) {
        int16_t physical = dfu_input_physical_left_axes[axis];
        float right = travel_active
                          ? dfu_ui_snap_travel_map_cursor_axis(
                                &dfu_input_ui_snap, axis + 2u)
                          : 0.0f;
        int16_t effective = physical;

        /* Preserve the exact physical left-stick sample when the right stick
         * is neutral.  This keeps the established cursor route bit-for-bit
         * unchanged outside the scoped right-stick contribution. */
        if (right != 0.0f) {
            float combined = dfu_input_contract_axis(physical, 0) + right;

            if (combined < -1.0f)
                combined = -1.0f;
            else if (combined > 1.0f)
                combined = 1.0f;
            effective = dfu_input_raw_axis_from_normalized(combined);
        }
        dfu_input_raw_axes[axis] = effective;
        (void)dfu_input_contract_set_axis(&dfu_input_state, axis, effective,
                                          0);
    }
    dfu_input_travel_cursor_owned = travel_active;
}

static void dfu_input_sync_travel_map_modifier(void)
{
    int travel_active =
        dfu_ui_snap_travel_map_zoomed(&dfu_input_ui_snap);
    int pan_requested = travel_active &&
                        dfu_ui_snap_travel_map_pan_requested(
                            &dfu_input_ui_snap);
    int desired;

    /* Outside Travel Map there is no synthetic state to repair.  Physical R1
     * remains on its ordinary key path. */
    if (!travel_active && !dfu_input_travel_pan_key_down)
        return;
    desired = dfu_input_travel_physical_r1_down || pan_requested;
    if (desired != dfu_input_travel_pan_key_down) {
        dfu_input_inject_key(DFU_INPUT_BUTTON_R1, desired);
        dfu_input_travel_pan_key_down = desired;
    }
}

static void dfu_input_sync_travel_map_state(void)
{
    dfu_input_publish_travel_map_cursor_axes();
    dfu_input_sync_travel_map_modifier();
}

static void dfu_input_update_event_geometry(void)
{
    int width;
    int height;

    if (!sdl_get_window_size_pointer || !sdl_window)
        return;
    width = 0;
    height = 0;
    sdl_get_window_size_pointer(sdl_window, &width, &height);
    if (width <= 0 || height <= 0 || width > 16384 || height > 16384)
        return;
    sdl_window_width = width;
    sdl_window_height = height;
}

static void dfu_input_refresh_live_viewport(void)
{
    static gl_get_integerv_fn get_integerv;
    static int cached_drawable_width = -1;
    static int cached_drawable_height = -1;
    int viewport[4];

    if (!get_integerv)
        get_integerv = (gl_get_integerv_fn)lookup_handle(
            gles_handle, "glGetIntegerv");
    if (!get_integerv)
        return;

    /* Steady state: the drawable has not changed since the last query, so the
     * cached viewport is still authoritative. This used to resolve the symbol
     * and query GL state on every frame. */
    if (dfu_input_live_viewport_valid &&
        cached_drawable_width == sdl_drawable_width &&
        cached_drawable_height == sdl_drawable_height)
        return;

    memset(viewport, 0, sizeof(viewport));
    get_integerv(DFU_GL_VIEWPORT, viewport);
    if (viewport[2] <= 0 || viewport[3] <= 0 || viewport[2] > 16384 ||
        viewport[3] > 16384)
        return;
    memcpy(dfu_input_live_viewport, viewport, sizeof(viewport));
    dfu_input_live_viewport_valid = 1;
    cached_drawable_width = sdl_drawable_width;
    cached_drawable_height = sdl_drawable_height;
}

static int dfu_input_pointer_diagnostics_enabled(void)
{
    if (dfu_input_pointer_contract_diag < 0)
        dfu_input_pointer_contract_diag =
            getenv("DFU_POINTER_DIAGNOSTICS") &&
            strcmp(getenv("DFU_POINTER_DIAGNOSTICS"), "1") == 0;
    return dfu_input_pointer_contract_diag && dfu_diag_is_active();
}

static void dfu_input_emit_pointer_activation_diag(const char *event,
                                                   float injected_x,
                                                   float injected_y,
                                                   const char *result)
{
    char detail[640];
    int coordinates_match;
    int viewport[4] = { -1, -1, -1, -1 };

    if (!event || !result || !dfu_input_pointer_diagnostics_enabled() ||
        !dfu_input_activation_geometry.valid ||
        dfu_input_pointer_activation_diag_count >= 8u)
        return;
    if (dfu_input_live_viewport_valid)
        memcpy(viewport, dfu_input_live_viewport, sizeof(viewport));
    coordinates_match =
        fabsf(injected_x - dfu_input_activation_geometry.injected_click_x) <
            0.01f &&
        fabsf(injected_y - dfu_input_activation_geometry.injected_click_y) <
            0.01f;
    (void)snprintf(
        detail, sizeof(detail),
        "EVENT=%s RESULT=%s VISIBLE_CURSOR_X=%.3f "
        "VISIBLE_CURSOR_Y=%.3f INJECTED_CLICK_X=%.3f "
        "INJECTED_CLICK_Y=%.3f UNITY_SURFACE_W=%d UNITY_SURFACE_H=%d "
        "SDL_WINDOW_W=%d SDL_WINDOW_H=%d SDL_DRAWABLE_W=%d "
        "SDL_DRAWABLE_H=%d VIEWPORT=%d,%d,%d,%d TRANSFORM=%s "
        "COORDINATES_MATCH=%d HOTSPOT=none",
        event, result, (double)dfu_input_activation_geometry.visible_cursor_x,
        (double)dfu_input_activation_geometry.visible_cursor_y,
        (double)injected_x, (double)injected_y,
        dfu_input_activation_geometry.unity_surface_width,
        dfu_input_activation_geometry.unity_surface_height,
        dfu_input_activation_geometry.sdl_window_width,
        dfu_input_activation_geometry.sdl_window_height,
        dfu_input_activation_geometry.sdl_drawable_width,
        dfu_input_activation_geometry.sdl_drawable_height, viewport[0],
        viewport[1], viewport[2], viewport[3],
        dfu_input_activation_geometry.transform
            ? dfu_input_activation_geometry.transform
            : "unknown",
        coordinates_match);
    ++dfu_input_pointer_activation_diag_count;
    dfu_diag_emit("pointer-activation", detail);
}

static int dfu_input_inject_pointer_at(int action, int button_state,
                                       float x, float y)
{
    void *event;
    int consumed;

    /* A release that closes a click must still reach Unity after the OSK
     * becomes visible.  Movement/new presses remain modal-suppressed. */
    if (dfu_input_osk && dfu_osk_is_visible(dfu_input_osk) && action != 1)
        return 0;
    dfu_input_resolve_injector();
    if (!dfu_input_inject) {
        if (action == 0 && dfu_input_osk)
            dfu_osk_note_cursor_dispatch(dfu_input_osk, action, 0);
        if (action == 0 || action == 1)
            dfu_input_emit_pointer_activation_diag(
                action == 0 ? "down" : "up", x, y,
                "injector-unavailable");
        return 0;
    }
    event = dfu_jni_input_pointer_event(action, x, y, button_state);
    if (!event) {
        if (action == 0 && dfu_input_osk)
            dfu_osk_note_cursor_dispatch(dfu_input_osk, action, 0);
        if (action == 0 || action == 1)
            dfu_input_emit_pointer_activation_diag(
                action == 0 ? "down" : "up", x, y, "event-unavailable");
        return 0;
    }
    consumed = ((int (*)(void *, void *, void *, int))dfu_input_inject)(
        dfu_input_env, dfu_input_player, event, 0);
    if (action == 0 && dfu_input_osk)
        dfu_osk_note_cursor_dispatch(dfu_input_osk, action, 1);
    if (action == 0 || action == 1)
        dfu_input_emit_pointer_activation_diag(
            action == 0 ? "down" : "up", x, y,
            consumed ? "injected-consumed" : "injected-unconsumed");
    if (dfu_diag_is_active() && dfu_input_diag_count < 64u) {
        char detail[160];
        const char *action_name = action == 0 ? "down" :
                                  action == 1 ? "up" : "move";
        (void)snprintf(detail, sizeof(detail),
                       "pointer=mouse action=%s x=%.1f y=%.1f buttons=%d "
                       "consumed=%d",
                       action_name, (double)x, (double)y, button_state,
                       consumed);
        dfu_input_diag(detail);
    }
    if (dfu_input_pointer_contract_diag < 0)
        dfu_input_pointer_contract_diag =
            getenv("DFU_POINTER_DIAGNOSTICS") &&
            strcmp(getenv("DFU_POINTER_DIAGNOSTICS"), "1") == 0;
    if (dfu_input_pointer_contract_diag && dfu_input_diag_count < 64u &&
        (dfu_diag_is_active() || dfu_phase26_mapping_armed())) {
        dfu_pointer_ui_mapping mapping;
        int width = dfu_input_pointer.width;
        int height = dfu_input_pointer.height;
        char detail[256];

        if (dfu_pointer_map_to_ui(
                x, y, width, height,
                width, height, 320, 200, &mapping)) {
            (void)snprintf(
                detail, sizeof(detail),
                "pointer-contract=raw=%.1f,%.1f root-top-left=%.1f,%.1f "
                "panel=%.1f,%.1f scale=%.3f origin=%.1f,%.1f "
                "in-root=%d in-panel=%d",
                (double)x, (double)y,
                (double)mapping.root_x, (double)mapping.root_y,
                (double)mapping.panel_x, (double)mapping.panel_y,
                (double)mapping.panel_scale,
                (double)mapping.panel_origin_x,
                (double)mapping.panel_origin_y, mapping.in_root,
                mapping.in_panel);
            dfu_input_diag(detail);
            dfu_phase26_mapping_emit(detail);
        }
    }
    return 1;
}

/* The resolution the guest is rendering at.  The guest declares it on its own
 * window before drawing that size, and the window is created with the same
 * launcher value, so the live window is authoritative from the first frame.
 * The exported settings file remains the fallback for calls that run before
 * the guest has a window; reading it avoids calling into Unity from the input
 * path, which is not safe while the runtime is still starting. */
static int dfu_input_guest_size(int *width, int *height)
{
    static time_t cached_mtime;
    static int cached_width;
    static int cached_height;
    static int cache_valid;
    const char *path = getenv("DFU_GUEST_SETTINGS");
    struct stat info;
    FILE *file;
    char line[256];
    int parsed_width = 0;
    int parsed_height = 0;

    if (!width || !height)
        return 0;
    if (dfu_android_guest_surface_size(width, height))
        return 1;
    if (!path || !*path)
        return 0;
    if (stat(path, &info) != 0)
        return 0;
    if (!cache_valid || cached_mtime != info.st_mtime) {
        file = fopen(path, "r");
        if (!file)
            return 0;
        while (fgets(line, sizeof(line), file)) {
            char *value = strchr(line, '=');
            char *name = line;
            long parsed;

            if (!value)
                continue;
            *value++ = '\0';
            while (*name == ' ' || *name == '\t')
                ++name;
            parsed = strtol(value, NULL, 10);
            if (parsed < 320 || parsed > 8192)
                continue;
            if (strncmp(name, "ResolutionWidth", 15) == 0)
                parsed_width = (int)parsed;
            else if (strncmp(name, "ResolutionHeight", 16) == 0)
                parsed_height = (int)parsed;
        }
        fclose(file);
        cached_width = parsed_width;
        cached_height = parsed_height;
        cached_mtime = info.st_mtime;
        cache_valid = 1;
        if (cached_width > 0 && cached_height > 0)
            fprintf(stderr, "[SURFACE] settings=%dx%d\n", cached_width,
                    cached_height);
    }
    if (cached_width <= 0 || cached_height <= 0)
        return 0;
    *width = cached_width;
    *height = cached_height;
    return 1;
}

static int dfu_input_inject_pointer(int action, int button_state)
{
    float x = dfu_input_pointer.x;
    float y = dfu_input_pointer.y;
    int guest_width = 0;
    int guest_height = 0;

    /* The visible cursor lives in window pixels, but the game thinks in its own
     * configured resolution.  While the two differ, a click sent in window
     * pixels lands somewhere else: the item under the cursor never activates
     * and the game snaps its cursor to the wrong point.  At the panel's own
     * resolution both are equal and nothing is rescaled. */
    if (dfu_input_guest_size(&guest_width, &guest_height) &&
        guest_width > 0 && guest_height > 0 &&
        dfu_input_pointer.width > 0 && dfu_input_pointer.height > 0 &&
        (guest_width != dfu_input_pointer.width ||
         guest_height != dfu_input_pointer.height)) {
        x *= (float)guest_width / (float)dfu_input_pointer.width;
        y *= (float)guest_height / (float)dfu_input_pointer.height;
    }
    return dfu_input_inject_pointer_at(action, button_state, x, y);
}

static int dfu_input_dispatch_ui_pointer(void *opaque, int action,
                                         int button_state, float x, float y)
{
    int guest_width = 0;
    int guest_height = 0;
    int source_width = dfu_input_pointer.width > 0 ? dfu_input_pointer.width
                                                   : sdl_window_width;
    int source_height = dfu_input_pointer.height > 0
                            ? dfu_input_pointer.height
                            : sdl_window_height;

    (void)opaque;
    /* The owner hands activation coordinates in window pixels after mapping its
     * own cursor, while the guest reads MotionEvent in its render resolution.
     * Scale exactly like the motion path, otherwise a press lands 640/480 of the
     * way for every non-native resolution.  The pointer geometry is only
     * initialised in pointer mode, so fall back to the live window size. */
    if (dfu_input_guest_size(&guest_width, &guest_height) &&
        guest_width > 0 && guest_height > 0 && source_width > 0 &&
        source_height > 0 &&
        (guest_width != source_width || guest_height != source_height)) {
        x *= (float)guest_width / (float)source_width;
        y *= (float)guest_height / (float)source_height;
    }
    return dfu_input_inject_pointer_at(action, button_state, x, y);
}

static int dfu_input_pointer_activation_context(float *x, float *y)
{
    dfu_osk_ui_pointer_contract owner_cursor;

    if (!x || !y)
        return 0;
    memset(&dfu_input_activation_geometry, 0,
           sizeof(dfu_input_activation_geometry));
    dfu_input_update_event_geometry();
    dfu_input_refresh_live_viewport();
    if (dfu_input_pointer_mode) {
        *x = dfu_input_pointer.x;
        *y = dfu_input_pointer.y;
        dfu_input_activation_geometry.visible_cursor_x = *x;
        dfu_input_activation_geometry.visible_cursor_y = *y;
        dfu_input_activation_geometry.injected_click_x = *x;
        dfu_input_activation_geometry.injected_click_y = *y;
        dfu_input_activation_geometry.unity_surface_width =
            sdl_window_width > 0 ? sdl_window_width : dfu_input_pointer.width;
        dfu_input_activation_geometry.unity_surface_height =
            sdl_window_height > 0 ? sdl_window_height : dfu_input_pointer.height;
        dfu_input_activation_geometry.sdl_window_width = sdl_window_width;
        dfu_input_activation_geometry.sdl_window_height = sdl_window_height;
        dfu_input_activation_geometry.sdl_drawable_width =
            sdl_drawable_width;
        dfu_input_activation_geometry.sdl_drawable_height =
            sdl_drawable_height;
        dfu_input_activation_geometry.transform = "SDL_WINDOW_TOP_LEFT_DIRECT";
        dfu_input_activation_geometry.valid =
            dfu_input_activation_geometry.unity_surface_width > 0 &&
            dfu_input_activation_geometry.unity_surface_height > 0;
        return 1;
    }
#if defined(DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME)
    if (dfu_input_optimization_manager_owns_interface)
        return 0;
#endif
    if (!dfu_input_osk)
        return 0;
    if (!dfu_osk_get_ui_pointer_contract(dfu_input_osk, &owner_cursor) ||
        sdl_window_width <= 0 || sdl_window_height <= 0 ||
        !dfu_pointer_map_controller_cursor_to_event(
            owner_cursor.x, owner_cursor.y, owner_cursor.surface_width,
            owner_cursor.surface_height, sdl_window_width, sdl_window_height,
            x, y)) {
        /* The owner contract gates on managed UsingController, which
         * flips off for a frame after synthetic-mouse jumps; the snap
         * live cursor (last verified write) is the fallback source so
         * the press still clicks where the cursor visibly is. */
        float live_x;
        float live_y;
        int surface_width;
        int surface_height;

        if (sdl_window_width <= 0 || sdl_window_height <= 0 ||
            !dfu_ui_snap_get_live_cursor(&dfu_input_ui_snap, &live_x,
                                         &live_y, &surface_width,
                                         &surface_height) ||
            !dfu_pointer_map_controller_cursor_to_event(
                live_x, live_y, surface_width, surface_height,
                sdl_window_width, sdl_window_height, x, y))
            return 0;
        dfu_input_activation_geometry.visible_cursor_x = live_x;
        dfu_input_activation_geometry.visible_cursor_y = live_y;
        dfu_input_activation_geometry.injected_click_x = *x;
        dfu_input_activation_geometry.injected_click_y = *y;
        dfu_input_activation_geometry.unity_surface_width = surface_width;
        dfu_input_activation_geometry.unity_surface_height = surface_height;
        dfu_input_activation_geometry.sdl_window_width = sdl_window_width;
        dfu_input_activation_geometry.sdl_window_height = sdl_window_height;
        dfu_input_activation_geometry.sdl_drawable_width =
            sdl_drawable_width;
        dfu_input_activation_geometry.sdl_drawable_height =
            sdl_drawable_height;
        dfu_input_activation_geometry.transform =
            "SNAP_LIVE_CURSOR_FALLBACK";
        dfu_input_activation_geometry.valid = 1;
        return 1;
    }
    dfu_input_activation_geometry.visible_cursor_x = owner_cursor.x;
    dfu_input_activation_geometry.visible_cursor_y = owner_cursor.y;
    dfu_input_activation_geometry.injected_click_x = *x;
    dfu_input_activation_geometry.injected_click_y = *y;
    dfu_input_activation_geometry.unity_surface_width =
        owner_cursor.surface_width;
    dfu_input_activation_geometry.unity_surface_height =
        owner_cursor.surface_height;
    dfu_input_activation_geometry.sdl_window_width = sdl_window_width;
    dfu_input_activation_geometry.sdl_window_height = sdl_window_height;
    dfu_input_activation_geometry.sdl_drawable_width = sdl_drawable_width;
    dfu_input_activation_geometry.sdl_drawable_height = sdl_drawable_height;
    dfu_input_activation_geometry.transform =
        "UNITY_BOTTOM_LEFT_TO_MOTION_TOP_LEFT_SCALE_Y_INVERT";
    dfu_input_activation_geometry.valid = 1;
    return 1;
}

#if defined(DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME)
static int dfu_controller_settings_pointer_position(float *x, float *y)
{
    float event_x;
    float event_y;

    if (!x || !y || !dfu_input_pointer_activation_context(&event_x,
                                                          &event_y))
        return 0;
    if (sdl_window_width > 0 && sdl_window_height > 0 &&
        sdl_drawable_width > 0 && sdl_drawable_height > 0) {
        *x = event_x * (float)sdl_drawable_width / (float)sdl_window_width;
        *y = event_y * (float)sdl_drawable_height / (float)sdl_window_height;
    } else {
        *x = event_x;
        *y = event_y;
    }
    return isfinite(*x) && isfinite(*y);
}

static int dfu_input_controller_settings_apply(
    void *opaque, const dfu_controller_profile *profile)
{
    dfu_controller_profile default_profile;

    (void)opaque;
    if (!profile)
        return 0;
    dfu_controller_profile_input_reset(&dfu_input_profile_input);
    dfu_input_controller_profile = *profile;
    dfu_controller_profile_default(&default_profile);
    dfu_input_profile_active = !dfu_controller_profile_bindings_equal(
        &dfu_input_controller_profile, &default_profile);
    dfu_controller_profile_input_init(
        &dfu_input_profile_input, &dfu_input_controller_profile,
        dfu_input_profile_action_dispatch, NULL);
    return 1;
}

static void dfu_controller_settings_open_name_osk(void)
{
    const char *initial = "";

    if (!dfu_input_osk || !dfu_controller_settings_is_open(
                               &dfu_input_controller_settings))
        return;
    if (dfu_input_controller_settings.name_request ==
        DFU_CONTROLLER_SETTINGS_NAME_RENAME)
        initial = dfu_input_controller_settings.pending.name;
    if (dfu_osk_open_native_text(
            dfu_input_osk, initial, DFU_CONTROLLER_PROFILE_NAME_MAX,
            dfu_input_controller_settings_osk_held_mask()) != 0)
        (void)dfu_controller_settings_complete_name(
            &dfu_input_controller_settings, NULL, 0);
}

static void dfu_controller_settings_execute_target(
    dfu_controller_settings_target target, size_t argument, uint64_t now_ns)
{
    dfu_controller_settings *settings = &dfu_input_controller_settings;
    int result = 0;

    switch (target) {
    case DFU_CONTROLLER_SETTINGS_TARGET_PROFILE_PREVIOUS:
        (void)dfu_controller_settings_command_run(
            settings, DFU_CONTROLLER_SETTINGS_PROFILE_PREVIOUS, 0u, now_ns);
        break;
    case DFU_CONTROLLER_SETTINGS_TARGET_PROFILE_NEXT:
        (void)dfu_controller_settings_command_run(
            settings, DFU_CONTROLLER_SETTINGS_PROFILE_NEXT, 0u, now_ns);
        break;
    case DFU_CONTROLLER_SETTINGS_TARGET_CREATE:
        result = dfu_controller_settings_command_run(
            settings, DFU_CONTROLLER_SETTINGS_CREATE, 0u, now_ns);
        if (result == 1)
            dfu_controller_settings_open_name_osk();
        break;
    case DFU_CONTROLLER_SETTINGS_TARGET_RENAME:
        result = dfu_controller_settings_command_run(
            settings, DFU_CONTROLLER_SETTINGS_RENAME, 0u, now_ns);
        if (result == 1)
            dfu_controller_settings_open_name_osk();
        break;
    case DFU_CONTROLLER_SETTINGS_TARGET_DELETE:
        (void)dfu_controller_settings_command_run(
            settings, DFU_CONTROLLER_SETTINGS_DELETE, 0u, now_ns);
        break;
    case DFU_CONTROLLER_SETTINGS_TARGET_RESTORE_DEFAULTS:
        (void)dfu_controller_settings_command_run(
            settings, DFU_CONTROLLER_SETTINGS_RESTORE_DEFAULTS, 0u, now_ns);
        break;
    case DFU_CONTROLLER_SETTINGS_TARGET_SAVE:
        (void)dfu_controller_settings_save(
            settings, dfu_input_controller_settings_apply, NULL);
        break;
    case DFU_CONTROLLER_SETTINGS_TARGET_BACK:
        (void)dfu_controller_settings_command_run(
            settings, DFU_CONTROLLER_SETTINGS_BACK, 0u, now_ns);
        break;
    case DFU_CONTROLLER_SETTINGS_TARGET_ACTION_ROW:
        (void)dfu_controller_settings_command_run(
            settings, DFU_CONTROLLER_SETTINGS_SELECT_ACTION, argument,
            now_ns);
        break;
    case DFU_CONTROLLER_SETTINGS_TARGET_BINDING_ROW:
        (void)dfu_controller_settings_command_run(
            settings, DFU_CONTROLLER_SETTINGS_SELECT_ACTION, argument,
            now_ns);
        (void)dfu_controller_settings_command_run(
            settings, DFU_CONTROLLER_SETTINGS_BEGIN_CAPTURE, 0u, now_ns);
        break;
    case DFU_CONTROLLER_SETTINGS_TARGET_LIST_UP:
        if (settings->action_scroll > 0u)
            --settings->action_scroll;
        break;
    case DFU_CONTROLLER_SETTINGS_TARGET_LIST_DOWN:
        if (settings->action_scroll + 8u <=
            (size_t)DFU_CONTROLLER_ACTION_TRAVEL_MAP)
            ++settings->action_scroll;
        break;
    case DFU_CONTROLLER_SETTINGS_TARGET_CAPTURE_CONFIRM:
        (void)dfu_controller_settings_command_run(
            settings, DFU_CONTROLLER_SETTINGS_CAPTURE_CONFIRM, 0u, now_ns);
        break;
    case DFU_CONTROLLER_SETTINGS_TARGET_CAPTURE_RETRY:
        (void)dfu_controller_settings_command_run(
            settings, DFU_CONTROLLER_SETTINGS_CAPTURE_RETRY, 0u, now_ns);
        break;
    case DFU_CONTROLLER_SETTINGS_TARGET_CAPTURE_CANCEL:
        (void)dfu_controller_settings_command_run(
            settings, DFU_CONTROLLER_SETTINGS_CAPTURE_CANCEL, 0u, now_ns);
        break;
    case DFU_CONTROLLER_SETTINGS_TARGET_CONFLICT_REPLACE:
        (void)dfu_controller_settings_command_run(
            settings, DFU_CONTROLLER_SETTINGS_CONFLICT_REPLACE, 0u, now_ns);
        break;
    case DFU_CONTROLLER_SETTINGS_TARGET_CONFLICT_KEEP_BOTH:
        (void)dfu_controller_settings_command_run(
            settings, DFU_CONTROLLER_SETTINGS_CONFLICT_KEEP_BOTH, 0u,
            now_ns);
        break;
    case DFU_CONTROLLER_SETTINGS_TARGET_CONFLICT_CANCEL:
        (void)dfu_controller_settings_command_run(
            settings, DFU_CONTROLLER_SETTINGS_CONFLICT_CANCEL, 0u, now_ns);
        break;
    case DFU_CONTROLLER_SETTINGS_TARGET_DISCARD_CONFIRM:
        (void)dfu_controller_settings_command_run(
            settings, DFU_CONTROLLER_SETTINGS_CONFIRM_DISCARD, 0u, now_ns);
        break;
    case DFU_CONTROLLER_SETTINGS_TARGET_DISCARD_CANCEL:
        (void)dfu_controller_settings_command_run(
            settings, DFU_CONTROLLER_SETTINGS_DISCARD_CANCEL, 0u, now_ns);
        break;
    case DFU_CONTROLLER_SETTINGS_TARGET_DELETE_CONFIRM:
        (void)dfu_controller_settings_command_run(
            settings, DFU_CONTROLLER_SETTINGS_CONFIRM_DELETE, 0u, now_ns);
        break;
    case DFU_CONTROLLER_SETTINGS_TARGET_DELETE_CANCEL:
        (void)dfu_controller_settings_command_run(
            settings, DFU_CONTROLLER_SETTINGS_DELETE_CANCEL, 0u, now_ns);
        break;
    case DFU_CONTROLLER_SETTINGS_TARGET_RESERVED_CANCEL:
        settings->view = DFU_CONTROLLER_SETTINGS_MAIN;
        break;
    case DFU_CONTROLLER_SETTINGS_TARGET_CONTROLS:
    case DFU_CONTROLLER_SETTINGS_TARGET_NONE:
    default:
        break;
    }
}

static int dfu_input_controller_settings_osk_button(int button)
{
    switch (button) {
    case DFU_INPUT_BUTTON_A:
        return DFU_OSK_BUTTON_A;
    case DFU_INPUT_BUTTON_B:
        return DFU_OSK_BUTTON_B;
    case DFU_INPUT_BUTTON_X:
        return DFU_OSK_BUTTON_X;
    case DFU_INPUT_BUTTON_Y:
        return DFU_OSK_BUTTON_Y;
    case DFU_INPUT_BUTTON_L1:
        return DFU_OSK_BUTTON_L1;
    case DFU_INPUT_BUTTON_R1:
        return DFU_OSK_BUTTON_R1;
    case DFU_INPUT_BUTTON_BACK:
        return DFU_OSK_BUTTON_BACK;
    case DFU_INPUT_BUTTON_START:
        return DFU_OSK_BUTTON_START;
    case DFU_INPUT_BUTTON_L3:
        return DFU_OSK_BUTTON_L3;
    case DFU_INPUT_BUTTON_R3:
        return DFU_OSK_BUTTON_R3;
    case DFU_INPUT_BUTTON_UP:
        return DFU_OSK_BUTTON_UP;
    case DFU_INPUT_BUTTON_DOWN:
        return DFU_OSK_BUTTON_DOWN;
    case DFU_INPUT_BUTTON_LEFT:
        return DFU_OSK_BUTTON_LEFT;
    case DFU_INPUT_BUTTON_RIGHT:
        return DFU_OSK_BUTTON_RIGHT;
    default:
        return -1;
    }
}

static uint32_t dfu_input_controller_settings_osk_held_mask(void)
{
    static const int physical_buttons[DFU_CONTROLLER_CONTROL_COUNT] = {
        -1, DFU_INPUT_BUTTON_A, DFU_INPUT_BUTTON_B, DFU_INPUT_BUTTON_X,
        DFU_INPUT_BUTTON_Y, DFU_INPUT_BUTTON_L1, DFU_INPUT_BUTTON_R1,
        DFU_INPUT_BUTTON_BACK, DFU_INPUT_BUTTON_START, DFU_INPUT_BUTTON_L3,
        DFU_INPUT_BUTTON_R3, DFU_INPUT_BUTTON_UP, DFU_INPUT_BUTTON_DOWN,
        DFU_INPUT_BUTTON_LEFT, DFU_INPUT_BUTTON_RIGHT,
    };
    uint32_t mask = 0u;

    for (unsigned control = 0; control < DFU_CONTROLLER_CONTROL_COUNT;
         ++control) {
        int osk_button;
        if ((dfu_input_settings_physical_mask &
             (UINT64_C(1) << control)) == 0u ||
            physical_buttons[control] < 0)
            continue;
        osk_button = dfu_input_controller_settings_osk_button(
            physical_buttons[control]);
        if (osk_button >= 0)
            mask |= UINT32_C(1) << (unsigned)osk_button;
    }
    return mask;
}

static int dfu_input_controller_settings_consume_button(int button, int down)
{
    dfu_controller_control control;
    dfu_controller_settings *settings = &dfu_input_controller_settings;
    uint64_t now_ns;
    uint64_t bit;
    int was_down;
    int controls_probe;

    if (dfu_input_settings_opening)
        return 0;
    if (button == DFU_INPUT_BUTTON_COUNT)
        control = DFU_CONTROLLER_CONTROL_FN;
    else
        control = dfu_input_profile_control_for_button(button);
    if ((unsigned)control >= DFU_CONTROLLER_CONTROL_COUNT)
        return 0;
    bit = UINT64_C(1) << (unsigned)control;
    was_down = (dfu_input_settings_physical_mask & bit) != 0u;
    controls_probe = button == DFU_INPUT_BUTTON_A && down && !was_down;
    if (down)
        dfu_input_settings_physical_mask |= bit;
    else
        dfu_input_settings_physical_mask &= ~bit;
    now_ns = dfu_graphics_monotonic_nanos();

    if (dfu_controller_settings_is_open(settings) &&
        (settings->release_fence_mask & bit) == 0u) {
        if (down)
            settings->physical_mask |= bit;
        else
            settings->physical_mask &= ~bit;
    }

    if (dfu_input_osk &&
        dfu_input_osk->target_kind == DFU_OSK_TARGET_NATIVE_TEXT &&
        dfu_osk_is_visible(dfu_input_osk)) {
        int osk_button = dfu_input_controller_settings_osk_button(button);
        if (osk_button >= 0)
            (void)dfu_osk_handle_button(dfu_input_osk, osk_button, down,
                                        now_ns);
        return 1;
    }
    if (settings->release_fence_mask & bit)
        return dfu_controller_settings_note_button(settings, control, down,
                                                   now_ns);
    if (dfu_controller_settings_is_open(settings)) {
        dfu_controller_settings_view before = settings->view;
        int hit_diagnostic_logged = 0;
        (void)dfu_controller_settings_note_button(settings, control, down,
                                                  now_ns);
        if (controls_probe &&
            before != DFU_CONTROLLER_SETTINGS_CAPTURE &&
            settings->view != DFU_CONTROLLER_SETTINGS_CAPTURE) {
            float x;
            float y;
            dfu_controller_settings_layout layout;
            size_t argument = 0u;
            if (dfu_controller_settings_pointer_position(&x, &y) &&
                dfu_controller_settings_layout_compute(
                    settings, sdl_drawable_width, sdl_drawable_height,
                    dfu_input_nonmodal_controls_entry_disabled,
                    &layout) == 0) {
                dfu_controller_settings_target target =
                    dfu_controller_settings_layout_hit_test(&layout, x, y,
                                                            &argument);
                dfu_setup_gate_diag_hit(
                    1, dfu_input_setup_options_active,
                    dfu_input_controller_profile_directory[0] != '\0', 1,
                    (int)target, 0, 1, "controller-settings-modal-hit");
                hit_diagnostic_logged = 1;
                dfu_controller_settings_execute_target(target, argument,
                                                       now_ns);
            }
        }
        if (controls_probe && !hit_diagnostic_logged)
            dfu_setup_gate_diag_hit(
                1, dfu_input_setup_options_active,
                dfu_input_controller_profile_directory[0] != '\0', 0, -1,
                0, 1, "controller-settings-modal-state-machine");
        if (!dfu_controller_settings_is_open(settings))
            dfu_controller_settings_fence_axes();
        return 1;
    }
    if (!dfu_input_setup_options_active) {
        if (controls_probe)
            dfu_setup_gate_diag_hit(
                0, 0, dfu_input_controller_profile_directory[0] != '\0', 0,
                -1, 0, -1, "setup-options-gate-inactive");
        return 0;
    }
    if (controls_probe && !dfu_input_controller_profile_directory[0])
        dfu_setup_gate_diag_hit(0, 1, 0, 0, -1, 0, -1,
                                "profile-directory-unavailable");
    if (controls_probe && dfu_input_controller_profile_directory[0]) {
        float x;
        float y;
        dfu_controller_settings_layout layout;
        size_t argument = 0u;
        int pointer_available =
            dfu_controller_settings_pointer_position(&x, &y);
        int layout_available = 0;
        if (pointer_available)
            layout_available = dfu_controller_settings_layout_compute(
                                   settings, sdl_drawable_width,
                                   sdl_drawable_height,
                                   dfu_input_nonmodal_controls_entry_disabled,
                                   &layout) == 0;
        if (!pointer_available || !layout_available) {
            dfu_setup_gate_diag_hit(
                0, 1, 1, pointer_available, -1, 0, -1,
                pointer_available ? "layout-unavailable"
                                  : "pointer-position-unavailable");
        } else {
            dfu_controller_settings_target target =
                dfu_controller_settings_layout_hit_test(&layout, x, y,
                                                        &argument);
            if (target != DFU_CONTROLLER_SETTINGS_TARGET_CONTROLS) {
                dfu_setup_gate_diag_hit(0, 1, 1, 1, (int)target, 0, -1,
                                        "pointer-target-not-controls");
            } else {
                int open_result;
                dfu_input_settings_opening = 1;
                dfu_fn_service_reset(&dfu_input_fn_service);
    dfu_fn_history_owned_mask = 0u;
    dfu_input_modal_close_button = -1;
                dfu_exit_gesture_reset(&dfu_input_exit_gesture);
                dfu_controller_settings_sample_axes();
                dfu_input_release_active_state();
                dfu_input_settings_opening = 0;
                open_result = dfu_controller_settings_open(
                    settings, dfu_input_controller_profile_directory,
                    &dfu_input_controller_profile,
                    dfu_input_settings_physical_mask);
                dfu_setup_gate_diag_hit(
                    0, 1, 1, 1, (int)target, 1, open_result == 0,
                    open_result == 0 ? "controls-hit-opened-modal"
                                     : "controls-hit-modal-open-failed");
                if (open_result == 0)
                    return 1;
                dfu_input_settings_active_axes = 0u;
            }
        }
    }
    if (down)
        dfu_input_setup_suppress_next_swap = 1;
    return 0;
}

static void dfu_controller_settings_refresh_gate(void)
{
    int active = dfu_setup_wizard_gate_options_active(
        &dfu_input_setup_wizard_gate);

    dfu_input_setup_options_active = active;
    if (dfu_input_optimization_manager_owns_interface !=
        dfu_input_setup_wizard_gate.optimization_manager_owns_interface) {
        dfu_input_optimization_manager_owns_interface =
            dfu_input_setup_wizard_gate.optimization_manager_owns_interface;
        /* The IMGUI manager leaves the setup wizard as TopWindow. Suspend
         * native snap ownership so its D-pad keys reach the managed menu. */
        dfu_ui_snap_set_controller_mode(
            &dfu_input_ui_snap, !dfu_input_pointer_mode &&
                !dfu_input_optimization_manager_owns_interface);
    }
    if (!active &&
        dfu_controller_settings_is_open(&dfu_input_controller_settings)) {
        if (dfu_input_osk &&
            dfu_input_osk->target_kind == DFU_OSK_TARGET_NATIVE_TEXT)
            dfu_osk_force_close(dfu_input_osk);
        dfu_controller_settings_fence_axes();
        dfu_controller_settings_discard(&dfu_input_controller_settings);
    }
}

static void dfu_controller_settings_reset_transport(void)
{
    if (dfu_controller_settings_is_open(&dfu_input_controller_settings))
        dfu_controller_settings_discard(&dfu_input_controller_settings);
    dfu_input_controller_settings.physical_mask = 0u;
    dfu_input_controller_settings.release_fence_mask = 0u;
    dfu_input_settings_physical_mask = 0u;
    dfu_input_settings_active_axes = 0u;
    dfu_input_settings_axis_release_fence = 0u;
}

static void dfu_controller_settings_sample_axes(void)
{
    uint32_t held = 0u;

    if (sdl_input_controller && sdl_game_controller_get_axis_pointer) {
        if (sdl_game_controller_update_pointer)
            sdl_game_controller_update_pointer();
        for (unsigned axis = 0; axis < DFU_INPUT_CONTRACT_AXIS_COUNT; ++axis) {
            int16_t raw = sdl_game_controller_get_axis_pointer(
                sdl_input_controller, (int)axis);
            float normalized =
                dfu_input_contract_axis(raw, axis >= 4u);

            if (normalized != 0.0f)
                held |= UINT32_C(1) << axis;
        }
    } else {
        for (unsigned axis = 0; axis < DFU_INPUT_CONTRACT_AXIS_COUNT; ++axis) {
            float normalized = dfu_input_contract_axis(
                dfu_input_raw_axes[axis], axis >= 4u);

            if (normalized != 0.0f)
                held |= UINT32_C(1) << axis;
        }
    }
    dfu_input_settings_active_axes = held;
}

static void dfu_controller_settings_fence_axes(void)
{
    uint32_t previously_active = dfu_input_settings_active_axes;
    uint32_t axes;

    dfu_controller_settings_sample_axes();
    axes = previously_active | dfu_input_settings_active_axes;

    dfu_input_settings_axis_release_fence |= axes;
    dfu_input_settings_active_axes = 0u;
    for (unsigned axis = 0; axis < DFU_INPUT_CONTRACT_AXIS_COUNT; ++axis) {
        if ((axes & (UINT32_C(1) << axis)) == 0u)
            continue;
        dfu_input_raw_axes[axis] = 0;
        if (axis < 2u)
            dfu_input_physical_left_axes[axis] = 0;
        (void)dfu_input_contract_set_axis(&dfu_input_state, axis, 0,
                                          axis >= 4u);
    }
}

static void dfu_controller_settings_sync_osk(void)
{
    char text[DFU_OSK_PREVIEW_CAPACITY];
    int result;

    if (!dfu_input_osk ||
        !dfu_controller_settings_is_open(&dfu_input_controller_settings))
        return;
    result = dfu_osk_take_native_text_result(dfu_input_osk, text,
                                             sizeof(text));
    if (result != 0)
        (void)dfu_controller_settings_complete_name(
            &dfu_input_controller_settings, text, result > 0);
}
#endif

static int dfu_input_ui_activation_consumed(
    dfu_ui_activation_result result)
{
    return result == DFU_UI_ACTIVATION_POINTER_DOWN ||
           result == DFU_UI_ACTIVATION_POINTER_UP ||
           result == DFU_UI_ACTIVATION_DUPLICATE_DOWN ||
           result == DFU_UI_ACTIVATION_POINTER_DISPATCH_FAILED;
}

static void dfu_input_release_ui_pointer_activation(void)
{
    if (dfu_ui_activation_is_down(&dfu_input_ui_activation)) {
        (void)dfu_ui_activation_handle_a(
            &dfu_input_ui_activation, 0, 0, dfu_input_ui_activation_x,
            dfu_input_ui_activation_y, dfu_input_dispatch_ui_pointer, NULL);
    }
    dfu_input_pointer_button_down = 0;
    dfu_input_ui_activation_x = 0.0f;
    dfu_input_ui_activation_y = 0.0f;
    dfu_ui_activation_init(&dfu_input_ui_activation);
}

static int dfu_input_dispatch_osk_button(int button, int down,
                                         const char *source)
{
    int was_visible;
    int consumed;

    if (!dfu_input_osk)
        return 0;
    was_visible = dfu_osk_is_visible(dfu_input_osk);
    if (was_visible)
        dfu_input_suppress_for_osk();
    consumed = dfu_osk_handle_button(
        dfu_input_osk, button, down, dfu_graphics_monotonic_nanos());
    if (was_visible || consumed)
        dfu_osk_note_transport_event(
            dfu_input_osk, button, down, consumed,
            was_visible && !consumed, source ? source : "SDL_LOGICAL");
    return consumed;
}

/* The exit gesture delays only the two candidate buttons.  Once a candidate
 * is proven to be an ordinary single, this is the same OSK-before-gameplay
 * route used by the physical SDL event path. */
static void dfu_input_dispatch_normal_button(void *opaque, int button,
                                             int down)
{
    (void)opaque;
    if (dfu_input_dispatch_osk_button(button, down, "EXIT_GESTURE"))
        return;
    dfu_input_set_button_direct(button, down);
}

static void dfu_input_exit_request(void *opaque)
{
    (void)opaque;
    dfu_graphics_request_quit();
}

static void dfu_input_route_button(int button, int down, const char *source)
{
    /* A button that closed a modal window must be swallowed until it is
     * physically released. A normal press is long enough for a second event of
     * the same button to arrive after the popup is gone; that extra event used
     * to reach the owner window and close the inventory underneath. */
    if (dfu_input_modal_close_button >= 0) {
        if (button == dfu_input_modal_close_button) {
            if (!down) {
                /* This UP is swallowed here, before dfu_osk_handle_button()
                 * can clear its release fence.  Clear it now, or the next
                 * physical DOWN is consumed as a duplicate of the modal. */
                if (dfu_input_osk)
                    dfu_osk_release_transport_fence(dfu_input_osk, button);
                dfu_input_modal_close_button = -1;
            }
            return;
        }
    }
    dfu_input_reconcile_after_osk();
    /* The exit chord is two ordinary presses.  A visible OSK/console and the
     * FN layer own Start/Select while they are active, so the gesture must not
     * accumulate or complete there. */
    dfu_exit_gesture_set_suppressed(
        &dfu_input_exit_gesture,
        (dfu_input_osk && dfu_osk_is_visible(dfu_input_osk)) ||
            dfu_fn_service_is_down(&dfu_input_fn_service));
    /* L1/R1 are intentionally not consumed here: the OSK model owns them as
     * text cursor left/right, and intercepting them first would hide that from
     * every text field, including the console. Console history lives on
     * FN + D-pad up/down. */
    if ((button == DFU_INPUT_BUTTON_BACK || button == DFU_INPUT_BUTTON_START) &&
        sdl_input_controller && sdl_game_controller_get_axis_pointer) {
        int16_t l2_raw = sdl_game_controller_get_axis_pointer(
            sdl_input_controller, (int)DFU_EXIT_GESTURE_AXIS_L2);
        dfu_exit_gesture_note_l2(
            &dfu_input_exit_gesture,
            dfu_input_contract_axis(l2_raw, 1) > 0.0f,
            dfu_graphics_monotonic_nanos());
    }
    if (dfu_exit_gesture_handle(
            &dfu_input_exit_gesture, button, down,
            dfu_graphics_monotonic_nanos()))
        return;
    if (dfu_input_dispatch_osk_button(button, down, source))
    {
        /* Remember the button that dismissed the OSK so its remaining events
         * stay inside the closed modal transaction. */
        if (down && dfu_input_osk && !dfu_osk_is_visible(dfu_input_osk))
            dfu_input_modal_close_button = button;
        return;
    }
    dfu_input_set_button_direct(button, down);
}

#if defined(DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD)
static void dfu_input_profile_exit_gesture_pulse(void)
{
    uint64_t now_ns = dfu_graphics_monotonic_nanos();
    if (now_ns == 0u)
        now_ns = 1u;
    (void)dfu_exit_gesture_handle(&dfu_input_exit_gesture,
                                  DFU_EXIT_GESTURE_BUTTON_SELECT, 1, now_ns);
    (void)dfu_exit_gesture_handle(&dfu_input_exit_gesture,
                                  DFU_EXIT_GESTURE_BUTTON_START, 1,
                                  now_ns + 1u);
    (void)dfu_exit_gesture_handle(&dfu_input_exit_gesture,
                                  DFU_EXIT_GESTURE_BUTTON_START, 0,
                                  now_ns + 2u);
    (void)dfu_exit_gesture_handle(&dfu_input_exit_gesture,
                                  DFU_EXIT_GESTURE_BUTTON_SELECT, 0,
                                  now_ns + 3u);
}

static void dfu_input_profile_action_dispatch(
    void *opaque, dfu_controller_action action, int down)
{
    static const int game_buttons[] = {
        DFU_INPUT_BUTTON_A, DFU_INPUT_BUTTON_B, DFU_INPUT_BUTTON_X,
        DFU_INPUT_BUTTON_Y, DFU_INPUT_BUTTON_L1, DFU_INPUT_BUTTON_R1,
        DFU_INPUT_BUTTON_BACK, DFU_INPUT_BUTTON_START, DFU_INPUT_BUTTON_L3,
        DFU_INPUT_BUTTON_R3, DFU_INPUT_BUTTON_UP, DFU_INPUT_BUTTON_DOWN,
        DFU_INPUT_BUTTON_LEFT, DFU_INPUT_BUTTON_RIGHT,
    };
    dfu_fn_service_action service_action;

    (void)opaque;
    if ((unsigned)action < sizeof(game_buttons) / sizeof(game_buttons[0])) {
        int button = game_buttons[action];
        if (button == DFU_INPUT_BUTTON_UP || button == DFU_INPUT_BUTTON_DOWN) {
            int fn_held = dfu_input_profile_fn_held();

            if (dfu_fn_profile_diag_count < 32u) {
                ++dfu_fn_profile_diag_count;
                fprintf(stderr,
                        "DFU_FN_PROFILE button=%d down=%d fn_service=%d "
                        "fn_profile=%d\n",
                        button, down,
                        dfu_fn_service_is_down(&dfu_input_fn_service),
                        fn_held);
            }
            /* FN is held as a profile chord modifier, so FN+Up/Down reaches
             * this dispatcher as ordinary D-pad actions.  Claim the press only
             * with FN held; a consumed press also consumes its release. */
            if (down) {
                if (fn_held && dfu_input_console_history_edge(button, 1))
                    return;
            } else if (dfu_input_console_history_edge(button, 0)) {
                return;
            }
        } else if ((button == DFU_INPUT_BUTTON_L1 ||
                    button == DFU_INPUT_BUTTON_R1) &&
                   dfu_input_console_history_edge(button, down)) {
            /* L1/R1 are history shortcuts only while the owner console is
             * open; gameplay keeps its normal AutoRun / Switch Hand roles. */
            return;
        }
        if (action == DFU_CONTROLLER_ACTION_SELECT_ESCAPE) {
            dfu_input_set_button_direct(button, down);
        } else if (action == DFU_CONTROLLER_ACTION_START_REST) {
            /* Bypass the delayed exit gesture while retaining OSK Submit
             * ownership and its closing-release fence. */
            if (!dfu_input_dispatch_osk_button(button, down, "PROFILE"))
                dfu_input_set_button_direct(button, down);
        } else {
            dfu_input_route_button(button, down, "PROFILE");
        }
        return;
    }
    if (!down)
        return;
    switch (action) {
    case DFU_CONTROLLER_ACTION_PERFORMANCE_OSD:
        service_action = DFU_FN_SERVICE_ACTION_OSD_TOGGLE;
        break;
    case DFU_CONTROLLER_ACTION_CONSOLE_OSK:
        service_action = DFU_FN_SERVICE_ACTION_CONSOLE_TOGGLE;
        break;
    case DFU_CONTROLLER_ACTION_OSD_PREVIOUS_PAGE:
        service_action = DFU_FN_SERVICE_ACTION_OSD_PREVIOUS;
        break;
    case DFU_CONTROLLER_ACTION_OSD_NEXT_PAGE:
        service_action = DFU_FN_SERVICE_ACTION_OSD_NEXT;
        break;
    case DFU_CONTROLLER_ACTION_OSD_FREEZE:
        service_action = DFU_FN_SERVICE_ACTION_OSD_FREEZE;
        break;
    case DFU_CONTROLLER_ACTION_SELECT_START_EXIT:
        dfu_input_profile_exit_gesture_pulse();
        return;
    case DFU_CONTROLLER_ACTION_OPTIMIZATION_MANAGER:
        service_action = DFU_FN_SERVICE_ACTION_OPTIMIZATION_MANAGER;
        break;
    default:
        return;
    }
    (void)dfu_input_fn_dispatch(NULL, service_action);
}
#endif

static void dfu_input_set_button(int button, int down)
{
    if (button == DFU_INPUT_BUTTON_UP || button == DFU_INPUT_BUTTON_DOWN) {
        if (dfu_fn_poll_diag_count < 32u) {
            ++dfu_fn_poll_diag_count;
            fprintf(stderr,
                    "DFU_FN_POLL button=%d down=%d fn=%d\n",
                    button, down,
                    dfu_fn_service_is_down(&dfu_input_fn_service));
        }
    }
    if ((button == DFU_INPUT_BUTTON_L2 || button == DFU_INPUT_BUTTON_R3) &&
        dfu_input_fn_companion(button, down))
        return;
    if (dfu_fn_service_is_down(&dfu_input_fn_service) &&
        (button == DFU_INPUT_BUTTON_UP || button == DFU_INPUT_BUTTON_DOWN) &&
        dfu_input_fn_companion(button, down))
        return;
#if defined(DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD)
    if (dfu_input_profile_note_logical_button(button, down))
        return;
#endif
    dfu_input_route_button(button, down, "SDL_GAMECONTROLLER_POLL");
}

static void dfu_input_set_button_direct(int button, int down)
{
    char detail[160];
    dfu_ui_activation_result activation_result = DFU_UI_ACTIVATION_GAMEPLAY;
    float activation_x = 0.0f;
    float activation_y = 0.0f;
    int pointer_context = 0;
    int overlay_dpad_forward = 0;

    if (button < 0 || button >= DFU_INPUT_BUTTON_COUNT)
        return;
    dfu_input_reconcile_after_osk();
    if (dfu_input_fn_companion(button, down))
        return;
#if defined(DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME)
    overlay_dpad_forward = dfu_input_contract_overlay_dpad_forward(
        (unsigned)button, down,
        dfu_input_optimization_manager_owns_interface,
        &dfu_input_manager_dpad_held_mask);
#endif
    if (button == DFU_INPUT_BUTTON_R1)
        dfu_input_travel_physical_r1_down = down != 0;
    /* Console A/B/Start owns these edges only while the live ConsoleUI is
     * open and the native OSK is hidden. This check precedes snap
     * navigation so A targets the authentic InputField rather than a nearby
     * Unity Button, while all other menu/gameplay routes remain unchanged. */
    if (dfu_input_osk &&
        dfu_osk_handle_console_button(dfu_input_osk, button, down)) {
        dfu_ui_snap_note_button_state(&dfu_input_ui_snap, (unsigned)button,
                                      down);
        if (down)
            dfu_ui_snap_cancel_modal(&dfu_input_ui_snap);
        return;
    }
    dfu_ui_snap_note_button_state(&dfu_input_ui_snap, (unsigned)button, down);
    if (dfu_input_osk && dfu_osk_is_visible(dfu_input_osk)) {
        dfu_ui_snap_cancel_modal(&dfu_input_ui_snap);
        return;
    }
    if (dfu_ui_snap_handle_conversation_button(
            &dfu_input_ui_snap, (unsigned)button, down)) {
        dfu_ui_snap_note_button_state(&dfu_input_ui_snap,
                                      (unsigned)button, down);
        return;
    }
    if (dfu_ui_snap_handle_trade_button(
            &dfu_input_ui_snap, (unsigned)button, down)) {
        dfu_ui_snap_note_button_state(&dfu_input_ui_snap,
                                      (unsigned)button, down);
        return;
    }
    if (dfu_ui_snap_handle_inventory_button(
            &dfu_input_ui_snap, (unsigned)button, down)) {
        dfu_ui_snap_note_button_state(&dfu_input_ui_snap,
                                      (unsigned)button, down);
        return;
    }
    /* L1/R1 page the spell book list like D-pad Up/Down.  The exact owner
     * window gate lives in the snap, so every other window keeps the stock
     * shoulder functions. */
    if ((button == DFU_INPUT_BUTTON_L1 || button == DFU_INPUT_BUTTON_R1) &&
        dfu_ui_snap_handle_spellbook_shoulder(
            &dfu_input_ui_snap, button == DFU_INPUT_BUTTON_L1, down)) {
        dfu_ui_snap_note_button_state(&dfu_input_ui_snap,
                                      (unsigned)button, down);
        return;
    }
    if (dfu_ui_snap_handle_automap_button(
            &dfu_input_ui_snap, (unsigned)button, down)) {
        /* A scoped Automap edge must not leave a pre-entry gameplay button
         * level latched in the guest contract, especially when B closes the
         * window and its physical release is consumed by the fence. */
        (void)dfu_input_contract_set_button(&dfu_input_state,
                                            (unsigned)button, 0);
        dfu_ui_snap_note_button_state(&dfu_input_ui_snap,
                                      (unsigned)button, down);
        return;
    }
    if (button == DFU_INPUT_BUTTON_R1 &&
        dfu_ui_snap_travel_map_zoomed(&dfu_input_ui_snap)) {
        (void)dfu_input_contract_set_button(&dfu_input_state,
                                            (unsigned)button, down);
        /* R1 is still the authentic owner semantic.  Only its release is
         * deferred when a right-stick pan is concurrently holding the same
         * lower Shift boundary. */
        dfu_input_sync_travel_map_modifier();
        dfu_ui_snap_note_button_state(&dfu_input_ui_snap,
                                      (unsigned)button, down);
        return;
    }
    if ((button == DFU_INPUT_BUTTON_X || button == DFU_INPUT_BUTTON_START) &&
        dfu_ui_snap_handle_travelmap_button(
            &dfu_input_ui_snap, (unsigned)button, down)) {
        /* X is I'M AT and Start is FIND on the Travel Map; the owned
         * press is consumed whole so Start cannot leak as Escape/back. */
        dfu_ui_snap_note_button_state(&dfu_input_ui_snap,
                                      (unsigned)button, down);
        return;
    }
    if (dfu_ui_snap_consume_modal_button(
            &dfu_input_ui_snap, (unsigned)button, down)) {
        /* A normal snapped Button can open the modal from the authentic
         * pointer-down dispatch.  Fence the source A edge, but still balance
         * that already-issued pointer-down when its physical release arrives. */
        if (!down)
            (void)dfu_input_contract_set_button(&dfu_input_state,
                                                (unsigned)button, 0);
        if (button == DFU_INPUT_BUTTON_A && !down &&
            dfu_ui_activation_is_down(&dfu_input_ui_activation))
            dfu_input_release_ui_pointer_activation();
        return;
    }
    if ((button == DFU_INPUT_BUTTON_A || button == DFU_INPUT_BUTTON_B) &&
        dfu_ui_snap_handle_confirmation_button(
            &dfu_input_ui_snap, button == DFU_INPUT_BUTTON_A, down))
    {
        dfu_ui_snap_note_button_state(&dfu_input_ui_snap,
                                      (unsigned)button, down);
        return;
    }
    if (button == DFU_INPUT_BUTTON_A &&
        dfu_ui_snap_handle_fast_travel_a(&dfu_input_ui_snap, down)) {
        dfu_ui_snap_note_button_state(&dfu_input_ui_snap,
                                      (unsigned)button, down);
        return;
    }
    if (button == DFU_INPUT_BUTTON_A &&
        dfu_ui_snap_handle_a(&dfu_input_ui_snap, down)) {
        dfu_ui_snap_note_button_state(&dfu_input_ui_snap,
                                      (unsigned)button, down);
        return;
    }
    /* A pending synthetic pointer press must be released at its recorded
     * coordinates before the snap moves the pointer with the D-pad.
     * Otherwise the managed Button sees the release at the NEW position and
     * activates the control the D-pad just focused: the bonus-stat +/- rows
     * changed points without an explicit press. */
    if (down && button >= DFU_INPUT_BUTTON_UP &&
        button <= DFU_INPUT_BUTTON_RIGHT &&
        dfu_input_pointer_button_down &&
        dfu_ui_activation_is_down(&dfu_input_ui_activation)) {
        (void)dfu_ui_activation_handle_a(
            &dfu_input_ui_activation, 0, 0, dfu_input_ui_activation_x,
            dfu_input_ui_activation_y, dfu_input_dispatch_ui_pointer, NULL);
        dfu_input_pointer_button_down = 0;
    }
    if (!overlay_dpad_forward &&
        button >= DFU_INPUT_BUTTON_UP && button <= DFU_INPUT_BUTTON_RIGHT &&
        dfu_ui_snap_handle_fast_travel_button(
            &dfu_input_ui_snap,
            (unsigned)(button - DFU_INPUT_BUTTON_UP), down)) {
        dfu_ui_snap_note_button_state(&dfu_input_ui_snap,
                                      (unsigned)button, down);
        return;
    }
    if (!overlay_dpad_forward &&
        button >= DFU_INPUT_BUTTON_UP && button <= DFU_INPUT_BUTTON_RIGHT &&
        dfu_ui_snap_handle_button(
            &dfu_input_ui_snap,
            (dfu_ui_snap_direction)(button - DFU_INPUT_BUTTON_UP), down)) {
        dfu_ui_snap_note_button_state(&dfu_input_ui_snap,
                                      (unsigned)button, down);
        return;
    }
    if (!dfu_input_contract_set_button(&dfu_input_state,
                                      (unsigned)button, down))
        return;
    /* The class questionnaire is a key-only D-pad surface.  Once the
     * controller cursor is armed, the generic A pointer activation would
     * replace JoystickButton0 with a click at a frozen point and the
     * a/b/c confirm would go silent.  Keep the key edge for this window
     * unless the left stick actually owns the pointer. */
    if (button == DFU_INPUT_BUTTON_A && !dfu_input_pointer_mode &&
        dfu_ui_snap_owner_a_is_key(&dfu_input_ui_snap)) {
        dfu_input_inject_key(button, down != 0);
        dfu_ui_snap_note_button_state(&dfu_input_ui_snap,
                                      (unsigned)button, down);
        return;
    }
    if (button == DFU_INPUT_BUTTON_A) {
        if (down) {
            pointer_context = dfu_input_pointer_activation_context(
                &activation_x, &activation_y);
            if (dfu_input_osk)
                dfu_osk_begin_cursor_activation(dfu_input_osk,
                                                pointer_context);
        } else if (dfu_ui_activation_is_down(&dfu_input_ui_activation)) {
            activation_x = dfu_input_ui_activation_x;
            activation_y = dfu_input_ui_activation_y;
        }
        activation_result = dfu_ui_activation_handle_a(
            &dfu_input_ui_activation, pointer_context, down, activation_x,
            activation_y, dfu_input_dispatch_ui_pointer, NULL);
        if (getenv("DFU_SNAP_A_TRACE")) {
            static int snap_a_edge_trace;
            if (snap_a_edge_trace < 80) {
                ++snap_a_edge_trace;
                fprintf(stderr,
                        "[PRV2 SNAP-A] n=%d stage=a-edge down=%d result=%d "
                        "consumed=%d latch=%d pointer_context=%d "
                        "activation=%.1f,%.1f port=%.1f,%.1f "
                        "port_size=%dx%d\n",
                        snap_a_edge_trace, down, (int)activation_result,
                        dfu_input_ui_activation_consumed(activation_result),
                        dfu_ui_activation_is_down(
                            &dfu_input_ui_activation),
                        pointer_context, (double)activation_x,
                        (double)activation_y, (double)dfu_input_pointer.x,
                        (double)dfu_input_pointer.y,
                        dfu_input_pointer.width, dfu_input_pointer.height);
            }
        }
        if (dfu_input_ui_activation_consumed(activation_result)) {
            if (activation_result == DFU_UI_ACTIVATION_POINTER_DOWN) {
                dfu_input_ui_activation_x = activation_x;
                dfu_input_ui_activation_y = activation_y;
                dfu_input_pointer_button_down = 1;
            } else if (activation_result == DFU_UI_ACTIVATION_POINTER_UP ||
                       activation_result ==
                           DFU_UI_ACTIVATION_POINTER_DISPATCH_FAILED) {
                dfu_input_pointer_button_down = 0;
            }
            dfu_ui_snap_note_button_state(&dfu_input_ui_snap,
                                          (unsigned)button, down);
            return;
        }
        /* In gamepad policy mode there is no Unity MotionEvent to consume the
         * A edge.  Once the live ConsoleUI has claimed it, suppress the
         * normal gameplay key injection until managed focus synchronization
         * activates the selected owner control (or invokes its Button.onClick).
         * Pointer mode has already taken the matching branch above. */
        if (down && dfu_input_osk &&
            dfu_osk_console_activation_pending(dfu_input_osk)) {
            dfu_ui_snap_note_button_state(&dfu_input_ui_snap,
                                          (unsigned)button, down);
            return;
        }
    }
    if (dfu_automated_input_requested()) {
        (void)snprintf(detail, sizeof(detail),
                       "sdl-button-state=1 button=%s action=%s "
                       "state_sequence=%" PRIu64,
                       dfu_input_button_name(button), down ? "DOWN" : "UP",
                       dfu_input_state.sequence);
        dfu_input_button_diag(detail);
    }
    if (dfu_phase26_mapping_armed()) {
        (void)snprintf(
            detail, sizeof(detail),
            "sdl-logical-state kind=button logical=%s keycode=%d action=%s "
            "state_sequence=%" PRIu64 " duplicate=no",
            dfu_input_button_name(button), dfu_input_keycode_for_button(button),
            down ? "DOWN" : "UP", dfu_input_state.sequence);
        dfu_phase26_mapping_emit(detail);
    }
    if (dfu_automated_input_trace_active()) {
        char trace_detail[192];

        (void)snprintf(trace_detail, sizeof(trace_detail),
                       "button=%s action=%s state_sequence=%" PRIu64
                       " source=%s", dfu_input_button_name(button),
                       down ? "DOWN" : "UP", dfu_input_state.sequence,
                       dfu_automated_input_manual_mode_active()
                           ? "physical"
                           : "nonphysical");
        dfu_automated_input_trace_event("SDL_LOGICAL", "button-state",
                                        trace_detail);
        if (button == DFU_INPUT_BUTTON_A) {
            const char *route =
                activation_result == DFU_UI_ACTIVATION_POINTER_DOWN ||
                        activation_result == DFU_UI_ACTIVATION_POINTER_UP
                    ? "Unity_DFU_LeftClick"
                    : "Gameplay_Activate";
            /* Preserve the established diagnostic token route=Unity_DFU_LeftClick
             * for the pointer branch while allowing the gameplay branch to
             * remain explicitly distinguishable. */
            /* Keep the established A mapping observable while making the
             * UI-only pointer diversion explicit in the route label. */
            (void)snprintf(trace_detail, sizeof(trace_detail),
                           "button=A action=%s route=%s "
                           "source=SDL_LOGICAL state_sequence=%" PRIu64,
                           down ? "DOWN" : "UP", route,
                           dfu_input_state.sequence);
            dfu_automated_input_trace_event("UNITY_DFU", "LeftClick",
                                            trace_detail);
        }
    }
    if (dfu_input_pointer_mode) {
        if (button == DFU_INPUT_BUTTON_A) {
            /* The A activation state machine above already dispatched the
             * pointer event and latched its balanced release. */
        } else if (button == DFU_INPUT_BUTTON_B) {
            dfu_input_inject_key_code(4, 0, 0x00000101, 0, down != 0);
        }
        dfu_ui_snap_note_button_state(&dfu_input_ui_snap,
                                      (unsigned)button, down);
        return;
    }
    dfu_input_inject_key(button, down != 0);
    if (button == DFU_INPUT_BUTTON_R1)
        dfu_input_travel_pan_key_down = down != 0;
    dfu_ui_snap_note_button_state(&dfu_input_ui_snap,
                                  (unsigned)button, down);
}

static void dfu_input_set_axis(unsigned axis, int16_t value,
                               const char *source)
{
    float normalized;

    if (axis >= DFU_INPUT_CONTRACT_AXIS_COUNT)
        return;
    dfu_input_reconcile_after_osk();
    normalized = dfu_input_contract_axis(value, axis >= 4u);
#if defined(DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME)
    if (dfu_controller_settings_is_open(&dfu_input_controller_settings)) {
        uint32_t bit = UINT32_C(1) << axis;

        if (normalized != 0.0f)
            dfu_input_settings_active_axes |= bit;
        else
            dfu_input_settings_active_axes &= ~bit;
        if (axis < 2u)
            dfu_input_physical_left_axes[axis] = value;
        if (axis >= 2u) {
            dfu_input_raw_axes[axis] = 0;
            (void)dfu_input_contract_set_axis(&dfu_input_state, axis, 0,
                                              axis >= 4u);
        } else {
            dfu_input_raw_axes[axis] = value;
            (void)dfu_input_contract_set_axis(&dfu_input_state, axis, value,
                                              0);
        }
        return;
    }
    if (dfu_input_settings_axis_release_fence &
        (UINT32_C(1) << axis)) {
        if (normalized == 0.0f)
            dfu_input_settings_axis_release_fence &=
                ~(UINT32_C(1) << axis);
        dfu_input_raw_axes[axis] = 0;
        if (axis < 2u)
            dfu_input_physical_left_axes[axis] = 0;
        (void)dfu_input_contract_set_axis(&dfu_input_state, axis, 0,
                                          axis >= 4u);
        return;
    }
#endif
    if (axis < 2u)
        dfu_input_physical_left_axes[axis] = value;
    dfu_input_osd_stick_page(axis, normalized);
    dfu_input_service_trigger_axis(axis, normalized);
    if (axis == DFU_EXIT_GESTURE_AXIS_L2)
        dfu_exit_gesture_note_l2(
            &dfu_input_exit_gesture, normalized > 0.0f,
            dfu_graphics_monotonic_nanos());
    if (axis < 2u)
        dfu_ui_snap_note_fast_travel_axis(&dfu_input_ui_snap, axis,
                                          normalized);
    if (dfu_input_osk && dfu_osk_is_visible(dfu_input_osk)) {
        if (axis == DFU_OSK_CONSOLE_AXIS_RIGHT_Y)
            dfu_input_console_scroll_diag(source, value, normalized);
        if (axis == DFU_OSK_CONSOLE_AXIS_RIGHT_Y)
            (void)dfu_osk_handle_console_axis(dfu_input_osk, axis, value);
        return;
    }
    if (axis == DFU_UI_SNAP_AXIS_RIGHT_X ||
        axis == DFU_UI_SNAP_AXIS_RIGHT_Y) {
        if (dfu_ui_snap_handle_travel_map_axis(&dfu_input_ui_snap, axis,
                                               normalized)) {
            /* Travel Map zoom reuses the owner's existing InputManager
             * cursor/pan path.  Hold the native right axes neutral so they do
             * not also reach Unity's camera axes. */
            dfu_input_raw_axes[axis] = 0;
            (void)dfu_input_contract_set_axis(&dfu_input_state, axis, 0, 0);
            return;
        }
        if (dfu_ui_snap_handle_automap_axis(&dfu_input_ui_snap, axis,
                                            normalized)) {
            /* Automap right-stick ownership is semantic, not pointer input.
             * Keep the guest-facing motion contract neutral while the exact
             * Automap window is topmost. */
            dfu_input_raw_axes[axis] = 0;
            (void)dfu_input_contract_set_axis(&dfu_input_state, axis, 0, 0);
            return;
        }
    }
    if ((axis == DFU_EXIT_GESTURE_AXIS_L2 || axis == 5u) &&
        dfu_ui_snap_handle_automap_button(
            &dfu_input_ui_snap,
            axis == DFU_EXIT_GESTURE_AXIS_L2 ? DFU_UI_SNAP_BUTTON_L2
                                              : DFU_UI_SNAP_BUTTON_R2,
            normalized > 0.0f)) {
        dfu_input_raw_axes[axis] = 0;
        (void)dfu_input_contract_set_axis(&dfu_input_state, axis, 0, 1);
        return;
    }
    if ((axis == DFU_EXIT_GESTURE_AXIS_L2 || axis == 5u) &&
        dfu_ui_snap_handle_conversation_button(
            &dfu_input_ui_snap,
            axis == DFU_EXIT_GESTURE_AXIS_L2 ? DFU_UI_SNAP_BUTTON_L2
                                              : DFU_UI_SNAP_BUTTON_R2,
            normalized > 0.0f))
        return;
    if ((axis == DFU_EXIT_GESTURE_AXIS_L2 || axis == 5u) &&
        dfu_ui_snap_handle_trade_button(
            &dfu_input_ui_snap,
            axis == DFU_EXIT_GESTURE_AXIS_L2 ? DFU_UI_SNAP_BUTTON_L2
                                              : DFU_UI_SNAP_BUTTON_R2,
            normalized > 0.0f))
        return;
    if ((axis == DFU_EXIT_GESTURE_AXIS_L2 || axis == 5u) &&
        dfu_ui_snap_handle_inventory_button(
            &dfu_input_ui_snap,
            axis == DFU_EXIT_GESTURE_AXIS_L2 ? DFU_UI_SNAP_BUTTON_L2
                                              : DFU_UI_SNAP_BUTTON_R2,
            normalized > 0.0f))
        return;
    dfu_input_raw_axes[axis] = value;
    (void)dfu_input_contract_set_axis(&dfu_input_state, axis, value,
                                      axis >= 4u);
    /* Use the same logical deadzone as the owner-facing input contract.
     * SDL can report small nonzero center noise indefinitely; treating that
     * raw noise as analog activity would cancel generic list mode every poll
     * and expose the stale pointer path again. */
    if (axis < 2u && normalized != 0.0f)
        dfu_ui_snap_note_cursor_input_moved(&dfu_input_ui_snap);
}

/* The normal poll is intentionally skipped while any OSK is visible so its
 * buttons remain modal.  The qualified GO-Super right stick is read through
 * SDL_GameControllerGetAxis in that poll, however, so the console needs this
 * one console-only vertical exception before the generic suppression gate. */
static void dfu_input_poll_console_scroll_axis(void)
{
    int16_t raw;

    if (!dfu_input_osk || !dfu_osk_is_visible(dfu_input_osk) ||
        dfu_input_osk->target_kind != DFU_OSK_TARGET_CONSOLE ||
        !sdl_input_controller || !sdl_game_controller_get_axis_pointer)
        return;
    if (sdl_game_controller_update_pointer)
        sdl_game_controller_update_pointer();
    raw = sdl_game_controller_get_axis_pointer(
        sdl_input_controller, (int)DFU_OSK_CONSOLE_AXIS_RIGHT_Y);
    dfu_input_set_axis(DFU_OSK_CONSOLE_AXIS_RIGHT_Y, raw,
                       "SDL_GAMECONTROLLER_OSK_POLL");
}

static void dfu_input_inject_motion(void)
{
    void *event;
    int consumed;
    float hat_x;
    float hat_y;
    int64_t event_time;
    int64_t down_time;
    uint64_t sample;
    uint64_t event_sequence;

    if (dfu_input_osk && dfu_osk_is_visible(dfu_input_osk))
        return;
    dfu_input_resolve_injector();
    if (!dfu_input_inject)
        return;
    hat_x = (float)dfu_input_state.buttons[DFU_INPUT_BUTTON_RIGHT] -
            (float)dfu_input_state.buttons[DFU_INPUT_BUTTON_LEFT];
    hat_y = (float)dfu_input_state.buttons[DFU_INPUT_BUTTON_DOWN] -
            (float)dfu_input_state.buttons[DFU_INPUT_BUTTON_UP];
    event = dfu_jni_input_motion_event(
        dfu_input_state.axes[0], dfu_input_state.axes[1],
        dfu_input_state.axes[2], dfu_input_state.axes[3],
        dfu_input_state.axes[4], dfu_input_state.axes[5],
        hat_x, hat_y);
    if (event) {
        sample = ++dfu_input_sample_sequence;
        event_sequence = dfu_jni_input_event_sequence(event);
        event_time = dfu_jni_input_event_time(event);
        down_time = dfu_jni_input_down_time(event);
        consumed = ((int (*)(void *, void *, void *, int))dfu_input_inject)(
            dfu_input_env, dfu_input_player, event, 0);
        dfu_input_guest_motion_active = hat_x != 0.0f || hat_y != 0.0f;
        for (unsigned axis = 0; axis < DFU_INPUT_CONTRACT_AXIS_COUNT; ++axis)
            dfu_input_guest_motion_active |= dfu_input_state.axes[axis] != 0.0f;
        dfu_automated_input_note_motion(
            dfu_graphics_monotonic_nanos(), event_sequence, event_time,
            down_time, 0x01000010, 1, dfu_input_state.axes[0],
            dfu_input_state.axes[1], consumed);
        {
            const float motion_axes[6] = {
                dfu_input_state.axes[0], dfu_input_state.axes[1],
                dfu_input_state.axes[2], dfu_input_state.axes[3],
                dfu_input_state.axes[4], dfu_input_state.axes[5],
            };

            dfu_phase26_mapping_note_motion(
                motion_axes, consumed, sample, event_sequence, event_time,
                down_time, dfu_input_poll_sequence,
                dfu_input_state.sequence);
        }
        if (dfu_input_diag_count < 64u &&
            (dfu_diag_is_active() || dfu_phase26_mapping_armed())) {
            char detail[320];
            (void)snprintf(detail, sizeof(detail),
                           "motion=joystick sample=%" PRIu64
                           " event=%" PRIu64
                           " action=2 source=0x01000010 device=1 "
                           "event_time=%" PRId64 " down_time=%" PRId64 " "
                           "poll=%" PRIu64 " state_sequence=%" PRIu64 " "
                           "raw_lx=%d raw_ly=%d "
                           "lx=%.2f ly=%.2f rx=%.2f ry=%.2f "
                           "hat=%.0f,%.0f consumed=%d",
                           sample, event_sequence, event_time, down_time,
                           dfu_input_poll_sequence, dfu_input_state.sequence,
                           (int)dfu_input_raw_axes[0],
                           (int)dfu_input_raw_axes[1],
                           (double)dfu_input_state.axes[0],
                           (double)dfu_input_state.axes[1],
                           (double)dfu_input_state.axes[2],
                           (double)dfu_input_state.axes[3],
                           (double)hat_x, (double)hat_y, consumed);
            dfu_input_diag(detail);
            dfu_phase26_mapping_emit(detail);
        }
    }
}

static void dfu_input_emit_sdl_inventory(int count)
{
    if (!dfu_automated_input_requested() &&
        !dfu_phase26_mapping_requested())
        return;
    for (int index = 0; index < count; ++index) {
        dfu_sdl_guid guid = { { 0 } };
        char guid_text[33] = "unavailable";
        const char *name = sdl_joystick_name_for_index_pointer
                               ? sdl_joystick_name_for_index_pointer(index)
                               : NULL;
        const char *path = sdl_joystick_path_for_index_pointer
                               ? sdl_joystick_path_for_index_pointer(index)
                               : NULL;
        const char *controller_name = NULL;
        const char *mapping = NULL;
        char *mapping_alloc = NULL;
        int is_game_controller = sdl_is_game_controller_pointer
                                     ? sdl_is_game_controller_pointer(index)
                                     : -1;
        int type = sdl_joystick_get_device_type_pointer
                       ? sdl_joystick_get_device_type_pointer(index)
                       : -1;
        int instance_id = sdl_joystick_get_device_instance_id_pointer
                              ? sdl_joystick_get_device_instance_id_pointer(
                                    index)
                              : -1;
        uint16_t vendor = sdl_joystick_get_device_vendor_pointer
                              ? sdl_joystick_get_device_vendor_pointer(index)
                              : 0;
        uint16_t product = sdl_joystick_get_device_product_pointer
                               ? sdl_joystick_get_device_product_pointer(index)
                               : 0;
        uint16_t product_version =
            sdl_joystick_get_device_product_version_pointer
                ? sdl_joystick_get_device_product_version_pointer(index)
                : 0;

        if (sdl_joystick_get_device_guid_pointer) {
            guid = sdl_joystick_get_device_guid_pointer(index);
            if (sdl_joystick_get_guid_string_pointer)
                sdl_joystick_get_guid_string_pointer(guid, guid_text,
                                                     (int)sizeof(guid_text));
            else if (dfu_sdl_guid_to_hex(&guid, guid_text,
                                         sizeof(guid_text)) != 0)
                (void)snprintf(guid_text, sizeof(guid_text), "unavailable");
        }
        if (is_game_controller > 0 &&
            sdl_game_controller_name_for_index_pointer)
            controller_name =
                sdl_game_controller_name_for_index_pointer(index);
        if (is_game_controller > 0 &&
            sdl_game_controller_mapping_for_guid_pointer &&
            sdl_joystick_get_device_guid_pointer && sdl_free_pointer) {
            mapping_alloc = sdl_game_controller_mapping_for_guid_pointer(guid);
            mapping = mapping_alloc ? mapping_alloc : "none";
        }
        {
            dfu_sdl_inventory_entry entry = {
                index, name, guid_text, path, vendor, product,
                product_version, type, instance_id, is_game_controller,
                controller_name, mapping,
            };
            char detail[1400];
            if (dfu_sdl_format_inventory(&entry, detail, sizeof(detail)) >= 0)
                if (dfu_automated_input_requested())
                    dfu_automated_input_diag(detail);
                else
                    dfu_phase26_mapping_emit(detail);
            else
                if (dfu_automated_input_requested())
                    dfu_automated_input_diag(
                        "sdl-candidate inventory-format=truncated");
                else
                    dfu_phase26_mapping_emit(
                        "sdl-identity inventory-format=truncated");
        }
        dfu_phase26_mapping_note_sdl_identity(
            index, instance_id, name, guid_text, path, vendor, product,
            product_version, type, is_game_controller, controller_name,
            mapping);
        if (mapping_alloc && sdl_free_pointer)
            sdl_free_pointer(mapping_alloc);
    }
}

static void dfu_input_open_failure_diag(const char *type, int index)
{
    const char *error = sdl_get_error_pointer ? sdl_get_error_pointer() : NULL;
    char detail[320];

    (void)snprintf(detail, sizeof(detail),
                   "sdl-open-result type=%s index=%d result=fail error=%s",
                   type, index, error && *error ? error : "unavailable");
    dfu_automated_input_diag(detail);
}

static int dfu_input_synthetic_pad(int index)
{
    uint16_t vendor = sdl_joystick_get_device_vendor_pointer
                          ? sdl_joystick_get_device_vendor_pointer(index)
                          : 0;
    uint16_t product = sdl_joystick_get_device_product_pointer
                           ? sdl_joystick_get_device_product_pointer(index)
                           : 0;

    return vendor == UINT16_C(0x045e) && product == UINT16_C(0x028e);
}

/* Manual physical sessions and the D-pad translation accept any real pad.
 * Only the synthetic automated-test gamepad is excluded. */
static int dfu_input_manual_physical_candidate(int index)
{
    return !dfu_input_synthetic_pad(index);
}

static int dfu_input_keycode_for_button(int button)
{
    if (dfu_input_go_super_dpad_translation_active &&
        button >= DFU_INPUT_BUTTON_UP && button <= DFU_INPUT_BUTTON_RIGHT)
        return dfu_input_go_super_dpad_keycodes[
            button - DFU_INPUT_BUTTON_UP];
    return dfu_input_keycodes[button];
}

static int dfu_input_open_controller(void)
{
    int count;
    int selected_index = 0;
    int manual_physical = dfu_automated_input_manual_mode_active();
    int automated_synthetic = dfu_automated_input_requested() &&
                               !manual_physical;

    if (!dfu_input_active) {
        dfu_input_failure_diagnostics_log(
            "controller-detection state=unavailable reason=adapter-disabled");
        return 0;
    }
    if (sdl_input_controller || sdl_input_joystick)
        return 0;
    if (!sdl_num_joysticks_pointer) {
        if (!sdl_input_diag_device_reported) {
            dfu_input_failure_diagnostics_log(
                "controller-detection state=unavailable "
                "reason=SDL_NumJoysticks-unresolved");
            sdl_input_diag_device_reported = 1;
        }
        return 0;
    }
    count = sdl_num_joysticks_pointer();
    if (count <= 0) {
        if (!sdl_input_diag_device_reported) {
            dfu_input_failure_diagnostics_log(
                "controller-detection detected=0 count=%d opened=0", count);
            sdl_input_diag_device_reported = 1;
        }
        if (manual_physical)
            dfu_automated_input_diag(
                "manual-device=GO-Super Gamepad result=not-found count=0");
        return manual_physical ? -1 : 0;
    }
    if (dfu_phase26_mapping_requested())
        dfu_input_emit_sdl_inventory(count);
    if (automated_synthetic) {
        if (!dfu_input_automated_enumerated_diag) {
            char detail[128];
            (void)snprintf(detail, sizeof(detail),
                           "sdl-enumerated count=%d", count);
            dfu_automated_input_diag(detail);
            dfu_input_automated_enumerated_diag = 1;
        }
        dfu_input_emit_sdl_inventory(count);
        selected_index = -1;
        for (int index = 0; index < count; ++index) {
            const char *expected_path =
                dfu_automated_input_linux_event_path();
            const char *name = sdl_joystick_name_for_index_pointer
                                   ? sdl_joystick_name_for_index_pointer(index)
                                   : NULL;
            const char *observed_path = sdl_joystick_path_for_index_pointer
                                            ? sdl_joystick_path_for_index_pointer(
                                                  index)
                                            : NULL;
            dfu_sdl_device_identity identity = {
                name,
                sdl_joystick_get_device_vendor_pointer != NULL,
                sdl_joystick_get_device_product_pointer != NULL,
                sdl_joystick_get_device_vendor_pointer
                    ? sdl_joystick_get_device_vendor_pointer(index)
                    : 0,
                sdl_joystick_get_device_product_pointer
                    ? sdl_joystick_get_device_product_pointer(index)
                    : 0,
            };
            const char *reason = dfu_sdl_identity_match_reason(&identity);
            int path_match =
                dfu_sdl_path_matches(expected_path, observed_path);
            if (path_match && dfu_sdl_identity_matches(&identity)) {
                selected_index = index;
                if (!dfu_input_automated_selected_diag) {
                    char detail[420];
                    (void)snprintf(
                        detail, sizeof(detail),
                        "synthetic-device-selected index=%d predicate=%s "
                        "name=%s vendor=0x%04x product=0x%04x path=%s",
                        index, reason, name ? name : "unavailable",
                        identity.vendor, identity.product,
                        observed_path ? observed_path : "unavailable");
                    dfu_automated_input_diag(detail);
                    (void)snprintf(
                        detail, sizeof(detail),
                        "selected-path-match=PASS expected=%s observed=%s "
                        "index=%d",
                        expected_path, observed_path, index);
                    dfu_automated_input_diag(detail);
                    dfu_input_automated_selected_diag = 1;
                }
                break;
            }
            {
                char detail[420];
                const char *reject = !path_match
                                         ? "event-path-mismatch"
                                     : identity.vendor_known &&
                                               identity.product_known
                                         ? "vendor-product"
                                         : name ? "name"
                                                : "identity-unavailable";
                (void)snprintf(detail, sizeof(detail),
                               "sdl-candidate-reject index=%d reason=%s "
                               "name=%s vendor=0x%04x product=0x%04x "
                               "expected_path=%s observed_path=%s",
                               index, reject, name ? name : "unavailable",
                               identity.vendor, identity.product,
                               expected_path ? expected_path : "unavailable",
                               observed_path ? observed_path : "unavailable");
                dfu_automated_input_diag(detail);
            }
        }
        if (selected_index < 0) {
            dfu_input_diag("automated-device=SDL synthetic gamepad not found");
            return -1;
        }
    } else if (manual_physical) {
        selected_index = -1;
        for (int index = 0; index < count; ++index) {
            if (dfu_input_manual_physical_candidate(index)) {
                selected_index = index;
                break;
            }
        }
        if (selected_index < 0) {
            dfu_automated_input_diag(
                "manual-device=GO-Super Gamepad result=not-found "
                "predicate=vid-pid-or-name");
            return -1;
        }
        {
            const char *name = sdl_joystick_name_for_index_pointer
                                   ? sdl_joystick_name_for_index_pointer(
                                         selected_index)
                                   : NULL;
            const char *path = sdl_joystick_path_for_index_pointer
                                   ? sdl_joystick_path_for_index_pointer(
                                         selected_index)
                                   : NULL;
            uint16_t vendor = sdl_joystick_get_device_vendor_pointer
                                  ? sdl_joystick_get_device_vendor_pointer(
                                        selected_index)
                                  : 0;
            uint16_t product = sdl_joystick_get_device_product_pointer
                                   ? sdl_joystick_get_device_product_pointer(
                                         selected_index)
                                   : 0;
            char detail[420];
            (void)snprintf(detail, sizeof(detail),
                           "manual-device=GO-Super Gamepad selected index=%d "
                           "name=%s vendor=0x%04x product=0x%04x path=%s",
                           selected_index, name ? name : "unavailable", vendor,
                           product, path ? path : "unavailable");
            dfu_automated_input_diag(detail);
        }
    } else {
        for (int index = 0; index < count; ++index) {
            if (sdl_game_controller_open_pointer)
                sdl_input_controller = sdl_game_controller_open_pointer(index);
            if (sdl_input_controller) {
                selected_index = index;
                break;
            }
        }
    }
    if ((automated_synthetic || manual_physical) && !sdl_input_controller &&
        sdl_game_controller_open_pointer) {
        if (manual_physical)
            dfu_automated_input_diag(
                "manual-device=GO-Super Gamepad open=gamecontroller");
        else
            dfu_automated_input_diag("sdl-open-attempt type=gamecontroller");
        sdl_input_controller =
            sdl_game_controller_open_pointer(selected_index);
        if (sdl_input_controller)
            dfu_automated_input_diag(manual_physical
                                         ? "manual-device=GO-Super Gamepad "
                                           "open=gamecontroller result=success"
                                         : "sdl-open-result type=gamecontroller "
                                           "result=success");
        else
            dfu_input_open_failure_diag("gamecontroller", selected_index);
    }
    if (!sdl_input_controller && sdl_joystick_open_pointer) {
        if (manual_physical)
            dfu_automated_input_diag(
                "manual-device=GO-Super Gamepad open=joystick");
        else if (automated_synthetic)
            dfu_automated_input_diag("sdl-open-attempt type=joystick");
        sdl_input_joystick = sdl_joystick_open_pointer(selected_index);
        if (automated_synthetic || manual_physical) {
            if (sdl_input_joystick)
                dfu_automated_input_diag(
                    manual_physical
                        ? "manual-device=GO-Super Gamepad open=joystick "
                          "result=success"
                        : "sdl-open-result type=joystick result=success");
            else
                dfu_input_open_failure_diag("joystick", selected_index);
        }
    }
    if (sdl_input_controller || sdl_input_joystick) {
        if (!sdl_input_diag_device_reported) {
            dfu_input_failure_diagnostics_log(
                "controller-detection detected=1 count=%d index=%d "
                "opened=1 backend=%s",
                count, selected_index,
                sdl_input_controller ? "gamecontroller" : "joystick");
            sdl_input_diag_device_reported = 1;
        }
        dfu_input_go_super_dpad_translation_active =
            !dfu_input_synthetic_pad(selected_index);
        if (dfu_input_go_super_dpad_translation_active)
            dfu_automated_input_diag(
                "go-super-dpad-translation=active "
                "UP=189 DOWN=190 LEFT=191 RIGHT=192");
        else
            /* Without this the D-pad simply produces nothing on a pad whose
             * 189..192 keycodes are not translated, which looks like dead
             * buttons with no trace to explain it. */
        {
            char dpad_detail[128];

            (void)snprintf(dpad_detail, sizeof(dpad_detail),
                           "go-super-dpad-translation=inactive instance=%d "
                           "backend=%s",
                           selected_index,
                           sdl_input_controller ? "gamecontroller" : "joystick");
            dfu_automated_input_diag(dpad_detail);
        }
        if (dfu_phase26_mapping_requested()) {
            const char *path = sdl_joystick_path_for_index_pointer
                                   ? sdl_joystick_path_for_index_pointer(
                                         selected_index)
                                   : NULL;

            dfu_phase26_mapping_open_evdev(path);
        }
        dfu_input_diag(sdl_input_controller ? "controller=open"
                                            : "joystick=open");
        {
            int instance = sdl_joystick_get_device_instance_id_pointer
                               ? sdl_joystick_get_device_instance_id_pointer(
                                     selected_index)
                               : -1;

            dfu_input_controller_instance = instance;
            dfu_automated_input_phase11_set_selected_instance(instance);
        }
        if (dfu_automated_input_requested()) {
            const char *name = sdl_joystick_name_for_index_pointer
                                   ? sdl_joystick_name_for_index_pointer(
                                         selected_index)
                                   : NULL;
            const char *path = sdl_joystick_path_for_index_pointer
                                   ? sdl_joystick_path_for_index_pointer(
                                         selected_index)
                                   : NULL;
            int instance = sdl_joystick_get_device_instance_id_pointer
                               ? sdl_joystick_get_device_instance_id_pointer(
                                     selected_index)
                               : -1;
            dfu_input_automated_selected_index = selected_index;
            dfu_input_automated_selected_instance = instance;
            dfu_automated_input_notify_sdl_open(selected_index, instance,
                                                name, path);
        }
        if (dfu_automated_input_requested() &&
            !dfu_input_automated_opened_diag) {
            const char *name = sdl_joystick_name_for_index_pointer
                                   ? sdl_joystick_name_for_index_pointer(
                                         selected_index)
                                   : NULL;
            char detail[256];
            (void)snprintf(detail, sizeof(detail),
                           "sdl-opened type=%s index=%d name=%s",
                           sdl_input_controller ? "gamecontroller" : "joystick",
                           selected_index, name ? name : "unknown");
            dfu_automated_input_diag(detail);
            dfu_input_automated_opened_diag = 1;
        }
        return 1;
    }
    if (!sdl_input_diag_device_reported) {
        dfu_input_failure_diagnostics_log(
            "controller-detection detected=1 count=%d index=%d opened=0 "
            "backend=none",
            count, selected_index);
        sdl_input_diag_device_reported = 1;
    }
    if (manual_physical)
        dfu_automated_input_diag(
            "manual-device=GO-Super Gamepad result=open-failed");
    return manual_physical ? -1 : 0;
}

static void dfu_input_update_pointer_geometry(void)
{
    int width;
    int height;

    dfu_input_update_event_geometry();
    width = sdl_window_width;
    height = sdl_window_height;
    if (width <= 0)
        width = 640;
    if (height <= 0)
        height = 480;
    if (!dfu_input_pointer_initialized) {
        char detail[160];
        dfu_pointer_init(&dfu_input_pointer, width, height);
        dfu_input_pointer_publish();
        dfu_input_pointer_initialized = 1;
        (void)snprintf(detail, sizeof(detail),
                       "pointer-geometry=window=%dx%d drawable=%dx%d "
                       "event-space=SDL-window origin=top-left",
                       width, height, sdl_drawable_width,
                       sdl_drawable_height);
        dfu_input_diag(detail);
    } else if (dfu_input_pointer.width != width ||
               dfu_input_pointer.height != height) {
        char detail[160];
        dfu_pointer_set_bounds(&dfu_input_pointer, width, height);
        dfu_input_pointer_publish();
        (void)snprintf(detail, sizeof(detail),
                       "pointer-geometry=window=%dx%d drawable=%dx%d "
                       "state=updated",
                       width, height, sdl_drawable_width,
                       sdl_drawable_height);
        dfu_input_diag(detail);
    }
}

static void dfu_input_pointer_test(void)
{
    const char *setting;

    if (!dfu_input_pointer_mode || dfu_input_pointer_test_done)
        return;
    setting = getenv("DFU_POINTER_TEST");
    if (!setting || strcmp(setting, "move") != 0)
        return;
    dfu_input_pointer_test_done = 1;
    if (dfu_pointer_apply_stick(&dfu_input_pointer, 1.0f, 0.0f, 1.0f)) {
        dfu_input_pointer_publish();
        dfu_input_inject_pointer(2, 0);
    }
}

static void dfu_input_release_active_state(void)
{
    int axes_were_active = 0;
    dfu_input_reconcile_after_osk();

#if defined(DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD)
    if (dfu_input_profile_active)
        dfu_controller_profile_input_reset(&dfu_input_profile_input);
#endif
    for (unsigned button = 0; button < DFU_INPUT_BUTTON_COUNT; ++button) {
        if (dfu_input_state.buttons[button])
            dfu_input_set_button((int)button, 0);
    }
    memset(dfu_input_dpad_sent_keycode, 0,
           sizeof(dfu_input_dpad_sent_keycode));
    for (unsigned axis = 0; axis < DFU_INPUT_CONTRACT_AXIS_COUNT; ++axis) {
        if (dfu_input_state.axes[axis] != 0.0f) {
            axes_were_active = 1;
            dfu_input_set_axis(axis, 0, "RESET");
        }
    }
    if (dfu_input_travel_pan_key_down) {
        /* A synthetic R1 may not be represented in the normal button
         * contract when the right stick was the only pan source. */
        dfu_input_inject_key(DFU_INPUT_BUTTON_R1, 0);
        dfu_input_travel_pan_key_down = 0;
    }
    for (unsigned button = 0; button < DFU_INPUT_BUTTON_COUNT; ++button)
        if (dfu_input_guest_buttons_down & (1u << button))
            dfu_input_inject_key((int)button, 0);
    if (!dfu_input_pointer_mode &&
        (axes_were_active || dfu_input_guest_motion_active))
        dfu_input_inject_motion();
    dfu_input_contract_reset(&dfu_input_state);
    memset(dfu_input_raw_axes, 0, sizeof(dfu_input_raw_axes));
    memset(dfu_input_physical_left_axes, 0,
           sizeof(dfu_input_physical_left_axes));
    dfu_input_travel_cursor_owned = 0;
    dfu_input_travel_physical_r1_down = 0;
    dfu_input_travel_pan_key_down = 0;
    dfu_input_last_motion_sequence = 0;
    dfu_input_last_motion_poll_sequence = 0;
    dfu_input_sample_sequence = 0;
    dfu_input_poll_sequence = 0;
    dfu_input_poll_diag_count = 0;
    dfu_input_button_diag_count = 0;
    dfu_input_key_diag_count = 0;
    dfu_input_pointer_last_update_ns = 0;
}

static void dfu_input_suppress_for_osk(void)
{
    if (!dfu_input_osk || !dfu_osk_is_visible(dfu_input_osk))
        return;
    if (!dfu_input_osk_suppressed) {
        dfu_input_osk_deferred_buttons = dfu_input_guest_buttons_down;
        dfu_input_osk_deferred_motion = dfu_input_guest_motion_active;
        /* Buttons still physically held must remain fenced after close;
         * synthetic keys (for example Travel Map pan) are not physical holds. */
        for (unsigned button = 0; button < DFU_INPUT_BUTTON_COUNT; ++button)
            if (dfu_input_state.buttons[button])
                dfu_input_osk->suppressed_release_mask |= 1u << button;
        dfu_input_osk_suppressed = 1;
    }
    dfu_ui_snap_cancel_modal(&dfu_input_ui_snap);
    /* Do not call the normal release path here: while the modal owns the
     * controller, defer gameplay KeyUp/neutral MotionEvent until close. The
     * one exception is the A click that opened the owner TextBox: its pointer-up is required to balance the
     * authentic pointer-down already sent to Unity. */
    dfu_input_release_ui_pointer_activation();
    dfu_input_contract_reset(&dfu_input_state);
    memset(dfu_input_raw_axes, 0, sizeof(dfu_input_raw_axes));
    memset(dfu_input_physical_left_axes, 0,
           sizeof(dfu_input_physical_left_axes));
    dfu_input_travel_cursor_owned = 0;
    dfu_input_travel_physical_r1_down = 0;
    dfu_input_travel_pan_key_down = 0;
    dfu_input_last_motion_sequence = 0;
    dfu_input_last_motion_poll_sequence = 0;
    dfu_input_pointer_last_update_ns = 0;
    dfu_input_phase13_polled_buttons_valid = 0;
    memset(dfu_phase26_polled_axes_valid, 0,
           sizeof(dfu_phase26_polled_axes_valid));
    dfu_phase26_polled_buttons_valid = 0;
}

/* Never emit gameplay packets while the OSK is visible. Retire the saved
 * guest state once on close, before any subsequent new input is delivered. */
static void dfu_input_reconcile_after_osk(void)
{
    unsigned buttons;
    int motion;
    if (!dfu_input_osk_suppressed ||
        (dfu_input_osk && dfu_osk_is_visible(dfu_input_osk)))
        return;
    buttons = dfu_input_osk_deferred_buttons;
    motion = dfu_input_osk_deferred_motion;
    dfu_input_osk_suppressed = 0;
    dfu_input_osk_deferred_buttons = 0;
    dfu_input_osk_deferred_motion = 0;
    for (unsigned button = 0; button < DFU_INPUT_BUTTON_COUNT; ++button)
        if ((buttons & (1u << button)) &&
            (int)button != dfu_input_modal_close_button)
            dfu_input_inject_key((int)button, 0);
    if (motion && !dfu_input_pointer_mode)
        dfu_input_inject_motion();
}

static void dfu_input_close_controller(void)
{
    if (sdl_input_controller && sdl_game_controller_close_pointer)
        sdl_game_controller_close_pointer(sdl_input_controller);
    if (sdl_input_joystick && sdl_joystick_close_pointer)
        sdl_joystick_close_pointer(sdl_input_joystick);
    sdl_input_controller = NULL;
    sdl_input_joystick = NULL;
    dfu_input_go_super_dpad_translation_active = 0;
    dfu_input_automated_selected_index = -1;
    dfu_input_automated_selected_instance = -1;
    dfu_input_controller_instance = -1;
    memset(dfu_input_phase13_polled_buttons, 0,
           sizeof(dfu_input_phase13_polled_buttons));
    dfu_input_phase13_polled_buttons_valid = 0;
    memset(dfu_phase26_polled_axes, 0, sizeof(dfu_phase26_polled_axes));
    memset(dfu_phase26_polled_axes_valid, 0,
           sizeof(dfu_phase26_polled_axes_valid));
    memset(dfu_phase26_polled_buttons, 0,
           sizeof(dfu_phase26_polled_buttons));
    dfu_phase26_polled_buttons_valid = 0;
    memset(dfu_phase26_sdl_axis_bucket_valid, 0,
           sizeof(dfu_phase26_sdl_axis_bucket_valid));
    memset(dfu_phase26_sdl_hat_valid, 0, sizeof(dfu_phase26_sdl_hat_valid));
    dfu_fn_service_reset(&dfu_input_fn_service);
    dfu_fn_history_owned_mask = 0u;
    dfu_input_modal_close_button = -1;
    dfu_exit_gesture_reset(&dfu_input_exit_gesture);
}

static const char *dfu_input_controller_axis_name(unsigned axis)
{
    switch (axis) {
    case 0:
        return "LEFTX";
    case 1:
        return "LEFTY";
    case 2:
        return "RIGHTX";
    case 3:
        return "RIGHTY";
    case 4:
        return "TRIGGERLEFT";
    case 5:
        return "TRIGGERRIGHT";
    default:
        return "unknown";
    }
}

static int dfu_phase26_sdl_axis_bucket(int16_t value)
{
    float normalized = value < 0 ? (float)value / 32768.0f
                                : (float)value / 32767.0f;

    if (normalized <= -0.75f)
        return -4;
    if (normalized <= -0.50f)
        return -3;
    if (normalized <= -0.25f)
        return -2;
    if (normalized < -0.05f)
        return -1;
    if (normalized <= 0.05f)
        return 0;
    if (normalized < 0.25f)
        return 1;
    if (normalized < 0.50f)
        return 2;
    if (normalized < 0.75f)
        return 3;
    return 4;
}

static int dfu_phase26_sdl_axis_should_emit(unsigned source, unsigned ordinal,
                                            int16_t value)
{
    int bucket;

    if (source >= 2u || ordinal >= 16u)
        return 1;
    bucket = dfu_phase26_sdl_axis_bucket(value);
    if (dfu_phase26_sdl_axis_bucket_valid[source][ordinal] &&
        dfu_phase26_sdl_axis_last_bucket[source][ordinal] == bucket)
        return 0;
    dfu_phase26_sdl_axis_last_bucket[source][ordinal] = (signed char)bucket;
    dfu_phase26_sdl_axis_bucket_valid[source][ordinal] = 1u;
    return 1;
}

static void dfu_input_phase26_observe_sdl_event(
    const dfu_sdl_event *event)
{
    uint32_t type;
    uint32_t instance = 0;
    unsigned ordinal;
    int16_t axis_value = 0;
    int mapped = -1;
    int duplicate;
    char detail[520];

    if (!event || !dfu_phase26_mapping_armed())
        return;
    type = event->type;
    if (type == SDL_CONTROLLERBUTTONDOWN || type == SDL_CONTROLLERBUTTONUP ||
        type == SDL_JOYBUTTONDOWN || type == SDL_JOYBUTTONUP) {
        memcpy(&instance, event->bytes + 8, sizeof(instance));
        ordinal = event->bytes[12];
        if (type == SDL_CONTROLLERBUTTONDOWN ||
            type == SDL_CONTROLLERBUTTONUP) {
            if (ordinal < sizeof(dfu_input_controller_button_map) /
                             sizeof(dfu_input_controller_button_map[0]))
                mapped = dfu_input_controller_button_map[ordinal];
            (void)snprintf(
                detail, sizeof(detail),
                "sdl-logical event=%s instance=%" PRIu32
                " ordinal=%u logical=%s mapped_button=%d action=%s "
                "duplicate=no",
                type == SDL_CONTROLLERBUTTONDOWN
                    ? "SDL_CONTROLLERBUTTONDOWN"
                    : "SDL_CONTROLLERBUTTONUP",
                instance, ordinal,
                mapped >= 0 ? dfu_input_button_name(mapped) : "unmapped",
                mapped, type == SDL_CONTROLLERBUTTONDOWN ? "DOWN" : "UP");
            dfu_phase26_mapping_emit(detail);
        } else {
            if (ordinal < sizeof(dfu_input_raw_button_map) /
                             sizeof(dfu_input_raw_button_map[0]))
                mapped = dfu_input_raw_button_map[ordinal];
            duplicate = sdl_input_controller != NULL &&
                        dfu_input_controller_instance >= 0 &&
                        (int)instance == dfu_input_controller_instance;
            (void)snprintf(
                detail, sizeof(detail),
                "sdl-raw event=%s instance=%" PRIu32
                " ordinal=%u logical=%s mapped_button=%d action=%s "
                "duplicate=%s",
                type == SDL_JOYBUTTONDOWN ? "SDL_JOYBUTTONDOWN"
                                           : "SDL_JOYBUTTONUP",
                instance, ordinal,
                mapped >= 0 ? dfu_input_button_name(mapped) : "unmapped",
                mapped, type == SDL_JOYBUTTONDOWN ? "DOWN" : "UP",
                duplicate ? "yes" : "no");
            dfu_phase26_mapping_emit(detail);
        }
        return;
    }
    if (type == SDL_CONTROLLERAXISMOTION || type == SDL_JOYAXISMOTION) {
        memcpy(&instance, event->bytes + 8, sizeof(instance));
        ordinal = event->bytes[12];
        memcpy(&axis_value, event->bytes + 14, sizeof(axis_value));
        if (!dfu_phase26_sdl_axis_should_emit(
                type == SDL_CONTROLLERAXISMOTION ? 0u : 1u, ordinal,
                axis_value))
            return;
        duplicate = type == SDL_JOYAXISMOTION && sdl_input_controller != NULL &&
                    dfu_input_controller_instance >= 0 &&
                    (int)instance == dfu_input_controller_instance;
        (void)snprintf(
            detail, sizeof(detail),
            "sdl-%s event=%s instance=%" PRIu32
            " ordinal=%u logical_axis=%s mapped_axis=%d value=%d "
            "duplicate=%s",
            type == SDL_CONTROLLERAXISMOTION ? "logical" : "raw",
            type == SDL_CONTROLLERAXISMOTION ? "SDL_CONTROLLERAXISMOTION"
                                              : "SDL_JOYAXISMOTION",
            instance, ordinal,
            type == SDL_CONTROLLERAXISMOTION
                ? dfu_input_controller_axis_name(ordinal)
                : "physical-ordinal",
            type == SDL_CONTROLLERAXISMOTION && ordinal < 6u
                ? (int)ordinal
                : -1,
            (int)axis_value, duplicate ? "yes" : "no");
        dfu_phase26_mapping_emit(detail);
        return;
    }
    if (type == SDL_JOYHATMOTION) {
        memcpy(&instance, event->bytes + 8, sizeof(instance));
        ordinal = event->bytes[12];
        if (ordinal < 16u && dfu_phase26_sdl_hat_valid[ordinal] &&
            dfu_phase26_sdl_hat_last[ordinal] == event->bytes[13])
            return;
        if (ordinal < 16u) {
            dfu_phase26_sdl_hat_last[ordinal] = event->bytes[13];
            dfu_phase26_sdl_hat_valid[ordinal] = 1u;
        }
        duplicate = sdl_input_controller != NULL &&
                    dfu_input_controller_instance >= 0 &&
                    (int)instance == dfu_input_controller_instance;
        (void)snprintf(
            detail, sizeof(detail),
            "sdl-raw event=SDL_JOYHATMOTION instance=%" PRIu32
            " hat=%u value=0x%02x duplicate=%s",
            instance, event->bytes[12], event->bytes[13],
            duplicate ? "yes" : "no");
        dfu_phase26_mapping_emit(detail);
        return;
    }
    if (type == SDL_CONTROLLERDEVICEADDED ||
        type == SDL_JOYDEVICEADDED || type == SDL_CONTROLLERDEVICEREMOVED ||
        type == SDL_JOYDEVICEREMOVED) {
        memcpy(&instance, event->bytes + 8, sizeof(instance));
        (void)snprintf(detail, sizeof(detail),
                       "sdl-device event=0x%03" PRIx32
                       " instance=%" PRIu32,
                       type, instance);
        dfu_phase26_mapping_emit(detail);
    }
}

static void dfu_input_handle_event(const dfu_sdl_event *event)
{
    uint32_t type;
    unsigned button;
    unsigned axis;
    int16_t value;

    if (!event || !dfu_input_active)
        return;
    type = event->type;
    if (type == SDL_WINDOWEVENT &&
        event->window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
        if (dfu_input_osk) {
            dfu_osk_force_close(dfu_input_osk);
            dfu_osk_clear_console_release_fences(dfu_input_osk);
        }
#if defined(DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME)
        dfu_controller_settings_reset_transport();
#endif
        dfu_input_release_active_state();
        dfu_fn_service_reset(&dfu_input_fn_service);
    dfu_fn_history_owned_mask = 0u;
    dfu_input_modal_close_button = -1;
        dfu_exit_gesture_reset(&dfu_input_exit_gesture);
        dfu_input_diag("focus=lost input-state=released");
        return;
    }
    if (type == SDL_CONTROLLERDEVICEREMOVED ||
        type == SDL_JOYDEVICEREMOVED) {
        if (!sdl_input_controller && !sdl_input_joystick)
            return;
        uint32_t instance = 0;

        memcpy(&instance, event->bytes + 8, sizeof(instance));
        if (dfu_input_selected_instance() >= 0 &&
            (int)instance != dfu_input_selected_instance()) {
            dfu_automated_input_diag(
                "sdl-device-removed=ignored instance-mismatch");
            return;
        }
        if (dfu_input_osk) {
            dfu_osk_force_close(dfu_input_osk);
            dfu_osk_clear_console_release_fences(dfu_input_osk);
        }
#if defined(DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME)
        dfu_controller_settings_reset_transport();
#endif
        dfu_input_release_active_state();
        dfu_fn_service_reset(&dfu_input_fn_service);
    dfu_fn_history_owned_mask = 0u;
    dfu_input_modal_close_button = -1;
        dfu_input_close_controller();
        dfu_exit_gesture_reset(&dfu_input_exit_gesture);
        dfu_input_diag("device=removed input-state=released");
        return;
    }
    if (type == SDL_CONTROLLERBUTTONDOWN ||
        type == SDL_CONTROLLERBUTTONUP) {
        uint32_t instance = 0;
        int mapped = -1;
        dfu_input_button_filter_decision decision;

        button = event->bytes[12];
        if (button < sizeof(dfu_input_controller_button_map) /
                         sizeof(dfu_input_controller_button_map[0]))
            mapped = dfu_input_controller_button_map[button];
        if (mapped >= 0 && dfu_input_face_swap_enabled())
            mapped = dfu_input_face_button_swap(mapped);
        memcpy(&instance, event->bytes + 8, sizeof(instance));
        if (button == DFU_INPUT_SDL_CONTROLLER_FN) {
            (void)dfu_input_handle_fn_event(type, button, instance);
            return;
        }
        decision = dfu_input_classify_button(1, (int)instance, mapped);
        if (mapped == DFU_INPUT_BUTTON_UP || mapped == DFU_INPUT_BUTTON_DOWN) {
            if (dfu_fn_dpad_diag_count < 32u) {
#if defined(DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD)
                int profile_active = dfu_input_profile_active ? 1 : 0;
#else
                int profile_active = 0;
#endif
                ++dfu_fn_dpad_diag_count;
                fprintf(stderr,
                        "DFU_FN_DPAD mapped=%d down=%d fn=%d profile=%d decision=%d\n",
                        mapped,
                        type == SDL_CONTROLLERBUTTONDOWN,
                        dfu_fn_service_is_down(&dfu_input_fn_service),
                        profile_active,
                        (int)decision);
            }
        }
        if (decision == DFU_INPUT_BUTTON_DEVICE_FILTER_REJECTED)
            return;
        if (decision == DFU_INPUT_BUTTON_ACCEPTED) {
#if defined(DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD)
            /* FN is a service modifier.  While it is held, the D-pad must be
             * offered to the FN layer before the gameplay profile claims it,
             * so FN+Up/Down can drive console history. */
            if (dfu_fn_service_is_down(&dfu_input_fn_service) &&
                (mapped == DFU_INPUT_BUTTON_UP ||
                 mapped == DFU_INPUT_BUTTON_DOWN) &&
                dfu_input_fn_companion(
                    mapped, type == SDL_CONTROLLERBUTTONDOWN))
                return;
            if (mapped >= 0 &&
                dfu_input_profile_note_logical_button(
                    mapped, type == SDL_CONTROLLERBUTTONDOWN))
                return;
            if (!dfu_input_profile_active && mapped >= 0 &&
                dfu_input_fn_companion(
                                  mapped,
                                  type == SDL_CONTROLLERBUTTONDOWN))
                return;
#else
            if (mapped >= 0 &&
                dfu_input_fn_companion(
                    mapped, type == SDL_CONTROLLERBUTTONDOWN))
                return;
#endif
            char detail[192];
            int trace_active = dfu_automated_input_trace_active();
            if (trace_active ||
                (dfu_diag_is_active() && dfu_input_diag_count < 64u)) {
                (void)snprintf(detail, sizeof(detail),
                               "sdl-button=1 button=%s ordinal=%u action=%s "
                               "instance=%" PRIu32,
                               dfu_input_button_name(mapped), button,
                               type == SDL_CONTROLLERBUTTONDOWN ? "DOWN" : "UP",
                               instance);
                dfu_input_diag(detail);
            }
            dfu_automated_input_phase11_note_gamecontroller_button(
                (int)button, (int)instance,
                type == SDL_CONTROLLERBUTTONDOWN);
            if (trace_active)
                dfu_automated_input_trace_event(
                    "SDL", "controller-button", detail);
            if (mapped >= 0)
                dfu_input_route_button(
                    mapped, type == SDL_CONTROLLERBUTTONDOWN,
                    "SDL_CONTROLLER");
        }
        return;
    }
    if (type == SDL_JOYBUTTONDOWN || type == SDL_JOYBUTTONUP) {
        uint32_t instance = 0;
        int mapped = -1;
        dfu_input_button_filter_decision decision;

        memcpy(&instance, event->bytes + 8, sizeof(instance));
        button = event->bytes[12];
        if (button == DFU_INPUT_SDL_RAW_FN) {
            (void)dfu_input_handle_fn_event(type, button, instance);
            return;
        }
        if (button < sizeof(dfu_input_raw_button_map) /
                         sizeof(dfu_input_raw_button_map[0]))
            mapped = dfu_input_raw_button_map[button];
        if (mapped >= 0 && dfu_input_face_swap_enabled())
            mapped = dfu_input_face_button_swap(mapped);
        decision = dfu_input_classify_button(0, (int)instance, mapped);
        if (decision == DFU_INPUT_BUTTON_DEVICE_FILTER_REJECTED)
            return;
        if (decision == DFU_INPUT_BUTTON_SAME_INSTANCE_DUPLICATE_IGNORED ||
            (decision == DFU_INPUT_BUTTON_ACCEPTED && mapped >= 0 &&
             dfu_automated_input_phase11_raw_button_is_duplicate(
                 sdl_input_controller != NULL, dfu_input_controller_instance,
                 (int)instance, mapped))) {
            char detail[192];

            dfu_automated_input_phase11_note_raw_button(
                (int)button, (int)instance,
                type == SDL_JOYBUTTONDOWN, 1, 0);
            int trace_active = dfu_automated_input_trace_active();
            if (trace_active ||
                (dfu_diag_is_active() && dfu_input_diag_count < 64u)) {
                (void)snprintf(detail, sizeof(detail),
                               "sdl-raw-button-ignored=1 button=%s ordinal=%u "
                               "action=%s instance=%" PRIu32
                               " reason=controller-already-open",
                               dfu_input_button_name(mapped), button,
                               type == SDL_JOYBUTTONDOWN ? "DOWN" : "UP",
                               instance);
                dfu_input_diag(detail);
            }
            if (trace_active)
                dfu_automated_input_trace_event("SDL", "joystick-button-ignored",
                                            detail);
            return;
        }
        if (decision == DFU_INPUT_BUTTON_ACCEPTED) {
#if defined(DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD)
            if (mapped >= 0 &&
                dfu_input_profile_note_logical_button(
                    mapped, type == SDL_JOYBUTTONDOWN))
                return;
            if (!dfu_input_profile_active && mapped >= 0 &&
                dfu_input_fn_companion(
                                  mapped, type == SDL_JOYBUTTONDOWN))
                return;
#else
            if (mapped >= 0 &&
                dfu_input_fn_companion(mapped, type == SDL_JOYBUTTONDOWN))
                return;
#endif
            char detail[160];

            dfu_automated_input_phase11_note_raw_button(
                (int)button, (int)instance,
                type == SDL_JOYBUTTONDOWN, 0, 1);
            int trace_active = dfu_automated_input_trace_active();
            if (trace_active ||
                (dfu_diag_is_active() && dfu_input_diag_count < 64u)) {
                (void)snprintf(detail, sizeof(detail),
                               "sdl-raw-button=1 button=%s ordinal=%u action=%s "
                               "instance=%" PRIu32,
                               dfu_input_button_name(mapped), button,
                               type == SDL_JOYBUTTONDOWN ? "DOWN" : "UP",
                               instance);
                dfu_input_diag(detail);
            }
            if (trace_active)
                dfu_automated_input_trace_event("SDL", "joystick-button",
                                            detail);
            if (mapped >= 0)
                dfu_input_route_button(
                    mapped, type == SDL_JOYBUTTONDOWN, "SDL_JOYSTICK");
        }
        return;
    }
    if (type == SDL_CONTROLLERAXISMOTION || type == SDL_JOYAXISMOTION) {
        if (!sdl_input_controller && !sdl_input_joystick)
            return;
        uint32_t instance = 0;

        memcpy(&instance, event->bytes + 8, sizeof(instance));
        if (dfu_input_selected_instance() >= 0 &&
            (int)instance != dfu_input_selected_instance())
            return;
        axis = event->bytes[12];
        memcpy(&value, event->bytes + 14, sizeof(value));
        if (axis < 6u)
            dfu_input_set_axis(axis, value,
                               type == SDL_CONTROLLERAXISMOTION
                                   ? "SDL_CONTROLLER_EVENT"
                                   : "SDL_JOYSTICK_EVENT");
        return;
    }
    if (type == SDL_CONTROLLERDEVICEADDED || type == SDL_JOYDEVICEADDED)
        (void)dfu_input_open_controller();
}

static unsigned dfu_surface_probe_polls;
static int dfu_surface_probe_done;
static int dfu_resolution_ladder_done;
static int dfu_resolution_ladder_panel_width;
static int dfu_resolution_ladder_panel_height;
static unsigned dfu_resolution_ladder_attempts;
static unsigned dfu_resolution_ladder_wait_polls;

#define DFU_RESOLUTION_LADDER_RETRY_POLLS 30u
#define DFU_RESOLUTION_LADDER_MAX_ATTEMPTS 20u

/* The owner builds its resolution ladder from the render size, which collapses
 * the list whenever the game renders below the panel.  The panel bounds are
 * only known from the live drawable, so the measurement is taken after the
 * surface probe and retried for a while in case the owner UI is not up yet. */
static void dfu_input_widen_resolution_ladder(void)
{
    if (!dfu_surface_probe_done || dfu_resolution_ladder_done)
        return;
    if (dfu_resolution_ladder_attempts > 0u &&
        ++dfu_resolution_ladder_wait_polls <
            DFU_RESOLUTION_LADDER_RETRY_POLLS)
        return;
    dfu_resolution_ladder_wait_polls = 0;
    ++dfu_resolution_ladder_attempts;
    if (dfu_resolution_ladder_panel_width > 0 &&
        dfu_resolution_ladder_panel_height > 0 &&
        dfu_osk_widen_resolution_ladder(dfu_input_osk,
                                        dfu_resolution_ladder_panel_width,
                                        dfu_resolution_ladder_panel_height)) {
        dfu_resolution_ladder_done = 1;
        return;
    }
    if (dfu_resolution_ladder_attempts < DFU_RESOLUTION_LADDER_MAX_ATTEMPTS)
        return;
    dfu_resolution_ladder_done = 1;
    fprintf(stderr, "[RESOLUTION] panel=%dx%d ladder=unavailable\n",
            dfu_resolution_ladder_panel_width,
            dfu_resolution_ladder_panel_height);
}

static int dfu_input_poll(void)
{
    int pointer_mode;
    int automated_scripted_changed;
    dfu_automated_input_vector automated_vector;
    uint64_t now_ns = 0;
    uint64_t delta_ns = 0;
    uint64_t poll_sequence;
#if defined(DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD)
    unsigned profile_sync_events;
#endif
    if (!dfu_input_active)
        return 0;
    dfu_input_reconcile_after_osk();
    now_ns = dfu_graphics_monotonic_nanos();
#if defined(DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD)
    profile_sync_events = dfu_controller_profile_sync_poll(
        &dfu_input_profile_sync, now_ns);
    if ((profile_sync_events &
         DFU_CONTROLLER_PROFILE_SYNC_CAPTURE_STARTED) != 0u) {
        /* The controller button that opened capture may already have pressed
         * a mapped Unity action. Balance it before capture consumes the
         * corresponding release, then restore the same mapping. */
        dfu_controller_profile_input_reset(&dfu_input_profile_input);
        dfu_controller_profile_input_init(
            &dfu_input_profile_input, &dfu_input_controller_profile,
            dfu_input_profile_action_dispatch, NULL);
    }
    if ((profile_sync_events &
         DFU_CONTROLLER_PROFILE_SYNC_APPLY_REQUESTED) != 0u &&
        dfu_input_controller_profile_directory[0]) {
        dfu_controller_profile_load_status sync_status =
            dfu_controller_profile_sync_apply(
                dfu_input_controller_profile_directory,
                &dfu_input_controller_profile, &dfu_input_profile_input,
                dfu_input_profile_action_dispatch, NULL,
                &dfu_input_profile_active);
        (void)dfu_controller_profile_sync_ack_apply(
            &dfu_input_profile_sync, sync_status,
            &dfu_input_controller_profile);
        dfu_input_failure_diagnostics_log(
            "controller-profile-sync state=applied id=%s load=%s active=%d",
            dfu_input_controller_profile.id,
            sync_status == DFU_CONTROLLER_PROFILE_LOADED ? "loaded"
                                                        : "default-fallback",
            dfu_input_profile_active);
    }
    dfu_exit_gesture_tick(&dfu_input_exit_gesture, now_ns);
    if (dfu_input_profile_active &&
        !dfu_controller_profile_sync_is_capturing(&dfu_input_profile_sync))
        dfu_controller_profile_input_tick(&dfu_input_profile_input, now_ns);
#endif
    if (dfu_input_osk && dfu_osk_is_visible(dfu_input_osk)) {
        /* A visible console or OSK owns gameplay input, but the service chords
         * on L2 still need the trigger axes.  Without this sample the console
         * could only be closed with a button, never with its own chord. */
        if (sdl_input_controller && sdl_game_controller_get_axis_pointer) {
            int16_t raw = sdl_game_controller_get_axis_pointer(
                sdl_input_controller, (int)DFU_EXIT_GESTURE_AXIS_L2);

            dfu_input_service_trigger_axis(
                DFU_EXIT_GESTURE_AXIS_L2, dfu_input_contract_axis(raw, 1));
            raw = sdl_game_controller_get_axis_pointer(sdl_input_controller, 5);
            dfu_input_service_trigger_axis(5u,
                                           dfu_input_contract_axis(raw, 1));
        }
        dfu_input_poll_console_scroll_axis();
        dfu_input_suppress_for_osk();
        /* The modal branch returns before the normal FN poll. Without this
         * sample the POLL source stays at its last held value for the whole
         * console session, so FN appears stuck and Up/Down are claimed as
         * console-history buttons instead of reaching the OSK. */
        if (sdl_input_controller && sdl_game_controller_get_button_pointer) {
            int fn_down = sdl_game_controller_get_button_pointer(
                              sdl_input_controller,
                              (int)DFU_INPUT_SDL_CONTROLLER_FN) != 0;

            (void)dfu_fn_service_handle_fn_source(
                &dfu_input_fn_service, DFU_FN_SERVICE_SOURCE_POLL, fn_down);
        }
        return 0;
    }
    /* One-shot measurement a few seconds in: the screen the game believes it
     * has versus the resolution it renders and the window it is shown in.  A
     * resolution-related input problem can then be read straight from the log
     * instead of being inferred. */
    if (!dfu_surface_probe_done && ++dfu_surface_probe_polls >= 120u) {
        int surface_width = 0;
        int surface_height = 0;
        int guest_width = 0;
        int guest_height = 0;
        int have_surface =
            dfu_input_osk &&
            dfu_osk_get_ui_surface_contract(dfu_input_osk, &surface_width,
                                            &surface_height);
        int have_guest =
            dfu_input_guest_size(&guest_width, &guest_height);

        fprintf(stderr,
                "[SURFACE] ascreen=%dx%d available=%d guest=%dx%d available=%d "
                "window=%dx%d drawable=%dx%d\n",
                surface_width, surface_height, have_surface, guest_width,
                guest_height, have_guest, sdl_window_width, sdl_window_height,
                sdl_drawable_width, sdl_drawable_height);
        dfu_surface_probe_done = 1;
        dfu_resolution_ladder_panel_width =
            sdl_drawable_width > 0 ? sdl_drawable_width : sdl_window_width;
        dfu_resolution_ladder_panel_height =
            sdl_drawable_height > 0 ? sdl_drawable_height : sdl_window_height;
    }
    dfu_input_widen_resolution_ladder();
    dfu_input_update_event_geometry();
    pointer_mode = dfu_input_pointer_mode;
    poll_sequence = ++dfu_input_poll_sequence;
    automated_scripted_changed = dfu_automated_input_poll(
        now_ns, &automated_vector, NULL, NULL);
    if (automated_scripted_changed < 0)
        return -1;
    if (automated_scripted_changed > 0) {
        for (unsigned axis = 0; axis < DFU_INPUT_CONTRACT_AXIS_COUNT;
             ++axis)
            dfu_input_set_axis(axis, automated_vector.axes[axis],
                               "AUTOMATED_POLL");
    }
    if (dfu_automated_input_manual_handoff_pending()) {
        /* The synthetic vector is already neutralized by the poll result;
         * release the Android-side state, close its SDL handle, destroy the
         * uinput node, and only then select the physical GO-Super pad. */
        dfu_input_release_active_state();
        dfu_input_close_controller();
        if (dfu_automated_input_finish_manual_handoff() != 0 ||
            dfu_input_open_controller() <= 0)
            return -1;
        dfu_automated_input_diag(
            "manual-race-input=physical-only source=GO-Super-Gamepad");
    }
    if (pointer_mode)
        dfu_input_update_pointer_geometry();
    if (sdl_game_controller_update_pointer)
        sdl_game_controller_update_pointer();
    if (sdl_joystick_update_pointer)
        sdl_joystick_update_pointer();
    if (!sdl_input_controller && !sdl_input_joystick &&
        dfu_input_open_controller() < 0)
        return -1;
#if defined(DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME)
    if (!dfu_controller_settings_is_open(
            &dfu_input_controller_settings) &&
        sdl_input_controller && sdl_game_controller_get_axis_pointer) {
        int16_t l2_raw = sdl_game_controller_get_axis_pointer(
            sdl_input_controller, (int)DFU_EXIT_GESTURE_AXIS_L2);
        dfu_exit_gesture_note_l2(
            &dfu_input_exit_gesture,
            dfu_input_contract_axis(l2_raw, 1) > 0.0f, now_ns);
    }
#endif
    if (sdl_input_controller && sdl_game_controller_get_button_pointer) {
        static const int controller_buttons[DFU_INPUT_BUTTON_COUNT] = {
            0, 1, 2, 3, 9, 10, 4, 6, 7, 8, 11, 12, 13, 14, -1, -1,
        };
        /* Knulli's kernel reports the GO-Super face buttons mirrored; swapping
         * the first four ordinals restores A/B and X/Y there. */
        static const int controller_buttons_swapped[DFU_INPUT_BUTTON_COUNT] = {
            1, 0, 3, 2, 9, 10, 4, 6, 7, 8, 11, 12, 13, 14, -1, -1,
        };
        const int *button_ordinals =
            dfu_input_face_swap_enabled() ? controller_buttons_swapped
                                          : controller_buttons;
        int button_count = pointer_mode ? 2 : DFU_INPUT_BUTTON_COUNT;
        int phase13_initial = !dfu_input_phase13_polled_buttons_valid;
        int fn_down = sdl_game_controller_get_button_pointer(
                          sdl_input_controller,
                          (int)DFU_INPUT_SDL_CONTROLLER_FN) != 0;
#if defined(DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD)
        if (!dfu_input_profile_note_fn(fn_down, now_ns))
            (void)dfu_fn_service_handle_fn_source(
                &dfu_input_fn_service, DFU_FN_SERVICE_SOURCE_POLL, fn_down);
#else
        (void)dfu_fn_service_handle_fn_source(
            &dfu_input_fn_service, DFU_FN_SERVICE_SOURCE_POLL, fn_down);
#endif
        for (int button = 0; button < button_count; ++button) {
            int mapped = button_ordinals[button];
            if (mapped >= 0) {
                int down = sdl_game_controller_get_button_pointer(
                               sdl_input_controller, mapped) != 0;

                if (dfu_phase26_mapping_armed() &&
                    (!dfu_phase26_polled_buttons_valid ||
                     dfu_phase26_polled_buttons[button] != (unsigned char)down)) {
                    char detail[256];

                    (void)snprintf(
                        detail, sizeof(detail),
                        "sdl-logical-poll kind=button logical=%s ordinal=%d "
                        "action=%s duplicate=no",
                        dfu_input_button_name(button), mapped,
                        down ? "DOWN" : "UP");
                    dfu_phase26_mapping_emit(detail);
                    dfu_phase26_polled_buttons[button] = (unsigned char)down;
                }

                if (button <= DFU_INPUT_BUTTON_B) {
                    if ((phase13_initial && down) ||
                        dfu_input_phase13_polled_buttons[button] != down) {
                        dfu_input_phase13_observe_polled_button(
                            button, mapped, down, phase13_initial);
                        dfu_input_phase13_polled_buttons[button] = down;
                    }
                }
                dfu_input_set_button(
                    button, down);
            }
        }
        dfu_input_phase13_polled_buttons_valid = 1;
        dfu_phase26_polled_buttons_valid = 1;
        if (sdl_game_controller_get_axis_pointer) {
            for (unsigned axis = 0; axis < 6u; ++axis) {
                int16_t raw = sdl_game_controller_get_axis_pointer(
                    sdl_input_controller, (int)axis);

                if (dfu_phase26_mapping_armed() &&
                    (!dfu_phase26_polled_axes_valid[axis] ||
                     dfu_phase26_polled_axes[axis] != raw)) {
                    char detail[320];

                    (void)snprintf(
                        detail, sizeof(detail),
                        "sdl-logical-poll kind=axis logical=%s ordinal=%u "
                        "raw=%d normalized=%.4f duplicate=no",
                        dfu_input_controller_axis_name(axis), axis, (int)raw,
                        (double)dfu_input_contract_axis(raw, axis >= 4u));
                    dfu_phase26_mapping_emit(detail);
                    dfu_phase26_polled_axes[axis] = raw;
                    dfu_phase26_polled_axes_valid[axis] = 1u;
                }
                dfu_input_set_axis(axis, raw, "SDL_GAMECONTROLLER_POLL");
            }
        }
    }
    /* The established frame loop pumps input once before and once after each
     * nativeRender call.  D-pad deadlines may be checked at both pumps, but a
     * held Automap action must match the managed owner Update cadence: once
     * per guest frame, on the pre-render pump. */
    dfu_ui_snap_tick_frame(&dfu_input_ui_snap, now_ns,
                           (dfu_input_poll_sequence & 1u) != 0u);
    dfu_input_sync_travel_map_state();
    {
        /* Leaving VID playback is a window boundary the key fences cannot
         * see: a release claimed during the pop would leave the guest key
         * held into gameplay.  Flush latched guest keys and re-send the
         * current motion once; genuinely held inputs are re-sampled by the
         * next poll. */
        int vid_active = dfu_ui_snap_vid_player_active(&dfu_input_ui_snap);

        if (dfu_input_vid_player_was_active && !vid_active) {
            for (unsigned button = 0; button < DFU_INPUT_BUTTON_COUNT; ++button)
                if ((dfu_input_guest_buttons_down & (1u << button)) &&
                    (int)button != dfu_input_modal_close_button)
                    dfu_input_inject_key((int)button, 0);
            if (!dfu_input_pointer_mode)
                dfu_input_inject_motion();
        }
        dfu_input_vid_player_was_active = vid_active;
    }
    if (dfu_automated_input_requested() &&
        dfu_input_automated_selected_index >= 0 && now_ns != 0u) {
        dfu_automated_input_note_sdl_sample(
            now_ns, poll_sequence, (int)dfu_input_raw_axes[0],
            (int)dfu_input_raw_axes[1], dfu_input_state.axes[0],
            dfu_input_state.axes[1], dfu_input_automated_selected_index,
            dfu_input_automated_selected_instance);
    }
    dfu_input_poll_diag(poll_sequence, pointer_mode);
    if (pointer_mode) {
        /* This function is reached from the existing render-thread event
         * pump (twice per successful guest frame in the bounded loop).  The
         * pointer remains render-thread owned; only its movement integration
         * is time based so a second poll cannot double the speed. */
        if (now_ns != 0u) {
            if (dfu_input_pointer_last_update_ns != 0u &&
                now_ns > dfu_input_pointer_last_update_ns)
                delta_ns = now_ns - dfu_input_pointer_last_update_ns;
            dfu_input_pointer_last_update_ns = now_ns;
        } else {
            dfu_input_pointer_last_update_ns = 0;
        }
        if (dfu_pointer_apply_stick_delta(
                &dfu_input_pointer, dfu_input_state.axes[0],
                dfu_input_state.axes[1], DFU_POINTER_PIXELS_PER_SECOND,
                delta_ns)) {
            dfu_input_pointer_publish();
            dfu_input_inject_pointer(2, dfu_input_pointer_button_down ? 1 : 0);
        }
        dfu_input_pointer_test();
        return 0;
    }
#if defined(DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME)
    if (dfu_controller_settings_is_open(&dfu_input_controller_settings))
        return 0;
#endif
    if (dfu_input_contract_motion_due(
            dfu_input_state.sequence, dfu_input_last_motion_sequence,
            poll_sequence, dfu_input_last_motion_poll_sequence)) {
        dfu_input_inject_motion();
        dfu_input_last_motion_sequence = dfu_input_state.sequence;
        dfu_input_last_motion_poll_sequence = poll_sequence;
    }
    return 0;
}

/* SDL only knows the pads that were compiled into its built-in database. A pad
 * that is missing there still opens, but its buttons follow the raw ordinal
 * order, which is how a foreign gamepad ends up with A and B swapped or a dead
 * D-pad. The port ships the community database and points DFU_GAMECONTROLLERDB
 * at it; adding it before the first open is what makes those pads behave. */
static void dfu_input_load_controller_database(void)
{
    const char *path = getenv("DFU_GAMECONTROLLERDB");
    if (!path || !path[0]) {
        dfu_input_failure_diagnostics_log(
            "gamecontrollerdb=unset; using the SDL built-in mapping database only");
        return;
    }
    if (!sdl_game_controller_add_mappings_pointer) {
        dfu_input_failure_diagnostics_log(
            "gamecontrollerdb=skipped reason=SDL-entrypoint-missing path=%s", path);
        return;
    }
    FILE *probe = fopen(path, "r");
    if (!probe) {
        dfu_input_failure_diagnostics_log("gamecontrollerdb=missing path=%s", path);
        return;
    }
    fclose(probe);
    int added = sdl_game_controller_add_mappings_pointer(path);
    dfu_input_failure_diagnostics_log("gamecontrollerdb=%s mappings=%d", path, added);
}

static void dfu_input_initialize_sdl(void)
{    const char *setting = getenv("DFU_INPUT_BRIDGE");
    const char *mode = getenv("DFU_INPUT_MODE");
    const char *publication = getenv("DFU_INPUT_GAMEPAD_PUBLICATION");
#if defined(DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD)
    const char *profile_directory = getenv("DFU_CONTROLLER_PROFILE_DIR");
#endif
    dfu_input_policy policy;
#if defined(DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD)
    dfu_controller_profile default_profile;
    dfu_controller_profile_load_status profile_status;
#endif
    unsigned was_initialized;
    int init_result;
    unsigned after_initialized;
    dfu_fn_service_callbacks fn_callbacks = {
        dfu_input_fn_dispatch, NULL,
    };
    dfu_exit_gesture_callbacks exit_callbacks = {
        dfu_input_dispatch_normal_button,
        dfu_input_exit_request,
        NULL,
    };
    const char *input_probe = getenv("DFU_INPUT_OBSERVATION_PROBE");
    const char *owner_input_probe = getenv("DFU_OWNER_INPUT_PROBE");

    if (dfu_input_active)
        return;
    sdl_input_diag_active = dfu_input_failure_diagnostics_active();
    dfu_input_failure_diagnostics_log(
        "family selected=%s",
        getenv("DFU_PREPARED_FAMILY") ? getenv("DFU_PREPARED_FAMILY")
                                      : "unavailable");
    if (!input_probe || strcmp(input_probe, "1") != 0)
        dfu_input_failure_diagnostics_log(
            "hook name=OwnerInputObservation state=not-requested "
            "address=unresolved guard=not-run install=not-run");
    if (!owner_input_probe || strcmp(owner_input_probe, "1") != 0)
        dfu_input_failure_diagnostics_log(
            "hook name=OwnerInputProbe state=not-requested "
            "address=unresolved guard=not-run install=not-run");
    dfu_fn_service_init(&dfu_input_fn_service, &fn_callbacks);
    dfu_exit_gesture_init(&dfu_input_exit_gesture, &exit_callbacks);
#if defined(DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD)
    profile_status = dfu_controller_profile_load_selected(
        profile_directory, &dfu_input_controller_profile);
    dfu_controller_profile_default(&default_profile);
    dfu_input_profile_active = !dfu_controller_profile_bindings_equal(
        &dfu_input_controller_profile, &default_profile);
    dfu_controller_profile_input_init(
        &dfu_input_profile_input, &dfu_input_controller_profile,
        dfu_input_profile_action_dispatch, NULL);
    dfu_controller_profile_sync_deinit(&dfu_input_profile_sync);
    dfu_input_controller_profile_directory[0] = '\0';
    if (profile_directory && *profile_directory &&
        strlen(profile_directory) <
            sizeof(dfu_input_controller_profile_directory)) {
        memcpy(dfu_input_controller_profile_directory, profile_directory,
               strlen(profile_directory) + 1u);
        if (dfu_controller_profile_sync_init(&dfu_input_profile_sync,
                                             profile_directory) != 0)
            dfu_input_failure_diagnostics_log(
                "controller-profile-sync state=unavailable reason=watch-init");
    } else if (profile_directory && *profile_directory) {
        dfu_input_failure_diagnostics_log(
            "controller-profile-sync state=unavailable reason=directory-too-long");
    }
    if (profile_status != DFU_CONTROLLER_PROFILE_LOADED ||
        dfu_input_profile_active) {
        dfu_input_failure_diagnostics_log(
            "controller-profile id=%s state=%s directory=%s",
            dfu_input_controller_profile.id,
            profile_status == DFU_CONTROLLER_PROFILE_LOADED
                ? (dfu_input_profile_active ? "loaded-custom" : "loaded-default")
                : "default-fallback",
            profile_directory && *profile_directory ? profile_directory
                                                     : "unavailable");
    }
#endif
    if (setting && strcmp(setting, "0") == 0) {
        dfu_input_failure_diagnostics_log(
            "controller-adapter state=disabled reason=DFU_INPUT_BRIDGE");
        return;
    }
    if (dfu_input_policy_resolve(mode, publication, &policy) != 0) {
        dfu_input_failure_diagnostics_log(
            "controller-adapter state=disabled reason=input-policy-invalid");
        return;
    }
    if (!sdl_init_subsystem_pointer ||
        !sdl_game_controller_event_state_pointer ||
        !sdl_joystick_event_state_pointer || !sdl_num_joysticks_pointer) {
        dfu_input_failure_diagnostics_log(
            "controller-adapter state=disabled "
            "reason=SDL-entrypoint-missing");
        return;
    }
    was_initialized = sdl_was_init_pointer
                          ? (unsigned)sdl_was_init_pointer(
                                SDL_INIT_EVENTS | SDL_INIT_GAMECONTROLLER |
                                SDL_INIT_JOYSTICK)
                          : 0u;
    if (dfu_automated_input_requested()) {
        char detail[280];
        (void)snprintf(
            detail, sizeof(detail),
            "sdl-init-before events=%d joystick=%d gamecontroller=%d "
            "uinput-node=%s",
            (was_initialized & SDL_INIT_EVENTS) != 0,
            (was_initialized & SDL_INIT_JOYSTICK) != 0,
            (was_initialized & SDL_INIT_GAMECONTROLLER) != 0,
            dfu_automated_input_linux_node_present() ? "present" : "absent");
        dfu_automated_input_diag(detail);
    }
    init_result = sdl_init_subsystem_pointer(
        SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK);
    after_initialized = sdl_was_init_pointer
                            ? (unsigned)sdl_was_init_pointer(
                                  SDL_INIT_EVENTS | SDL_INIT_GAMECONTROLLER |
                                  SDL_INIT_JOYSTICK)
                            : 0u;
    if (dfu_automated_input_requested()) {
        char detail[320];
        (void)snprintf(
            detail, sizeof(detail),
            "sdl-init-after requested=joystick,gamecontroller result=%u "
            "events=%d joystick=%d gamecontroller=%d uinput-node=%s",
            init_result, (after_initialized & SDL_INIT_EVENTS) != 0,
            (after_initialized & SDL_INIT_JOYSTICK) != 0,
            (after_initialized & SDL_INIT_GAMECONTROLLER) != 0,
            dfu_automated_input_linux_node_present() ? "present" : "absent");
        dfu_automated_input_diag(detail);
    }
    dfu_input_failure_diagnostics_log(
        "SDL-init requested=gamecontroller,joystick result=%d events=%d "
        "joystick=%d gamecontroller=%d",
        init_result, (after_initialized & SDL_INIT_EVENTS) != 0,
        (after_initialized & SDL_INIT_JOYSTICK) != 0,
        (after_initialized & SDL_INIT_GAMECONTROLLER) != 0);
    if (init_result != 0)
        return;
    /* Each successful InitSubSystem acquires our own references, even when
     * video/another owner already initialized events, joystick or controller. */
    sdl_input_initialized_by_loader = 1;
    (void)sdl_game_controller_event_state_pointer(SDL_ENABLE);
    (void)sdl_joystick_event_state_pointer(SDL_ENABLE);
    dfu_input_load_controller_database();
    dfu_ui_activation_init(&dfu_input_ui_activation);
    dfu_input_ui_activation_x = 0.0f;
    dfu_input_ui_activation_y = 0.0f;
    dfu_input_pointer_button_down = 0;
    dfu_input_pointer_mode = policy.pointer_mode;
    dfu_ui_snap_set_controller_mode(&dfu_input_ui_snap,
                                    !dfu_input_pointer_mode
#if defined(DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME)
                                    && !dfu_input_optimization_manager_owns_interface
#endif
                                    );
    dfu_input_publish_devices = policy.publish_devices;
    dfu_input_event_device = policy.event_device;
    dfu_input_active = 1;
    dfu_input_failure_diagnostics_log(
        "controller-adapter state=enabled mode=%s publication=%d "
        "event-device=%d",
        dfu_input_pointer_mode ? "pointer" : "gamepad",
        dfu_input_publish_devices, dfu_input_event_device);
    if (dfu_input_pointer_mode)
        dfu_input_diag("mode=pointer input-device-publication=off");
    else
        dfu_input_diag(
            dfu_input_publish_devices
                ? "mode=gamepad input-device-publication=on input-event-device=on"
                : "mode=gamepad input-device-publication=off input-event-device=on");
    dfu_jni_set_input_enabled(dfu_input_publish_devices);
    dfu_jni_set_input_event_device_enabled(dfu_input_event_device);
    dfu_input_open_controller();
}

/* Guest input preparation runs at the first event pump rather than at surface
 * creation.  The splash process creates a window and presents, but never
 * pumps events, so it no longer creates the automated-input uinput source or
 * opens controllers it will never read. */
static int dfu_input_prepare_state;

static void dfu_input_prepare_once(void)
{
    if (dfu_input_prepare_state != 0)
        return;
    if (dfu_automated_input_prepare() != 0) {
        dfu_input_prepare_state = -1;
        dfu_input_failure_diagnostics_log(
            "input-prepare state=failed source=automated-input "
            "action=continue-without-input");
        return;
    }
    dfu_input_initialize_sdl();
    dfu_input_prepare_state = 1;
}

static void dfu_input_shutdown(void)
{
    dfu_input_release_ui_pointer_activation();
#if defined(DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD)
    if (dfu_input_profile_active)
        dfu_controller_profile_input_reset(&dfu_input_profile_input);
#endif
    if (dfu_input_osk) {
        dfu_osk_force_close(dfu_input_osk);
        dfu_osk_clear_console_release_fences(dfu_input_osk);
    }
#if defined(DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME)
    dfu_controller_settings_reset_transport();
    dfu_controller_settings_init(&dfu_input_controller_settings);
#endif
    dfu_input_release_active_state();
    dfu_input_close_controller();
    dfu_phase26_mapping_reset();
    dfu_input_env = NULL;
    dfu_input_player = NULL;
    dfu_input_inject = NULL;
    dfu_input_contract_reset(&dfu_input_state);
    memset(dfu_input_raw_axes, 0, sizeof(dfu_input_raw_axes));
    memset(dfu_input_physical_left_axes, 0,
           sizeof(dfu_input_physical_left_axes));
    dfu_input_travel_cursor_owned = 0;
    dfu_input_travel_physical_r1_down = 0;
    dfu_input_travel_pan_key_down = 0;
    dfu_input_last_motion_sequence = 0;
    dfu_input_last_motion_poll_sequence = 0;
    dfu_input_sample_sequence = 0;
    dfu_input_poll_sequence = 0;
    dfu_input_poll_diag_count = 0;
    dfu_input_automated_enumerated_diag = 0;
    dfu_input_automated_selected_diag = 0;
    dfu_input_automated_opened_diag = 0;
    dfu_input_pointer_mode = 0;
    dfu_input_publish_devices = 0;
    dfu_input_event_device = 0;
    dfu_input_pointer_initialized = 0;
    dfu_input_pointer_test_done = 0;
    dfu_input_prepare_state = 0;
    dfu_input_pointer_button_down = 0;
    dfu_input_ui_activation_x = 0.0f;
    dfu_input_ui_activation_y = 0.0f;
    dfu_ui_activation_init(&dfu_input_ui_activation);
    dfu_input_pointer_last_update_ns = 0;
    dfu_input_pointer_contract_diag = -1;
    dfu_input_pointer_activation_diag_count = 0;
    memset(&dfu_input_activation_geometry, 0,
           sizeof(dfu_input_activation_geometry));
    memset(dfu_input_live_viewport, 0, sizeof(dfu_input_live_viewport));
    dfu_input_live_viewport_valid = 0;
    dfu_input_diag_count = 0;
    dfu_input_button_diag_count = 0;
    dfu_input_key_diag_count = 0;
    dfu_input_console_scroll_diag_count = 0;
    dfu_input_guest_buttons_down = 0;
    dfu_input_guest_motion_active = 0;
    dfu_input_osk_deferred_buttons = 0;
    dfu_input_osk_deferred_motion = 0;
    dfu_input_osk_suppressed = 0;
    dfu_input_active = 0;
    dfu_input_osk = NULL;
    dfu_fn_service_reset(&dfu_input_fn_service);
    dfu_fn_history_owned_mask = 0u;
    dfu_input_modal_close_button = -1;
#if defined(DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD)
    dfu_input_profile_active = 0;
    dfu_controller_profile_sync_deinit(&dfu_input_profile_sync);
    dfu_input_controller_profile_directory[0] = '\0';
    memset(&dfu_input_profile_input, 0, sizeof(dfu_input_profile_input));
    memset(&dfu_input_controller_profile, 0,
           sizeof(dfu_input_controller_profile));
#endif
    dfu_perf_observatory_set_dashboard_visible(0);
    dfu_performance_osd_reset(&dfu_input_performance);
    dfu_ui_snap_reset(&dfu_input_ui_snap);
    dfu_jni_set_input_enabled(0);
    dfu_jni_set_input_event_device_enabled(0);
}

void dfu_graphics_set_input_target(void *env, void *player)
{
    dfu_input_env = env;
    dfu_input_player = player;
    dfu_input_inject = NULL;
}

void dfu_graphics_set_osk_state(dfu_osk *state)
{
    dfu_input_osk = state;
    dfu_ui_snap_bind(&dfu_input_ui_snap, state);
}

void dfu_graphics_set_optimization_manager_open(
    dfu_graphics_optimization_manager_open_fn open)
{
    dfu_input_optimization_manager_open = open;
}

#if defined(DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME)
void dfu_graphics_configure_setup_wizard_gate(
    const nxloader_module *il2cpp, int wait_for_native_render,
    int require_optimization_manager_inactive,
    int nonmodal_controls_entry_disabled)
{
    nxloader_result configure_result;

    dfu_input_setup_gate_waits_for_native_render =
        wait_for_native_render != 0;
    dfu_input_nonmodal_controls_entry_disabled =
        nonmodal_controls_entry_disabled != 0;
    dfu_input_optimization_manager_owns_interface = 0;
    dfu_input_manager_dpad_held_mask = 0u;
    dfu_setup_gate_diag_set_enabled(
        require_optimization_manager_inactive);
    dfu_setup_wizard_gate_init(&dfu_input_setup_wizard_gate);
    dfu_controller_settings_init(&dfu_input_controller_settings);
    dfu_input_setup_options_active = 0;
    dfu_input_setup_suppress_next_swap = 0;
    dfu_input_settings_opening = 0;
    dfu_input_settings_physical_mask = 0u;
    dfu_input_settings_active_axes = 0u;
    dfu_input_settings_axis_release_fence = 0u;
    configure_result = dfu_setup_wizard_gate_configure(
        &dfu_input_setup_wizard_gate, il2cpp,
        require_optimization_manager_inactive);
    if (configure_result != NXLOADER_OK)
        dfu_input_failure_diagnostics_log(
            "controller-settings setup-gate=unavailable fail-closed=1");
    else
        dfu_setup_wizard_gate_set_api_ready(
            &dfu_input_setup_wizard_gate, !wait_for_native_render);
    dfu_setup_gate_diag_readiness(
        configure_result == NXLOADER_OK, wait_for_native_render,
        dfu_input_setup_wizard_gate.api_ready, "gate-configure");
}

void dfu_graphics_note_native_render_ready(void)
{
    dfu_setup_wizard_gate_set_api_ready(&dfu_input_setup_wizard_gate, 1);
    dfu_setup_gate_diag_readiness(
        dfu_input_setup_wizard_gate.configured,
        dfu_input_setup_gate_waits_for_native_render,
        dfu_input_setup_wizard_gate.api_ready, "nativeRender-returned");
}
#endif

int dfu_graphics_automated_input_start(void)
{
    dfu_input_prepare_once();
    return dfu_automated_input_start(dfu_graphics_monotonic_nanos());
}

/* The normal proof images stop at frame 120.  For the observe-only loading
 * run, keep later evidence lightweight: a small grid sampled from the
 * physical drawable region is enough to distinguish a genuinely changing
 * frame from an all-black backbuffer without allocating 1920x1440 images at
 * every 30-second milestone. */
static int dfu_graphics_late_sample_milestone(uint64_t frame)
{
    return frame == 1800 || frame == 3600 || frame == 7200 ||
           frame == 10800 || frame == 18000;
}
static void dfu_graphics_emit_frame_geometry(uint64_t frame,
                                             const int viewport[4],
                                             int capture_width,
                                             int capture_height)
{
    gl_get_integerv_fn get_integerv;
    dfu_sdl_context *bound_context;
    EGLSurface draw_surface = EGL_NO_SURFACE;
    EGLSurface read_surface = EGL_NO_SURFACE;
    EGLint egl_draw_width = -1;
    EGLint egl_draw_height = -1;
    EGLint egl_read_width = -1;
    EGLint egl_read_height = -1;
    int framebuffer = -1;
    int window_width = -1;
    int window_height = -1;
    char detail[512];

    if (!dfu_diag_is_active())
        return;

    get_integerv = (gl_get_integerv_fn)lookup_handle(
        gles_handle, "glGetIntegerv");
    if (get_integerv)
        get_integerv(DFU_GL_FRAMEBUFFER_BINDING, &framebuffer);
    if (sdl_get_window_size_pointer && sdl_window)
        sdl_get_window_size_pointer(sdl_window, &window_width, &window_height);

    bound_context = dfu_live_current_context();
    if (!bound_context)
        bound_context = dfu_live_last_context();
    if (!bound_context) {
        pthread_mutex_lock(&sdl_context_lock);
        bound_context = sdl_window_context;
        pthread_mutex_unlock(&sdl_context_lock);
    }
    if (bound_context) {
        draw_surface = bound_context->draw;
        read_surface = bound_context->read;
        if (draw_surface) {
            (void)dfu_egl_query_surface(display, draw_surface, EGL_WIDTH,
                                         &egl_draw_width);
            (void)dfu_egl_query_surface(display, draw_surface, EGL_HEIGHT,
                                         &egl_draw_height);
        }
        if (read_surface) {
            (void)dfu_egl_query_surface(display, read_surface, EGL_WIDTH,
                                         &egl_read_width);
            (void)dfu_egl_query_surface(display, read_surface, EGL_HEIGHT,
                                         &egl_read_height);
        }
    }

    (void)snprintf(
        detail, sizeof(detail),
        "frame=%" PRIu64 " sdl_window=%dx%d sdl_drawable=%dx%d "
        "egl_draw=%dx%d egl_read=%dx%d gl_viewport=%d,%d,%d,%d "
        "framebuffer=%d capture=%dx%d",
        frame, window_width, window_height, sdl_drawable_width,
        sdl_drawable_height, egl_draw_width, egl_draw_height, egl_read_width,
        egl_read_height, viewport[0], viewport[1], viewport[2], viewport[3],
        framebuffer, capture_width, capture_height);
    dfu_diag_emit("graphics-frame-geometry", detail);
    if (getenv("DFU_PHASE19_BLACK_TRACE") &&
        strcmp(getenv("DFU_PHASE19_BLACK_TRACE"), "1") == 0)
        dfu_automated_input_trace_event("GRAPHICS", "frame-geometry",
                                        detail);
}

static void dfu_graphics_capture_frame(uint64_t frame)
{
    const char *directory;
    char path[1024];
    gl_get_integerv_fn get_integerv;
    gl_pixel_storei_fn pixel_store;
    gl_read_pixels_fn read_pixels;
    int viewport[4] = { 0, 0, 0, 0 };
    int width;
    int height;
    int old_pack = 4;
    unsigned char *rgba;
    unsigned char *row;
    FILE *output;
    int full_capture;
    int late_sample;
    int scalar_only;
    int phase24_mode;
    int phase25_mode;
    int phase26_mode;
    unsigned requested_bits;
    unsigned requested_bit;
    const char *requested_label;
    int phase24_capture;
    int phase25_capture;
    uint64_t nonblack_pixels = 0;
    uint64_t channel_sum = 0;
    unsigned int maximum = 0;
    char temporary_path[sizeof(path)];
    int temporary_fd = -1;
    int write_ok = 1;

    if (dfu_frame_proof_mode < 0) {
        directory = getenv("DFU_FRAME_PROOF_DIR");
        dfu_frame_proof_mode = directory && *directory ? 1 : 0;
    }
    {
        /* Environment is immutable at runtime; these four modes used to cost
         * five getenv walks plus strcmp on every presented frame. */
        static int capture_modes_loaded;
        static int scalar_only_cached;
        static int phase24_cached;
        static int phase25_cached;
        static int phase26_cached;
        if (!capture_modes_loaded)
        {
            const char *value;
            capture_modes_loaded = 1;
            value = getenv("DFU_FRAME_PROOF_SCALAR_ONLY");
            scalar_only_cached = value && strcmp(value, "1") == 0;
            value = getenv("DFU_PHASE24_CAPTURE");
            phase24_cached = value && strcmp(value, "1") == 0;
            value = getenv("DFU_PHASE25_CAPTURE");
            phase25_cached = value && strcmp(value, "1") == 0;
            value = getenv("DFU_PHASE26_MAPPING");
            phase26_cached = value && strcmp(value, "1") == 0;
        }
        scalar_only = scalar_only_cached;
        phase24_mode = phase24_cached;
        phase25_mode = phase25_cached;
        phase26_mode = phase26_cached;
    }
    full_capture = !scalar_only && !phase24_mode && !phase25_mode &&
                   (frame == 1 || frame == 2 || frame == 60 || frame == 120);
    late_sample = dfu_graphics_late_sample_milestone(frame);
    if (scalar_only &&
        (frame == 1 || frame == 2 || frame == 60 || frame == 120 ||
         (frame > 120 && frame <= 6000 && frame % 300 == 0)))
        late_sample = 1;
    requested_bits = __atomic_load_n(&dfu_frame_proof_requests,
                                     __ATOMIC_RELAXED);
    requested_bit = requested_bits & (~requested_bits + 1u);
    requested_label =
        dfu_graphics_frame_proof_label_name(requested_bit);
    phase24_capture = dfu_graphics_phase24_label(requested_label);
    phase25_capture = dfu_graphics_phase25_label(requested_label);
    if (phase26_mode && requested_label &&
        strcmp(requested_label, "phase26-mapping-capture") == 0)
        phase25_capture = 1;
    if (dfu_frame_proof_mode == 0 ||
        (!full_capture && !late_sample && !requested_label))
        return;
    directory = getenv("DFU_FRAME_PROOF_DIR");
    if (!directory || !*directory)
        return;

    get_integerv = (gl_get_integerv_fn)lookup_handle(
        gles_handle, "glGetIntegerv");
    pixel_store = (gl_pixel_storei_fn)lookup_handle(
        gles_handle, "glPixelStorei");
    read_pixels = (gl_read_pixels_fn)lookup_handle(
        gles_handle, "glReadPixels");
    if (!get_integerv || !read_pixels)
        return;
    get_integerv(DFU_GL_VIEWPORT, viewport);
    /* Unity can leave a logical 1920x1440 viewport on a 640x480 EGL/SDL
     * drawable.  The viewport is metadata; proof readbacks must use the
     * validated physical drawable extent. */
    width = sdl_drawable_width;
    height = sdl_drawable_height;
    if (sdl_drawable_width <= 0 || sdl_drawable_height <= 0)
        return;
    if (width <= 0 || height <= 0 || width > 4096 || height > 4096)
        return;

    if (late_sample) {
        const int grid_width = 32;
        const int grid_height = 24;
        const int sample_width =
            sdl_drawable_width > 0 && sdl_drawable_width < width
                ? sdl_drawable_width
                : width;
        const int sample_height =
            sdl_drawable_height > 0 && sdl_drawable_height < height
                ? sdl_drawable_height
                : height;
        unsigned char pixel[4];
        uint64_t nonblack = 0;
        uint64_t channel_sum = 0;
        uint64_t hash = UINT64_C(1469598103934665603);
        unsigned int maximum = 0;

        if (sample_width <= 0 || sample_height <= 0)
            return;
        if (pixel_store) {
            get_integerv(DFU_GL_PACK_ALIGNMENT, &old_pack);
            pixel_store(DFU_GL_PACK_ALIGNMENT, 1);
        }
        for (int grid_y = 0; grid_y < grid_height; ++grid_y) {
            int y = grid_height == 1
                        ? 0
                        : (sample_height - 1) * grid_y / (grid_height - 1);
            for (int grid_x = 0; grid_x < grid_width; ++grid_x) {
                int x = grid_width == 1
                            ? 0
                            : (sample_width - 1) * grid_x /
                                  (grid_width - 1);
                memset(pixel, 0, sizeof(pixel));
                read_pixels(x, y, 1, 1, DFU_GL_RGBA, DFU_GL_UNSIGNED_BYTE,
                            pixel);
                for (size_t channel = 0; channel < 4; ++channel) {
                    channel_sum += pixel[channel];
                    hash ^= pixel[channel];
                    hash *= UINT64_C(1099511628211);
                    if (pixel[channel] > maximum)
                        maximum = pixel[channel];
                }
                if (pixel[0] > 8 || pixel[1] > 8 || pixel[2] > 8)
                    ++nonblack;
            }
        }
        if (pixel_store)
            pixel_store(DFU_GL_PACK_ALIGNMENT, old_pack);
        dfu_graphics_emit_frame_geometry(frame, viewport, sample_width,
                                         sample_height);
        {
            char detail[512];
            (void)snprintf(
                detail, sizeof(detail),
                "frame=%" PRIu64 " sample=%dx%d viewport=%d,%d,%d,%d "
                "samples=%d nonblack=%" PRIu64 " max=%u channel_sum=%" PRIu64
                " hash=0x%016" PRIx64 " timestamp_ns=%" PRIu64,
                frame, sample_width, sample_height, viewport[0], viewport[1],
                viewport[2], viewport[3], grid_width * grid_height, nonblack,
                maximum, channel_sum, hash, dfu_graphics_monotonic_nanos());
            dfu_diag_emit("graphics-frame-sample", detail);
            if (getenv("DFU_PHASE19_BLACK_TRACE") &&
                strcmp(getenv("DFU_PHASE19_BLACK_TRACE"), "1") == 0)
                dfu_automated_input_trace_event("GRAPHICS", "frame-sample",
                                                detail);
        }
        return;
    }

    dfu_graphics_emit_frame_geometry(frame, viewport, width, height);
    rgba = malloc((size_t)width * (size_t)height * 4u);
    row = malloc((size_t)width * 3u);
    if (!rgba || !row) {
        free(row);
        free(rgba);
        return;
    }
    if (pixel_store) {
        get_integerv(DFU_GL_PACK_ALIGNMENT, &old_pack);
        pixel_store(DFU_GL_PACK_ALIGNMENT, 1);
    }
    read_pixels(0, 0, width, height, DFU_GL_RGBA, DFU_GL_UNSIGNED_BYTE,
                rgba);
    if (pixel_store)
        pixel_store(DFU_GL_PACK_ALIGNMENT, old_pack);

    if (phase24_capture || phase25_capture) {
        size_t pixel_count = (size_t)width * (size_t)height;
        for (size_t index = 0; index < pixel_count; ++index) {
            const unsigned char *pixel = rgba + index * 4u;
            for (size_t channel = 0; channel < 3u; ++channel) {
                channel_sum += pixel[channel];
                if (pixel[channel] > maximum)
                    maximum = pixel[channel];
            }
            if (pixel[0] > 8 || pixel[1] > 8 || pixel[2] > 8)
                ++nonblack_pixels;
        }
    }

    if (requested_label)
        (void)snprintf(path, sizeof(path), "%s/%s-frame-%03" PRIu64 ".ppm",
                       directory, requested_label, frame);
    else
        (void)snprintf(path, sizeof(path), "%s/frame-%03" PRIu64 ".ppm",
                       directory, frame);
    if (snprintf(temporary_path, sizeof(temporary_path), "%s.tmp.XXXXXX",
                 path) >= (int)sizeof(temporary_path)) {
        free(row);
        free(rgba);
        return;
    }
    temporary_fd = mkstemp(temporary_path);
    output = temporary_fd >= 0 ? fdopen(temporary_fd, "wb") : NULL;
    if (output) {
        int y;
        if (fprintf(output, "P6\n%d %d\n255\n", width, height) < 0)
            write_ok = 0;
        for (y = height - 1; y >= 0; --y) {
            int x;
            const unsigned char *source =
                rgba + (size_t)y * (size_t)width * 4u;
            for (x = 0; x < width; ++x) {
                row[(size_t)x * 3u + 0u] = source[(size_t)x * 4u + 0u];
                row[(size_t)x * 3u + 1u] = source[(size_t)x * 4u + 1u];
                row[(size_t)x * 3u + 2u] = source[(size_t)x * 4u + 2u];
            }
            if (write_ok &&
                fwrite(row, 3u, (size_t)width, output) != (size_t)width)
                write_ok = 0;
        }
        if (write_ok && fflush(output) != 0)
            write_ok = 0;
        if (write_ok && fsync(fileno(output)) != 0)
            write_ok = 0;
        if (fclose(output) != 0)
            write_ok = 0;
        output = NULL;
        if (!write_ok || rename(temporary_path, path) != 0) {
            (void)unlink(temporary_path);
            if (dfu_diag_is_active())
                dfu_diag_emit("graphics-frame-proof",
                              "capture-write=failed atomic=1");
        } else if (requested_bit) {
            (void)__atomic_fetch_and(&dfu_frame_proof_requests,
                                     ~requested_bit, __ATOMIC_RELAXED);
            if (dfu_diag_is_active()) {
                char detail[1600];
                if (phase24_capture) {
                    uint64_t timestamp_ns = dfu_graphics_monotonic_nanos();
                    uint64_t elapsed_ns =
                        phase24_pop_barrier_seen &&
                                timestamp_ns >= phase24_pop_timestamp_ns
                            ? timestamp_ns - phase24_pop_timestamp_ns
                            : 0;
                    (void)snprintf(
                        detail, sizeof(detail),
                        "label=%s frame=%" PRIu64 " path=%s"
                        " timestamp_ns=%" PRIu64 " dimensions=%dx%d"
                        " nonblack_pixels=%" PRIu64 " max=%u"
                        " channel_sum=%" PRIu64
                        " pop_timestamp_ns=%" PRIu64 " pop_frame=%" PRIu64
                        " first_post_pop_frame=%" PRIu64
                        " third_post_pop_frame=%" PRIu64
                        " elapsed_ms_since_pop=%" PRIu64,
                        requested_label, frame, path, timestamp_ns, width,
                        height, nonblack_pixels, maximum, channel_sum,
                        phase24_pop_timestamp_ns, phase24_pop_frame,
                        phase24_first_post_pop_frame,
                        phase24_third_post_pop_frame,
                        elapsed_ns / UINT64_C(1000000));
                } else if (phase25_capture) {
                    (void)snprintf(
                        detail, sizeof(detail),
                        "label=%s frame=%" PRIu64 " path=%s"
                        " timestamp_ns=%" PRIu64 " dimensions=%dx%d"
                        " nonblack_pixels=%" PRIu64 " max=%u"
                        " channel_sum=%" PRIu64,
                        requested_label, frame, path,
                        dfu_graphics_monotonic_nanos(), width, height,
                        nonblack_pixels, maximum, channel_sum);
                } else {
                    (void)snprintf(
                        detail, sizeof(detail),
                        "label=%s frame=%" PRIu64 " path=%s",
                        requested_label, frame, path);
                }
                dfu_diag_emit("graphics-frame-proof", detail);
            }
        }
    } else if (temporary_fd >= 0) {
        (void)close(temporary_fd);
        (void)unlink(temporary_path);
    }
    free(row);
    free(rgba);
}

static uint64_t dfu_graphics_monotonic_nanos(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return 0;
    return (uint64_t)now.tv_sec * UINT64_C(1000000000) +
           (uint64_t)now.tv_nsec;
}

uint64_t dfu_graphics_next_host_frame_number(void)
{
    return __atomic_load_n(&sdl_host_swap_calls, __ATOMIC_RELAXED) + 1u;
}

static void dfu_graphics_phase24_note_present(uint64_t frame,
                                               uint64_t timestamp_ns)
{
    const char *barrier_path;
    const char *input_complete_path;
    FILE *barrier;
    char barrier_line[160];
    uint64_t barrier_timestamp = 0;
    uint64_t barrier_frame = 0;

    if (!getenv("DFU_PHASE24_CAPTURE") ||
        strcmp(getenv("DFU_PHASE24_CAPTURE"), "1") != 0)
        return;
    barrier_path = getenv("DFU_PHASE24_POP_BARRIER_FILE");
    input_complete_path = getenv("DFU_PHASE24_INPUT_COMPLETE_FILE");
    if (!barrier_path || !*barrier_path || !input_complete_path ||
        !*input_complete_path || access(barrier_path, R_OK) != 0 ||
        access(input_complete_path, R_OK) != 0)
        return;

    if (!phase24_pop_barrier_seen) {
        barrier = fopen(barrier_path, "r");
        if (barrier && fgets(barrier_line, sizeof(barrier_line), barrier)) {
            char *timestamp_text = strstr(barrier_line, "timestamp_ns=");
            char *frame_text = strstr(barrier_line, " frame=");
            char *timestamp_start = timestamp_text
                                        ? timestamp_text + strlen("timestamp_ns=")
                                        : NULL;
            char *frame_start = frame_text ? frame_text + strlen(" frame=")
                                           : NULL;
            char *timestamp_end = NULL;
            char *frame_end = NULL;

            if (timestamp_text && frame_text) {
                barrier_timestamp = strtoull(
                    timestamp_start, &timestamp_end, 10);
                barrier_frame = strtoull(frame_start, &frame_end, 10);
            }
            if (!timestamp_text || !frame_text || !timestamp_end ||
                !frame_end || timestamp_end == timestamp_text ||
                frame_end == frame_text || timestamp_end == timestamp_start ||
                frame_end == frame_start) {
                barrier_timestamp = timestamp_ns;
                barrier_frame = 0;
            }
        } else {
            barrier_timestamp = timestamp_ns;
            barrier_frame = 0;
        }
        if (barrier)
            fclose(barrier);
        phase24_pop_timestamp_ns = barrier_timestamp;
        phase24_pop_frame = barrier_frame;
        phase24_pop_barrier_seen = 1;
        if (dfu_diag_is_active()) {
            char detail[256];
            (void)snprintf(detail, sizeof(detail),
                           "pop_timestamp_ns=%" PRIu64
                           " pop_frame=%" PRIu64,
                           phase24_pop_timestamp_ns, phase24_pop_frame);
            dfu_diag_emit("phase24-pop-stabilization", detail);
        }
    }

    if (phase24_post_pop_present_count < 3u) {
        ++phase24_post_pop_present_count;
        if (phase24_post_pop_present_count == 1u)
            phase24_first_post_pop_frame = frame;
        if (phase24_post_pop_present_count == 3u)
            phase24_third_post_pop_frame = frame;
        if (dfu_diag_is_active()) {
            char detail[384];
            uint64_t elapsed_ns = timestamp_ns >= phase24_pop_timestamp_ns
                                      ? timestamp_ns - phase24_pop_timestamp_ns
                                      : 0;
            (void)snprintf(
                detail, sizeof(detail),
                "ordinal=%u frame=%" PRIu64 " timestamp_ns=%" PRIu64
                " pop_timestamp_ns=%" PRIu64 " pop_frame=%" PRIu64
                " elapsed_ms=%" PRIu64,
                phase24_post_pop_present_count, frame, timestamp_ns,
                phase24_pop_timestamp_ns, phase24_pop_frame,
                elapsed_ns / UINT64_C(1000000));
            dfu_diag_emit("phase24-post-pop-present", detail);
        }
    }

    if (!phase24_post_pop_capture_requested &&
        phase24_post_pop_present_count >= 3u &&
        timestamp_ns >= phase24_pop_timestamp_ns + UINT64_C(500000000)) {
        phase24_post_pop_capture_requested = 1;
        if (dfu_diag_is_active()) {
            char detail[384];
            (void)snprintf(
                detail, sizeof(detail),
                "frame=%" PRIu64 " timestamp_ns=%" PRIu64
                " pop_timestamp_ns=%" PRIu64 " pop_frame=%" PRIu64
                " first_post_pop_frame=%" PRIu64
                " third_post_pop_frame=%" PRIu64 " elapsed_ms=%" PRIu64,
                frame, timestamp_ns, phase24_pop_timestamp_ns,
                phase24_pop_frame, phase24_first_post_pop_frame,
                phase24_third_post_pop_frame,
                (timestamp_ns - phase24_pop_timestamp_ns) /
                    UINT64_C(1000000));
            dfu_diag_emit("phase24-post-pop-capture-requested", detail);
        }
        dfu_graphics_request_frame_proof("phase24-after-vidplayer-pop");
    }
}

static int dfu_graphics_frame_milestone(uint64_t frame)
{
    return frame == 1 || frame == 2 || frame == 3 || frame == 10 ||
           frame == 30 || frame == 60 || frame == 120 ||
           (frame > 120 && frame % 300 == 0);
}

static long dfu_graphics_thread_id(void)
{
#ifdef SYS_gettid
    return syscall(SYS_gettid);
#else
    return (long)(uintptr_t)pthread_self();
#endif
}

static void dfu_graphics_emit_swap_event(
    const char *key, uintptr_t caller, EGLDisplay value, EGLSurface handle,
    dfu_sdl_context *bound_context, const dfu_sdl_surface *surface_object,
    int handoff, const char *result)
{
    char module[32] = "unknown";
    uintptr_t module_offset = 0;
    char detail[768];
    dfu_sdl_context *window_owner;
    void *real_current_window = NULL;
    void *real_current_context = NULL;
    uint64_t guest_swap_calls;
    uint64_t host_swap_calls;
    uint64_t timestamp_ns;

    if (!dfu_diag_is_active())
        return;
    if (caller &&
        dfu_diag_classify_pc(caller, module, sizeof(module), &module_offset) !=
            0) {
        snprintf(module, sizeof(module), "unknown");
        module_offset = 0;
    }
    pthread_mutex_lock(&sdl_context_lock);
    window_owner = sdl_window_context;
    guest_swap_calls = sdl_guest_swap_calls;
    host_swap_calls = sdl_host_swap_calls;
    pthread_mutex_unlock(&sdl_context_lock);
    timestamp_ns = dfu_graphics_monotonic_nanos();
    if (sdl_gl_get_current_window_pointer)
        real_current_window = sdl_gl_get_current_window_pointer();
    if (sdl_gl_get_current_context_pointer)
        real_current_context = sdl_gl_get_current_context_pointer();
    (void)snprintf(
        detail, sizeof(detail),
        "tid=%ld caller=0x%" PRIxPTR " module=%s offset=0x%" PRIxPTR
        " dpy=%p arg=%p current=%p last=%p owner=%p draw=%p read=%p"
        " logical_surface=%p window=%p host_window=%p host_current=%p"
        " host_context=%p handoff=%d guest_calls=%" PRIu64
        " host_calls=%" PRIu64 " timestamp_ns=%" PRIu64 " result=%s",
        dfu_graphics_thread_id(), caller, module, module_offset, value, handle,
        (void *)sdl_current_context, (void *)sdl_last_context,
        (void *)window_owner, bound_context ? bound_context->draw : NULL,
        bound_context ? bound_context->read : NULL, (void *)surface_object,
        sdl_window, real_current_window, real_current_context,
        bound_context ? bound_context->sdl_context : NULL, handoff,
        guest_swap_calls, host_swap_calls, timestamp_ns,
        result ? result : "unknown");
    dfu_diag_emit(key, detail);
}

static void dfu_graphics_note_guest_swap_entry(EGLDisplay value,
                                               EGLSurface handle,
                                               uintptr_t caller)
{
    uint64_t guest_call;
    uint64_t now = dfu_graphics_monotonic_nanos();
    pthread_mutex_lock(&sdl_context_lock);
    guest_call = ++sdl_guest_swap_calls;
    if (sdl_first_guest_swap_ns == 0)
        sdl_first_guest_swap_ns = now;
    sdl_last_guest_swap_ns = now;
    pthread_mutex_unlock(&sdl_context_lock);
    if (dfu_graphics_frame_milestone(guest_call)) {
        dfu_graphics_emit_swap_event(
            "guest-egl-swap-entry", caller, value, handle,
            dfu_live_current_context()
                ? dfu_live_current_context()
                : dfu_live_last_context(),
            NULL, 0, "entered");
    }
}

static void *open_first(const char *const *names)
{
    for (size_t index = 0; names[index]; ++index) {
        void *handle = dlopen(names[index], RTLD_LAZY | RTLD_LOCAL);
        if (handle)
            return handle;
    }
    return NULL;
}

static void *lookup_handle(void *handle, const char *name)
{
    return handle && name ? dlsym(handle, name) : NULL;
}

static void ensure_provider_handles(void)
{
    static const char *const egl_names[] = {
        "libEGL.so.1", "libEGL.so", "libEGL.so.0", NULL,
    };
    static const char *const gles_names[] = {
        "libGLESv2.so.2", "libGLESv2.so", "libGLESv2.so.0", NULL,
    };
    if (!egl_handle)
        egl_handle = open_first(egl_names);
    if (!gles_handle)
        gles_handle = open_first(gles_names);
}

static void *raw_egl_lookup(const char *name)
{
    ensure_provider_handles();
    return lookup_handle(egl_handle, name);
}

static void *graphics_native_current_context(void)
{
    if (sdl_facade_active || sdl_root_context)
        return sdl_gl_get_current_context_pointer
                   ? sdl_gl_get_current_context_pointer() : NULL;
    return native_egl_current_context ? native_egl_current_context() : NULL;
}

static void facade_set_error(EGLint error)
{
    if (sdl_facade_error == EGL_SUCCESS)
        sdl_facade_error = error;
}

static int facade_display_valid(EGLDisplay value)
{
    return value == (EGLDisplay)&sdl_display_tag;
}

static dfu_sdl_surface *facade_surface(EGLSurface value)
{
    dfu_sdl_surface *result = (dfu_sdl_surface *)value;
    return result && result->magic == DFU_SDL_SURFACE_MAGIC ? result : NULL;
}

static dfu_sdl_context *facade_context(EGLContext value)
{
    dfu_sdl_context *result = (dfu_sdl_context *)value;
    return result && result->magic == DFU_SDL_CONTEXT_MAGIC ? result : NULL;
}

static EGLDisplay dfu_egl_get_display(EGLNativeDisplayType native_display)
{
    if (!sdl_facade_active) {
        egl_get_display_fn function =
            (egl_get_display_fn)raw_egl_lookup("eglGetDisplay");
        return function ? function(native_display) : EGL_NO_DISPLAY;
    }
    (void)native_display;
    sdl_facade_error = EGL_SUCCESS;
    return (EGLDisplay)&sdl_display_tag;
}

static EGLBoolean dfu_egl_initialize(EGLDisplay value, EGLint *major,
                                     EGLint *minor)
{
    if (!sdl_facade_active) {
        egl_initialize_fn function =
            (egl_initialize_fn)raw_egl_lookup("eglInitialize");
        return function ? function(value, major, minor) : EGL_FALSE;
    }
    if (!facade_display_valid(value)) {
        facade_set_error(EGL_BAD_DISPLAY);
        return EGL_FALSE;
    }
    if (major)
        *major = 1;
    if (minor)
        *minor = 4;
    sdl_facade_error = EGL_SUCCESS;
    return EGL_TRUE;
}

static EGLBoolean dfu_egl_terminate(EGLDisplay value)
{
    if (!sdl_facade_active) {
        egl_terminate_fn function =
            (egl_terminate_fn)raw_egl_lookup("eglTerminate");
        return function ? function(value) : EGL_FALSE;
    }
    if (!facade_display_valid(value)) {
        facade_set_error(EGL_BAD_DISPLAY);
        return EGL_FALSE;
    }
    return EGL_TRUE;
}

static EGLBoolean dfu_egl_bind_api(EGLint api)
{
    if (!sdl_facade_active) {
        egl_bind_api_fn function =
            (egl_bind_api_fn)raw_egl_lookup("eglBindAPI");
        return function ? function(api) : EGL_FALSE;
    }
    if (api != EGL_OPENGL_ES_API) {
        facade_set_error(EGL_BAD_PARAMETER);
        return EGL_FALSE;
    }
    return EGL_TRUE;
}

static EGLBoolean dfu_egl_get_configs(EGLDisplay value, EGLConfig *configs,
                                      EGLint config_size, EGLint *count)
{
    if (!sdl_facade_active) {
        egl_get_configs_fn function =
            (egl_get_configs_fn)raw_egl_lookup("eglGetConfigs");
        return function ? function(value, configs, config_size, count)
                        : EGL_FALSE;
    }
    if (!facade_display_valid(value) || config_size < 0) {
        facade_set_error(EGL_BAD_PARAMETER);
        return EGL_FALSE;
    }
    if (configs && config_size > 0)
        configs[0] = (EGLConfig)&sdl_config_tag;
    if (count)
        *count = 1;
    return EGL_TRUE;
}

static EGLBoolean dfu_egl_choose_config(EGLDisplay value,
                                        const EGLint *attributes,
                                        EGLConfig *configs, EGLint config_size,
                                        EGLint *count)
{
    if (!sdl_facade_active) {
        egl_choose_config_fn function =
            (egl_choose_config_fn)raw_egl_lookup("eglChooseConfig");
        return function ? function(value, attributes, configs, config_size,
                                    count)
                        : EGL_FALSE;
    }
    (void)attributes;
    return dfu_egl_get_configs(value, configs, config_size, count);
}

static EGLBoolean dfu_egl_get_config_attrib(EGLDisplay value, EGLConfig config,
                                            EGLint attribute, EGLint *result)
{
    if (!sdl_facade_active) {
        egl_get_config_attrib_fn function =
            (egl_get_config_attrib_fn)raw_egl_lookup("eglGetConfigAttrib");
        return function ? function(value, config, attribute, result)
                        : EGL_FALSE;
    }
    if (!facade_display_valid(value) || config != (EGLConfig)&sdl_config_tag ||
        !result) {
        facade_set_error(EGL_BAD_PARAMETER);
        return EGL_FALSE;
    }
    switch (attribute) {
    case EGL_BUFFER_SIZE: *result = 32; break;
    case EGL_ALPHA_SIZE: *result = 8; break;
    case EGL_BLUE_SIZE:
    case EGL_GREEN_SIZE:
    case EGL_RED_SIZE: *result = 8; break;
    case EGL_DEPTH_SIZE: *result = 24; break;
    case EGL_STENCIL_SIZE: *result = 8; break;
    case EGL_CONFIG_CAVEAT: *result = EGL_NONE; break;
    case EGL_CONFIG_ID: *result = 1; break;
    case EGL_SURFACE_TYPE: *result = EGL_WINDOW_BIT | EGL_PBUFFER_BIT; break;
    case EGL_RENDERABLE_TYPE:
    case EGL_CONFORMANT: *result = EGL_OPENGL_ES2_BIT | EGL_OPENGL_ES3_BIT_KHR; break;
    case EGL_COLOR_BUFFER_TYPE: *result = EGL_RGB_BUFFER; break;
    case EGL_NATIVE_RENDERABLE: *result = EGL_FALSE; break;
    default: *result = 0; break;
    }
    return EGL_TRUE;
}

static EGLContext dfu_egl_create_context(EGLDisplay value, EGLConfig config,
                                         EGLContext share,
                                         const EGLint *attributes)
{
    if (!sdl_facade_active) {
        egl_create_context_fn function =
            (egl_create_context_fn)raw_egl_lookup("eglCreateContext");
        return function ? function(value, config, share, attributes)
                        : EGL_NO_CONTEXT;
    }
    (void)attributes;
    if (!facade_display_valid(value) || config != (EGLConfig)&sdl_config_tag) {
        facade_set_error(EGL_BAD_PARAMETER);
        return EGL_NO_CONTEXT;
    }
    dfu_sdl_context *result = calloc(1, sizeof(*result));
    if (!result) {
        facade_set_error(EGL_BAD_CONTEXT);
        return EGL_NO_CONTEXT;
    }
    /* eglCreateContext must not disturb the caller's current context.  The
     * share-root has to be current while SDL creates the context, so remember
     * the binding this thread had and put it back afterwards. */
    dfu_sdl_context *previous = dfu_live_current_context();
    void *previous_sdl_context = previous ? previous->sdl_context : NULL;
    pthread_mutex_lock(&sdl_context_lock);
    if (sdl_gl_set_attribute_pointer)
        (void)sdl_gl_set_attribute_pointer(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 1);
    /* Match the active AArch64 NextOS implementations: every guest context
     * shares resources with one serialized bootstrap context.  The guest
     * share handle remains logical; SDL requires the share-root to be current
     * while SDL_GL_CreateContext is called. */
    if (sdl_root_context && sdl_gl_make_current_pointer &&
        dfu_sdl_gl_make_current(sdl_window, sdl_root_context) != 0) {
        if (sdl_gl_set_attribute_pointer)
            (void)sdl_gl_set_attribute_pointer(
                SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 0);
        pthread_mutex_unlock(&sdl_context_lock);
        facade_set_error(EGL_BAD_CONTEXT);
        free(result);
        return EGL_NO_CONTEXT;
    }
    result->sdl_context = dfu_sdl_gl_create_context(sdl_window);
    if (sdl_gl_set_attribute_pointer)
        (void)sdl_gl_set_attribute_pointer(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 0);
    if (sdl_gl_make_current_pointer) {
        if (previous_sdl_context)
            (void)dfu_sdl_gl_make_current(sdl_window, previous_sdl_context);
        else
            (void)dfu_sdl_gl_make_current(sdl_window, NULL);
    }
    pthread_mutex_unlock(&sdl_context_lock);
    if (!result->sdl_context) {
        free(result);
        facade_set_error(EGL_BAD_CONTEXT);
        return EGL_NO_CONTEXT;
    }
    result->magic = DFU_SDL_CONTEXT_MAGIC;
    result->client_version = 3;
    sdl_facade_error = EGL_SUCCESS;
    return (EGLContext)result;
}

static EGLSurface facade_make_surface(int is_window, const EGLint *attributes)
{
    dfu_sdl_surface *result = calloc(1, sizeof(*result));
    if (!result) {
        facade_set_error(EGL_BAD_SURFACE);
        return EGL_NO_SURFACE;
    }
    result->magic = DFU_SDL_SURFACE_MAGIC;
    result->is_window = is_window;
    result->width = is_window ? sdl_drawable_width : 16;
    result->height = is_window ? sdl_drawable_height : 16;
    if (is_window) {
        /* The guest may run at a resolution of its own; the surface it queries
         * must report that resolution, or the game keeps the panel size for
         * layout and hit-testing while it renders at the smaller one. */
        int guest_width = 0;
        int guest_height = 0;

        if (dfu_input_guest_size(&guest_width, &guest_height) &&
            guest_width > 0 && guest_height > 0) {
            result->width = guest_width;
            result->height = guest_height;
        }
    }
    if (!is_window && attributes) {
        for (const EGLint *item = attributes; *item != EGL_NONE; item += 2) {
            if (item[0] == EGL_WIDTH && item[1] > 0)
                result->width = item[1];
            else if (item[0] == EGL_HEIGHT && item[1] > 0)
                result->height = item[1];
        }
    }
    return (EGLSurface)result;
}

static EGLSurface dfu_egl_create_window_surface(EGLDisplay value,
                                                EGLConfig config,
                                                EGLNativeWindowType window,
                                                const EGLint *attributes)
{
    if (!sdl_facade_active) {
        egl_create_window_fn function =
            (egl_create_window_fn)raw_egl_lookup("eglCreateWindowSurface");
        return function ? function(value, config, window, attributes)
                        : EGL_NO_SURFACE;
    }
    (void)window;
    (void)attributes;
    if (!facade_display_valid(value) || config != (EGLConfig)&sdl_config_tag) {
        facade_set_error(EGL_BAD_PARAMETER);
        return EGL_NO_SURFACE;
    }
    sdl_facade_error = EGL_SUCCESS;
    return facade_make_surface(1, NULL);
}

static EGLSurface dfu_egl_create_pbuffer_surface(EGLDisplay value,
                                                 EGLConfig config,
                                                 const EGLint *attributes)
{
    if (!sdl_facade_active) {
        egl_create_pbuffer_fn function =
            (egl_create_pbuffer_fn)raw_egl_lookup("eglCreatePbufferSurface");
        return function ? function(value, config, attributes) : EGL_NO_SURFACE;
    }
    if (!facade_display_valid(value) || config != (EGLConfig)&sdl_config_tag) {
        facade_set_error(EGL_BAD_PARAMETER);
        return EGL_NO_SURFACE;
    }
    sdl_facade_error = EGL_SUCCESS;
    return facade_make_surface(0, attributes);
}

static EGLBoolean dfu_egl_destroy_surface(EGLDisplay value, EGLSurface handle)
{
    if (!sdl_facade_active) {
        egl_destroy_surface_fn function =
            (egl_destroy_surface_fn)raw_egl_lookup("eglDestroySurface");
        return function ? function(value, handle) : EGL_FALSE;
    }
    if (!facade_display_valid(value)) {
        facade_set_error(EGL_BAD_DISPLAY);
        return EGL_FALSE;
    }
    dfu_sdl_surface *surface_object = facade_surface(handle);
    if (!surface_object) {
        facade_set_error(EGL_BAD_SURFACE);
        return EGL_FALSE;
    }
    pthread_mutex_lock(&sdl_swap_lock);
    if (sdl_current_context &&
        (sdl_current_context->draw == handle ||
         sdl_current_context->read == handle)) {
        sdl_current_context->draw = EGL_NO_SURFACE;
        sdl_current_context->read = EGL_NO_SURFACE;
    }
    if (sdl_last_context &&
        sdl_last_context_generation ==
            __atomic_load_n(&sdl_context_generation, __ATOMIC_RELAXED) &&
        (sdl_last_context->draw == handle ||
         sdl_last_context->read == handle)) {
        sdl_last_context->draw = EGL_NO_SURFACE;
        sdl_last_context->read = EGL_NO_SURFACE;
    }
    pthread_mutex_lock(&sdl_context_lock);
    if (sdl_window_context &&
        (sdl_window_context->draw == handle ||
         sdl_window_context->read == handle))
        sdl_window_context = NULL;
    pthread_mutex_unlock(&sdl_context_lock);
    surface_object->magic = 0;
    free(surface_object);
    pthread_mutex_unlock(&sdl_swap_lock);
    return EGL_TRUE;
}

static EGLBoolean dfu_egl_destroy_context(EGLDisplay value, EGLContext handle)
{
    if (!sdl_facade_active) {
        egl_destroy_context_fn function =
            (egl_destroy_context_fn)raw_egl_lookup("eglDestroyContext");
        if (native_egl_current_context && native_egl_current_context() == handle)
            dfu_perf_observatory_release_current_queries();
        EGLBoolean result = function ? function(value, handle) : EGL_FALSE;
        if (result) dfu_perf_observatory_destroy_context(handle);
        return result;
    }
    if (!facade_display_valid(value)) {
        facade_set_error(EGL_BAD_DISPLAY);
        return EGL_FALSE;
    }
    dfu_sdl_context *context_object = facade_context(handle);
    if (!context_object) {
        facade_set_error(EGL_BAD_CONTEXT);
        return EGL_FALSE;
    }
    pthread_mutex_lock(&sdl_swap_lock);
    pthread_mutex_lock(&sdl_context_lock);
    if (sdl_gl_get_current_context_pointer &&
        sdl_gl_get_current_context_pointer() == context_object->sdl_context)
        dfu_perf_observatory_release_current_queries();
    if (sdl_window_context == context_object)
        sdl_window_context = NULL;
    if (sdl_current_context == context_object) {
        if (sdl_gl_make_current_pointer)
            (void)dfu_sdl_gl_make_current(sdl_window, NULL);
        sdl_current_context = NULL;
    }
    if (sdl_last_context == context_object) {
        sdl_last_context = NULL;
        sdl_last_context_generation = 0;
    }
    /* Invalidate every other thread's cached pointer before the object is
     * freed; dfu_live_current_context() drops it on next use. */
    __atomic_add_fetch(&sdl_context_generation, 1u, __ATOMIC_RELAXED);
    if (context_object->sdl_context && sdl_gl_delete_context_pointer)
        dfu_sdl_gl_delete_context(context_object->sdl_context);
    dfu_perf_observatory_destroy_context(handle);
    context_object->magic = 0;
    free(context_object);
    pthread_mutex_unlock(&sdl_context_lock);
    pthread_mutex_unlock(&sdl_swap_lock);
    return EGL_TRUE;
}

static EGLBoolean dfu_egl_make_current(EGLDisplay value, EGLSurface draw,
                                       EGLSurface read, EGLContext handle)
{
    if (!sdl_facade_active) {
        egl_make_current_fn function =
            (egl_make_current_fn)raw_egl_lookup("eglMakeCurrent");
        EGLBoolean result =
            function ? function(value, draw, read, handle) : EGL_FALSE;
        if (result)
            dfu_perf_observatory_set_context(handle);
        return result;
    }
    if (!facade_display_valid(value)) {
        facade_set_error(EGL_BAD_DISPLAY);
        return EGL_FALSE;
    }
    if (handle == EGL_NO_CONTEXT && draw == EGL_NO_SURFACE &&
        read == EGL_NO_SURFACE) {
        if (sdl_gl_make_current_pointer &&
            dfu_sdl_gl_make_current(sdl_window, NULL) != 0) {
            facade_set_error(EGL_BAD_CONTEXT);
            return EGL_FALSE;
        }
        sdl_current_context = NULL;
        dfu_perf_observatory_set_context(NULL);
        return EGL_TRUE;
    }
    dfu_sdl_context *context_object = facade_context(handle);
    dfu_sdl_surface *surface_object = facade_surface(draw);
    if (!context_object || !surface_object || !sdl_gl_make_current_pointer) {
        facade_set_error(!context_object ? EGL_BAD_CONTEXT : EGL_BAD_SURFACE);
        return EGL_FALSE;
    }
    if (dfu_sdl_gl_make_current(sdl_window, context_object->sdl_context) !=
        0) {
        facade_set_error(EGL_BAD_CONTEXT);
        return EGL_FALSE;
    }
    context_object->draw = draw;
    context_object->read = read ? read : draw;
    sdl_current_context = context_object;
    sdl_current_context_generation =
        __atomic_load_n(&sdl_context_generation, __ATOMIC_RELAXED);
    sdl_last_context = context_object;
    sdl_last_context_generation =
        __atomic_load_n(&sdl_context_generation, __ATOMIC_RELAXED);
    dfu_perf_observatory_set_context(handle);
    if (surface_object->is_window) {
        pthread_mutex_lock(&sdl_context_lock);
        sdl_window_context = context_object;
        pthread_mutex_unlock(&sdl_context_lock);
    }
    sdl_facade_error = EGL_SUCCESS;
    return EGL_TRUE;
}

static EGLContext dfu_egl_get_current_context(void)
{
    if (!sdl_facade_active) {
        egl_get_current_context_fn function =
            (egl_get_current_context_fn)raw_egl_lookup("eglGetCurrentContext");
        return function ? function() : EGL_NO_CONTEXT;
    }
    return sdl_current_context ? (EGLContext)sdl_current_context
                               : EGL_NO_CONTEXT;
}

static EGLDisplay dfu_egl_get_current_display(void)
{
    if (!sdl_facade_active) {
        egl_get_current_display_fn function =
            (egl_get_current_display_fn)raw_egl_lookup("eglGetCurrentDisplay");
        return function ? function() : EGL_NO_DISPLAY;
    }
    return sdl_current_context ? (EGLDisplay)&sdl_display_tag : EGL_NO_DISPLAY;
}

static EGLSurface dfu_egl_get_current_surface(EGLint which)
{
    if (!sdl_facade_active) {
        egl_get_current_surface_fn function =
            (egl_get_current_surface_fn)raw_egl_lookup("eglGetCurrentSurface");
        return function ? function(which) : EGL_NO_SURFACE;
    }
    if (!sdl_current_context)
        return EGL_NO_SURFACE;
    return which == EGL_READ ? sdl_current_context->read
                             : sdl_current_context->draw;
}

static EGLBoolean dfu_egl_query_context(EGLDisplay value, EGLContext handle,
                                        EGLint attribute, EGLint *result)
{
    if (!sdl_facade_active) {
        egl_query_context_fn function =
            (egl_query_context_fn)raw_egl_lookup("eglQueryContext");
        return function ? function(value, handle, attribute, result)
                        : EGL_FALSE;
    }
    dfu_sdl_context *context_object = facade_context(handle);
    if (!facade_display_valid(value) || !context_object || !result) {
        facade_set_error(EGL_BAD_PARAMETER);
        return EGL_FALSE;
    }
    *result = attribute == EGL_CONTEXT_CLIENT_VERSION
                  ? context_object->client_version
                  : (attribute == EGL_CONFIG_ID ? 1 : 0);
    return EGL_TRUE;
}

static EGLBoolean dfu_egl_query_surface(EGLDisplay value, EGLSurface handle,
                                        EGLint attribute, EGLint *result)
{
    if (!sdl_facade_active) {
        egl_query_surface_fn function =
            (egl_query_surface_fn)raw_egl_lookup("eglQuerySurface");
        return function ? function(value, handle, attribute, result)
                        : EGL_FALSE;
    }
    dfu_sdl_surface *surface_object = facade_surface(handle);
    if (!facade_display_valid(value) || !surface_object || !result) {
        facade_set_error(EGL_BAD_PARAMETER);
        return EGL_FALSE;
    }
    switch (attribute) {
    case EGL_WIDTH: *result = surface_object->width; break;
    case EGL_HEIGHT: *result = surface_object->height; break;
    case EGL_CONFIG_ID: *result = 1; break;
    case EGL_RENDER_BUFFER: *result = EGL_BACK_BUFFER; break;
    default: *result = 0; break;
    }
    return EGL_TRUE;
}

#define DFU_EGL_SWAP_RETURN(value) return (value)

/* One line per distinct present geometry.  "scaled" means the guest renders
 * at its own resolution into a target the port fits to the drawable;
 * "direct" means the guest renders into the drawable itself.  "live" is the
 * size the guest last declared on its window, "guest" is the size the presenter
 * is actually using; the two differ on a frame where the guest changed size
 * without going through a bind.  The viewport is what the guest rendered, and
 * "target" says whether a guest-sized framebuffer exists for this frame.
 * Nothing is printed while all of them stay the same. */
static void dfu_present_state_report(void)
{
    static gl_get_integerv_fn get_integerv;
    static int last_guest_width = -1;
    static int last_guest_height = -1;
    static int last_live_width = -1;
    static int last_live_height = -1;
    static int last_drawable_width = -1;
    static int last_drawable_height = -1;
    int guest_width = 0;
    int guest_height = 0;
    int live_width = 0;
    int live_height = 0;
    int have_guest;
    int have_live;
    int viewport[4] = {0, 0, 0, 0};
    int scaled;

    have_live = dfu_android_guest_surface_size(&live_width, &live_height);
    have_guest = dfu_present_queue_guest_size(&guest_width, &guest_height);
    if (!have_live && !have_guest)
        return;
    if (guest_width == last_guest_width && guest_height == last_guest_height &&
        live_width == last_live_width && live_height == last_live_height &&
        sdl_drawable_width == last_drawable_width &&
        sdl_drawable_height == last_drawable_height)
        return;
    last_guest_width = guest_width;
    last_guest_height = guest_height;
    last_live_width = live_width;
    last_live_height = live_height;
    last_drawable_width = sdl_drawable_width;
    last_drawable_height = sdl_drawable_height;
    scaled = have_guest && (guest_width != sdl_drawable_width ||
                            guest_height != sdl_drawable_height);
    if (!get_integerv)
        get_integerv = (gl_get_integerv_fn)lookup_handle(gles_handle,
                                                         "glGetIntegerv");
    if (get_integerv)
        get_integerv(DFU_GL_VIEWPORT, viewport);
    fprintf(stderr,
            "PRESENT_QUEUE state=%s guest=%dx%d live=%dx%d drawable=%dx%d "
            "viewport=%dx%d target=%s\n",
            scaled ? "scaled" : "direct", guest_width, guest_height,
            live_width, live_height, sdl_drawable_width, sdl_drawable_height,
            viewport[2], viewport[3],
            dfu_present_queue_guest_target_ready() ? "fbo" : "none");
}

static EGLBoolean dfu_egl_swap_buffers_locked(EGLDisplay value,
                                              EGLSurface handle);

/* The whole swap runs under sdl_swap_lock, so a surface/context teardown can
 * wait for an in-flight present instead of freeing objects the swap thread is
 * about to use.  The destroy paths take the same lock first. */
static EGLBoolean dfu_egl_swap_buffers(EGLDisplay value, EGLSurface handle)
{
    dfu_frame_timing_scope swap_timing;
    EGLBoolean result;

    dfu_frame_timing_begin(&swap_timing, DFU_FRAME_TIMING_SWAP_FACADE);
    pthread_mutex_lock(&sdl_swap_lock);
    result = dfu_egl_swap_buffers_locked(value, handle);
    pthread_mutex_unlock(&sdl_swap_lock);
    dfu_frame_timing_end(&swap_timing);
    return result;
}

static EGLBoolean dfu_egl_swap_buffers_locked(EGLDisplay value,
                                              EGLSurface handle)
{
    dfu_sdl_context *bound_context;
    dfu_sdl_surface *surface_object;
    dfu_sdl_context *previous_context;
    uintptr_t caller = (uintptr_t)__builtin_return_address(0);
    uint64_t swap_entry_ns = dfu_graphics_monotonic_nanos();
    uint64_t host_swap_call_ns;
    int context_handoff = 0;
    int overlays_composed = 0;

    if (!sdl_facade_active) {
        egl_swap_buffers_fn function =
            (egl_swap_buffers_fn)raw_egl_lookup("eglSwapBuffers");
        DFU_EGL_SWAP_RETURN(function ? function(value, handle) : EGL_FALSE);
    }
    dfu_graphics_note_guest_swap_entry(value, handle, caller);
    if (!facade_display_valid(value)) {
        facade_set_error(EGL_BAD_DISPLAY);
        DFU_EGL_SWAP_RETURN(EGL_FALSE);
    }
    (void)handle;

    /* The active Oceanhorn AArch64 facade deliberately ignores the surface
     * argument here: Unity can retain a stale logical EGL handle across its
     * worker/context handoff, while the context's recorded draw surface is
     * still authoritative.  Gunbrick independently keeps eglSwapBuffers
     * non-failing for no-current and pbuffer calls.  Preserve that proven
     * contract while only flipping when the bound/retained context is a real
     * window context. */
    bound_context = dfu_live_current_context();
    if (!bound_context)
        bound_context = dfu_live_last_context();
    surface_object = bound_context ? facade_surface(bound_context->draw) : NULL;
    if (!surface_object) {
        pthread_mutex_lock(&sdl_context_lock);
        bound_context = sdl_window_context;
        surface_object = bound_context
                             ? facade_surface(bound_context->draw)
                             : NULL;
        pthread_mutex_unlock(&sdl_context_lock);
    }
    if (!surface_object)
        DFU_EGL_SWAP_RETURN(EGL_TRUE);
    if (!surface_object->is_window)
        DFU_EGL_SWAP_RETURN(EGL_TRUE);
    if (!sdl_gl_swap_window_pointer)
        DFU_EGL_SWAP_RETURN(EGL_TRUE);

    /* A retained context may belong to the render thread.  Do not turn a
     * cross-thread handoff failure into an EGL failure; the proven shims make
     * this call a successful no-op until the owning thread presents. */
    previous_context = sdl_current_context;
    if (bound_context && sdl_current_context != bound_context) {
        __atomic_add_fetch(&sdl_swap_handoff_attempts, 1u, __ATOMIC_RELAXED);
        if (!bound_context->sdl_context || !sdl_gl_make_current_pointer ||
            dfu_sdl_gl_make_current(sdl_window,
                                    bound_context->sdl_context) != 0) {
            uint64_t failures = __atomic_add_fetch(
                &sdl_swap_handoff_failures, 1u, __ATOMIC_RELAXED);

            /* No present happens on this call.  Keep the guest-visible
             * EGL_TRUE, but report the first occurrence so the dropped present
             * cannot hide behind an apparently successful swap. */
            if (failures == 1u)
                dfu_input_failure_diagnostics_log(
                    "sdl-swap-handoff state=failed action=no-present "
                    "failures=%" PRIu64 " attempts=%" PRIu64,
                    failures,
                    __atomic_load_n(&sdl_swap_handoff_attempts,
                                    __ATOMIC_RELAXED));
            DFU_EGL_SWAP_RETURN(EGL_TRUE);
        }
        context_handoff = 1;
        sdl_current_context = bound_context;
        sdl_current_context_generation =
            __atomic_load_n(&sdl_context_generation, __ATOMIC_RELAXED);
    }
    if (!sdl_window) {
        facade_set_error(EGL_BAD_SURFACE);
        DFU_EGL_SWAP_RETURN(EGL_FALSE);
    }
    uint64_t host_call;
    pthread_mutex_lock(&sdl_context_lock);
    sdl_window_swap_inflight = 1;
    host_call = sdl_host_swap_calls + 1;
    dfu_frame_trace_swap(host_call);
    pthread_mutex_unlock(&sdl_context_lock);
    dfu_performance_osd_note_frame(&dfu_input_performance,
                                   swap_entry_ns);
    dfu_ui_snap_note_frame_boundary(&dfu_input_ui_snap);
    if (dfu_graphics_frame_milestone(host_call))
        dfu_graphics_emit_swap_event(
            "sdl-swap-entry", caller, value, handle, bound_context,
            surface_object, context_handoff, "entered");
    /* This is after guest rendering/input processing and immediately before
     * the authentic host presentation.  It is the only place the port-owned
     * visual cursor is allowed to touch the color buffer. */
    dfu_input_refresh_live_viewport();
    dfu_present_state_report();
    dfu_perf_observatory_guest_frame_end();
    dfu_performance_osd_note_render_counters();

    /* Resolve the guest frame into the window back buffer before the
     * overlays.  The scaled present blit covers the whole drawable, so
     * drawing the overlays first erased them whenever the guest rendered
     * below the panel size.  The lab present queue keeps its own slot
     * composition and is left on the original order. */
    {
        int guest_width = 0;
        int guest_height = 0;

        if (dfu_input_guest_size(&guest_width, &guest_height))
            dfu_present_queue_set_guest_size(guest_width, guest_height,
                                             sdl_drawable_width,
                                             sdl_drawable_height);
        if (!dfu_present_queue_active())
            overlays_composed = dfu_present_queue_blit_guest_to_default(
                sdl_drawable_width, sdl_drawable_height);
    }
#if defined(DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME)
    if (dfu_controller_settings_is_open(&dfu_input_controller_settings) ||
        dfu_input_setup_options_active) {
        dfu_performance_osd_draw();
        dfu_controller_settings_draw();
        dfu_visual_cursor_draw();
        dfu_osk_draw();
    } else {
        dfu_setup_gate_diag_draw(
            dfu_input_setup_options_active,
            dfu_controller_settings_is_open(&dfu_input_controller_settings),
            dfu_input_setup_suppress_next_swap,
            dfu_input_controller_profile_directory[0] != '\0',
            DFU_SETUP_GATE_DRAW_NONMODAL_NOT_REQUESTED);
        dfu_visual_cursor_draw();
        dfu_osk_draw();
        dfu_performance_osd_draw();
    }
    dfu_input_setup_suppress_next_swap = 0;
#else
    dfu_visual_cursor_draw();
    dfu_osk_draw();
    dfu_performance_osd_draw();
#endif
    dfu_graphics_capture_frame(host_call);
    dfu_diag_set_last_operation("SDL_GL_SwapWindow");
    host_swap_call_ns = dfu_graphics_monotonic_nanos();
    dfu_frame_timing_scope host_swap_timing;
    dfu_frame_timing_begin(&host_swap_timing, DFU_FRAME_TIMING_SDL_SWAP);
    if (overlays_composed) {
        dfu_sdl_gl_swap_window(sdl_window);
    } else if (!dfu_present_queue_active() ||
               dfu_present_queue_submit(NULL) != 0) {
        (void)dfu_present_queue_blit_guest_to_default(sdl_drawable_width,
                                                      sdl_drawable_height);
        dfu_sdl_gl_swap_window(sdl_window);
    }
    dfu_frame_timing_end(&host_swap_timing);
    uint64_t now = dfu_graphics_monotonic_nanos();
    dfu_performance_osd_note_swap_time(
        &dfu_input_performance,
        now >= host_swap_call_ns ? now - host_swap_call_ns : 0);
    dfu_perf_observatory_note_swap(
        bound_context, swap_entry_ns, host_swap_call_ns, now,
        sdl_drawable_width, sdl_drawable_height);
    pthread_mutex_lock(&sdl_context_lock);
    ++sdl_host_swap_calls;
    if (sdl_first_host_swap_ns == 0)
        sdl_first_host_swap_ns = now;
    sdl_last_host_swap_ns = now;
    sdl_window_swap_inflight = 0;
    sdl_window_presented = 1;
    pthread_mutex_unlock(&sdl_context_lock);
    dfu_graphics_phase24_note_present(host_call, now);
    if (dfu_graphics_frame_milestone(host_call)) {
        dfu_graphics_emit_swap_event(
            "sdl-swap-return", caller, value, handle, bound_context,
            surface_object, context_handoff, "returned");
        dfu_graphics_emit_swap_event(
            "guest-egl-swap-return", caller, value, handle, bound_context,
            surface_object, context_handoff, "EGL_TRUE");
    }
    /* The handoff bound the retained context on this thread and displaced what
     * this thread had bound.  Put that binding back when there was one, so a
     * following guest draw on the presenting thread does not silently target
     * the displaced context.  An unbound thread is left holding the window
     * context, which is the proven single-present-per-frame behaviour. */
    if (context_handoff && previous_context) {
        if (previous_context->sdl_context &&
            dfu_sdl_gl_make_current(sdl_window,
                                    previous_context->sdl_context) == 0) {
            sdl_current_context = previous_context;
            sdl_current_context_generation =
                __atomic_load_n(&sdl_context_generation, __ATOMIC_RELAXED);
            __atomic_add_fetch(&sdl_swap_handoff_restores, 1u,
                               __ATOMIC_RELAXED);
        } else {
            uint64_t failures = __atomic_add_fetch(
                &sdl_swap_handoff_restore_failures, 1u, __ATOMIC_RELAXED);

            /* Leave the thread unbound rather than claiming a binding it does
             * not have; the next swap re-establishes the window context. */
            sdl_current_context = NULL;
            sdl_current_context_generation = 0;
            if (failures == 1u)
                dfu_input_failure_diagnostics_log(
                    "sdl-swap-handoff state=restore-failed failures=%" PRIu64,
                    failures);
        }
    }
    DFU_EGL_SWAP_RETURN(EGL_TRUE);
}

#undef DFU_EGL_SWAP_RETURN

static EGLint dfu_egl_get_error(void)
{
    if (!sdl_facade_active) {
        egl_get_error_fn function =
            (egl_get_error_fn)raw_egl_lookup("eglGetError");
        return function ? function() : EGL_NOT_INITIALIZED;
    }
    EGLint result = sdl_facade_error;
    sdl_facade_error = EGL_SUCCESS;
    return result;
}

static const char *dfu_egl_query_string(EGLDisplay value, EGLint name)
{
    if (!sdl_facade_active) {
        egl_query_string_fn function =
            (egl_query_string_fn)raw_egl_lookup("eglQueryString");
        return function ? function(value, name) : NULL;
    }
    if (!facade_display_valid(value)) {
        facade_set_error(EGL_BAD_DISPLAY);
        return NULL;
    }
    switch (name) {
    case EGL_VENDOR: return "DFU SDL EGL facade";
    case EGL_VERSION: return "1.4";
    case EGL_EXTENSIONS: return "";
    case EGL_CLIENT_APIS: return "OpenGL_ES";
    default: return "";
    }
}

static EGLBoolean dfu_egl_surface_attrib(EGLDisplay value, EGLSurface handle,
                                         EGLint attribute, EGLint attribute_value)
{
    if (!sdl_facade_active) {
        egl_surface_attrib_fn function =
            (egl_surface_attrib_fn)raw_egl_lookup("eglSurfaceAttrib");
        return function ? function(value, handle, attribute, attribute_value)
                        : EGL_FALSE;
    }
    if (!facade_display_valid(value) || !facade_surface(handle)) {
        facade_set_error(EGL_BAD_SURFACE);
        return EGL_FALSE;
    }
    (void)attribute;
    (void)attribute_value;
    return EGL_TRUE;
}

/* Lab override for the present path: DFU_SWAP_INTERVAL=0 removes the
 * guest's vsync wait so frame work can be measured apart from display
 * blocking.  Unset keeps the guest's own value. */
static EGLint dfu_swap_interval_override(EGLint requested)
{
    static int cached = -2;
    if (cached == -2) {
        const char *value = getenv("DFU_SWAP_INTERVAL");
        cached = -1;
        if (value && value[0] >= '0' && value[0] <= '1' && value[1] == '\0')
            cached = value[0] - '0';
    }
    return cached >= 0 ? (EGLint)cached : requested;
}

/* SDL's KMSDRM backend never forwards the swap interval to EGL: it only
 * stores the value for the DRM_MODE_PAGE_FLIP_ASYNC decision.  The Mali EGL
 * surface keeps its own interval, so a guest request for 0 otherwise still
 * blocks inside eglSwapBuffers on vblank.  Apply the real interval to the
 * current EGL display as well. */
static void dfu_apply_real_swap_interval(EGLint interval)
{
    egl_get_current_display_fn get_display =
        (egl_get_current_display_fn)raw_egl_lookup("eglGetCurrentDisplay");
    egl_swap_interval_fn set_interval =
        (egl_swap_interval_fn)raw_egl_lookup("eglSwapInterval");
    EGLDisplay display;
    if (!get_display || !set_interval)
        return;
    display = get_display();
    if (display != EGL_NO_DISPLAY)
        (void)set_interval(display, interval);
}

static EGLBoolean dfu_egl_swap_interval(EGLDisplay value, EGLint interval)
{
    EGLBoolean result;
    interval = dfu_swap_interval_override(interval);
    dfu_apply_real_swap_interval(interval);
    if (!sdl_facade_active) {
        egl_swap_interval_fn function =
            (egl_swap_interval_fn)raw_egl_lookup("eglSwapInterval");
        result = function ? function(value, interval) : EGL_FALSE;
        dfu_perf_observatory_note_swap_interval(interval,
                                                result == EGL_TRUE);
        return result;
    }
    if (!facade_display_valid(value)) {
        facade_set_error(EGL_BAD_DISPLAY);
        return EGL_FALSE;
    }
    result = !sdl_gl_set_swap_interval_pointer ||
                     sdl_gl_set_swap_interval_pointer(interval) == 0
                 ? EGL_TRUE
                 : EGL_FALSE;
    dfu_perf_observatory_note_swap_interval(interval, result == EGL_TRUE);
    return result;
}

static EGLBoolean dfu_egl_release_thread(void)
{
    if (!sdl_facade_active) {
        egl_release_thread_fn function =
            (egl_release_thread_fn)raw_egl_lookup("eglReleaseThread");
        return function ? function() : EGL_FALSE;
    }
    if (sdl_gl_make_current_pointer)
        (void)dfu_sdl_gl_make_current(sdl_window, NULL);
    sdl_current_context = NULL;
    sdl_current_context_generation = 0;
    /* eglReleaseThread unbinds this thread; keeping the retained handoff
     * pointer would let a later swap present through a released binding. */
    sdl_last_context = NULL;
    sdl_last_context_generation = 0;
    return EGL_TRUE;
}

static EGLBoolean dfu_egl_wait_client(void)
{
    if (!sdl_facade_active) {
        egl_wait_client_fn function =
            (egl_wait_client_fn)raw_egl_lookup("eglWaitClient");
        return function ? function() : EGL_FALSE;
    }
    return EGL_TRUE;
}

static EGLBoolean dfu_egl_wait_gl(void)
{
    if (!sdl_facade_active) {
        egl_wait_gl_fn function =
            (egl_wait_gl_fn)raw_egl_lookup("eglWaitGL");
        return function ? function() : EGL_FALSE;
    }
    return EGL_TRUE;
}

static EGLBoolean dfu_egl_wait_native(EGLint engine)
{
    if (!sdl_facade_active) {
        egl_wait_native_fn function =
            (egl_wait_native_fn)raw_egl_lookup("eglWaitNative");
        return function ? function(engine) : EGL_FALSE;
    }
    (void)engine;
    return EGL_TRUE;
}

static egl_proc_address_fn dfu_egl_get_proc_address(const char *name)
{
    /* Same veneer as dfu_graphics_lookup: the guest may resolve GL entry
     * points here instead of through imports. */
    if (name && (strcmp(name, "glBindFramebuffer") == 0 ||
                 strcmp(name, "glBindFramebufferOES") == 0 ||
                 strcmp(name, "glBindFramebufferEXT") == 0))
        return dfu_present_queue_bind_ready()
                   ? (egl_proc_address_fn)dfu_present_bind_framebuffer_guest
                   : NULL;
    if (sdl_facade_active && name && strncmp(name, "egl", 3) == 0) {
        /* Every EGL entry point the loader serves must be resolved to the
         * facade here too.  Returning the raw provider for e.g. eglGetError or
         * eglDestroySurface let the guest poll the driver's sticky error and
         * destroy facade handles as if they were real ones. */
        void *facade_entry = dfu_graphics_lookup(name);

        if (facade_entry)
            return (egl_proc_address_fn)facade_entry;
    }
    egl_get_proc_address_fn function =
        (egl_get_proc_address_fn)raw_egl_lookup("eglGetProcAddress");
    void *raw_address = function ? (void *)function(name) : NULL;
    return (egl_proc_address_fn)dfu_perf_observatory_lookup_route(
        name, raw_address, "eglGetProcAddress");
}

void *dfu_graphics_raw_egl_symbol(const char *name)
{
    ensure_provider_handles();
    return name ? lookup_handle(egl_handle, name) : NULL;
}

void *dfu_graphics_raw_gl_symbol(const char *name)
{
    ensure_provider_handles();
    return name ? lookup_handle(gles_handle, name) : NULL;
}

void *dfu_graphics_lookup(const char *name)
{
    ensure_provider_handles();
    if (!name)
        return NULL;
    if (strcmp(name, "eglGetDisplay") == 0)
        return (void *)dfu_egl_get_display;
    if (strcmp(name, "eglInitialize") == 0)
        return (void *)dfu_egl_initialize;
    if (strcmp(name, "eglTerminate") == 0)
        return (void *)dfu_egl_terminate;
    if (strcmp(name, "eglBindAPI") == 0)
        return (void *)dfu_egl_bind_api;
    if (strcmp(name, "eglChooseConfig") == 0)
        return (void *)dfu_egl_choose_config;
    if (strcmp(name, "eglGetConfigs") == 0)
        return (void *)dfu_egl_get_configs;
    if (strcmp(name, "eglGetConfigAttrib") == 0)
        return (void *)dfu_egl_get_config_attrib;
    if (strcmp(name, "eglCreateContext") == 0)
        return (void *)dfu_egl_create_context;
    if (strcmp(name, "eglCreateWindowSurface") == 0)
        return (void *)dfu_egl_create_window_surface;
    if (strcmp(name, "eglCreatePbufferSurface") == 0)
        return (void *)dfu_egl_create_pbuffer_surface;
    if (strcmp(name, "eglDestroySurface") == 0)
        return (void *)dfu_egl_destroy_surface;
    if (strcmp(name, "eglDestroyContext") == 0)
        return (void *)dfu_egl_destroy_context;
    if (strcmp(name, "eglMakeCurrent") == 0)
        return (void *)dfu_egl_make_current;
    if (strcmp(name, "eglGetCurrentContext") == 0)
        return (void *)dfu_egl_get_current_context;
    if (strcmp(name, "eglGetCurrentDisplay") == 0)
        return (void *)dfu_egl_get_current_display;
    if (strcmp(name, "eglGetCurrentSurface") == 0)
        return (void *)dfu_egl_get_current_surface;
    if (strcmp(name, "eglQueryContext") == 0)
        return (void *)dfu_egl_query_context;
    if (strcmp(name, "eglQuerySurface") == 0)
        return (void *)dfu_egl_query_surface;
    if (strcmp(name, "eglSwapBuffers") == 0)
        return (void *)dfu_egl_swap_buffers;
    if (strcmp(name, "eglGetError") == 0)
        return (void *)dfu_egl_get_error;
    if (strcmp(name, "eglQueryString") == 0)
        return (void *)dfu_egl_query_string;
    if (strcmp(name, "eglSurfaceAttrib") == 0)
        return (void *)dfu_egl_surface_attrib;
    if (strcmp(name, "eglSwapInterval") == 0)
        return (void *)dfu_egl_swap_interval;
    if (strcmp(name, "eglReleaseThread") == 0)
        return (void *)dfu_egl_release_thread;
    if (strcmp(name, "eglWaitClient") == 0)
        return (void *)dfu_egl_wait_client;
    if (strcmp(name, "eglWaitGL") == 0)
        return (void *)dfu_egl_wait_gl;
    if (strcmp(name, "eglWaitNative") == 0)
        return (void *)dfu_egl_wait_native;
    if (strcmp(name, "eglGetProcAddress") == 0)
        return (void *)dfu_egl_get_proc_address;
    /* Always route through the veneer: imports bind once at load, long before
     * the optional queue is initialised, and the veneer forwards verbatim
     * while the queue is inactive. */
    if (strcmp(name, "glBindFramebuffer") == 0 ||
        strcmp(name, "glBindFramebufferOES") == 0 ||
        strcmp(name, "glBindFramebufferEXT") == 0) {
        /* Fail closed rather than returning a veneer that would drop the call
         * when the real entry point cannot be resolved. */
        if (!dfu_present_queue_bind_ready())
            return NULL;
        return (void *)dfu_present_bind_framebuffer_guest;
    }
    void *address = lookup_handle(egl_handle, name);
    if (!address)
        address = lookup_handle(gles_handle, name);
    if (!address)
        address = dlsym(RTLD_DEFAULT, name);
    return dfu_perf_observatory_lookup_route(name, address, "direct");
}

static void load_sdl_symbols(void)
{
    sdl_was_init_pointer =
        (sdl_was_init_fn)lookup_handle(sdl_handle, "SDL_WasInit");
    sdl_init_subsystem_pointer = (sdl_init_subsystem_fn)lookup_handle(
        sdl_handle, "SDL_InitSubSystem");
    sdl_quit_subsystem_pointer = (sdl_quit_subsystem_fn)lookup_handle(
        sdl_handle, "SDL_QuitSubSystem");
    sdl_set_hint_pointer =
        (sdl_set_hint_fn)lookup_handle(sdl_handle, "SDL_SetHint");
    sdl_gl_set_attribute_pointer = (sdl_gl_set_attribute_fn)lookup_handle(
        sdl_handle, "SDL_GL_SetAttribute");
    sdl_get_desktop_display_mode_pointer =
        (sdl_get_desktop_display_mode_fn)lookup_handle(
            sdl_handle, "SDL_GetDesktopDisplayMode");
    sdl_create_window_pointer = (sdl_create_window_fn)lookup_handle(
        sdl_handle, "SDL_CreateWindow");
    sdl_destroy_window_pointer = (sdl_destroy_window_fn)lookup_handle(
        sdl_handle, "SDL_DestroyWindow");
    sdl_gl_create_context_pointer = (sdl_gl_create_context_fn)lookup_handle(
        sdl_handle, "SDL_GL_CreateContext");
    sdl_gl_delete_context_pointer = (sdl_gl_delete_context_fn)lookup_handle(
        sdl_handle, "SDL_GL_DeleteContext");
    sdl_gl_make_current_pointer = (sdl_gl_make_current_fn)lookup_handle(
        sdl_handle, "SDL_GL_MakeCurrent");
    sdl_gl_get_current_context_pointer =
        (sdl_gl_get_current_context_fn)lookup_handle(
            sdl_handle, "SDL_GL_GetCurrentContext");
    sdl_gl_get_current_window_pointer =
        (sdl_gl_get_current_window_fn)lookup_handle(
            sdl_handle, "SDL_GL_GetCurrentWindow");
    sdl_gl_get_drawable_size_pointer =
        (sdl_gl_get_drawable_size_fn)lookup_handle(
            sdl_handle, "SDL_GL_GetDrawableSize");
    sdl_get_window_size_pointer =
        (sdl_get_window_size_fn)lookup_handle(sdl_handle, "SDL_GetWindowSize");
    sdl_gl_swap_window_pointer = (sdl_gl_swap_window_fn)lookup_handle(
        sdl_handle, "SDL_GL_SwapWindow");
    sdl_pump_events_pointer =
        (sdl_pump_events_fn)lookup_handle(sdl_handle, "SDL_PumpEvents");
    sdl_poll_event_pointer =
        (sdl_poll_event_fn)lookup_handle(sdl_handle, "SDL_PollEvent");
    sdl_gl_load_library_pointer = (sdl_gl_load_library_fn)lookup_handle(
        sdl_handle, "SDL_GL_LoadLibrary");
    sdl_gl_unload_library_pointer = (sdl_gl_unload_library_fn)lookup_handle(
        sdl_handle, "SDL_GL_UnloadLibrary");
    sdl_gl_reset_attributes_pointer =
        (sdl_gl_reset_attributes_fn)lookup_handle(
            sdl_handle, "SDL_GL_ResetAttributes");
    sdl_gl_set_swap_interval_pointer =
        (sdl_gl_set_swap_interval_fn)lookup_handle(
            sdl_handle, "SDL_GL_SetSwapInterval");
    sdl_get_current_video_driver_pointer =
        (sdl_get_current_video_driver_fn)lookup_handle(
            sdl_handle, "SDL_GetCurrentVideoDriver");
    sdl_get_error_pointer =
        (sdl_get_error_fn)lookup_handle(sdl_handle, "SDL_GetError");
    sdl_clear_error_pointer =
        (sdl_clear_error_fn)lookup_handle(sdl_handle, "SDL_ClearError");
    sdl_show_cursor_pointer =
        (sdl_show_cursor_fn)lookup_handle(sdl_handle, "SDL_ShowCursor");
    sdl_game_controller_event_state_pointer =
        (sdl_game_controller_event_state_fn)lookup_handle(
            sdl_handle, "SDL_GameControllerEventState");
    sdl_joystick_event_state_pointer =
        (sdl_joystick_event_state_fn)lookup_handle(
            sdl_handle, "SDL_JoystickEventState");
    sdl_num_joysticks_pointer =
        (sdl_num_joysticks_fn)lookup_handle(sdl_handle, "SDL_NumJoysticks");
    sdl_joystick_name_for_index_pointer =
        (sdl_joystick_name_for_index_fn)lookup_handle(
            sdl_handle, "SDL_JoystickNameForIndex");
    sdl_joystick_get_device_guid_pointer =
        (sdl_joystick_get_device_guid_fn)lookup_handle(
            sdl_handle, "SDL_JoystickGetDeviceGUID");
    sdl_joystick_get_guid_string_pointer =
        (sdl_joystick_get_guid_string_fn)lookup_handle(
            sdl_handle, "SDL_JoystickGetGUIDString");
    sdl_joystick_get_device_vendor_pointer =
        (sdl_joystick_get_device_u16_fn)lookup_handle(
            sdl_handle, "SDL_JoystickGetDeviceVendor");
    sdl_joystick_get_device_product_pointer =
        (sdl_joystick_get_device_u16_fn)lookup_handle(
            sdl_handle, "SDL_JoystickGetDeviceProduct");
    sdl_joystick_get_device_product_version_pointer =
        (sdl_joystick_get_device_u16_fn)lookup_handle(
            sdl_handle, "SDL_JoystickGetDeviceProductVersion");
    sdl_joystick_get_device_type_pointer =
        (sdl_joystick_get_device_type_fn)lookup_handle(
            sdl_handle, "SDL_JoystickGetDeviceType");
    sdl_joystick_get_device_instance_id_pointer =
        (sdl_joystick_get_device_instance_id_fn)lookup_handle(
            sdl_handle, "SDL_JoystickGetDeviceInstanceID");
    sdl_joystick_path_for_index_pointer =
        (sdl_joystick_path_for_index_fn)lookup_handle(
            sdl_handle, "SDL_JoystickPathForIndex");
    sdl_is_game_controller_pointer =
        (sdl_is_game_controller_fn)lookup_handle(sdl_handle,
                                                 "SDL_IsGameController");
    sdl_game_controller_name_for_index_pointer =
        (sdl_game_controller_name_for_index_fn)lookup_handle(
            sdl_handle, "SDL_GameControllerNameForIndex");
    sdl_game_controller_mapping_for_guid_pointer =
        (sdl_game_controller_mapping_for_guid_fn)lookup_handle(
            sdl_handle, "SDL_GameControllerMappingForGUID");
    sdl_free_pointer = (sdl_free_fn)lookup_handle(sdl_handle, "SDL_free");
    sdl_game_controller_open_pointer =
        (sdl_game_controller_open_fn)lookup_handle(
            sdl_handle, "SDL_GameControllerOpen");
    /* Optional: without it the loader can only use whatever mapping database
     * the SDL build was compiled with, which is what left unknown pads on the
     * positional guess. */
    sdl_game_controller_add_mappings_pointer =
        (int (*)(const char *))lookup_handle(
            sdl_handle, "SDL_GameControllerAddMappingsFromFile");
    sdl_joystick_open_pointer =
        (sdl_joystick_open_fn)lookup_handle(sdl_handle, "SDL_JoystickOpen");
    sdl_game_controller_get_button_pointer =
        (sdl_game_controller_get_button_fn)lookup_handle(
            sdl_handle, "SDL_GameControllerGetButton");
    sdl_game_controller_get_axis_pointer =
        (sdl_game_controller_get_axis_fn)lookup_handle(
            sdl_handle, "SDL_GameControllerGetAxis");
    sdl_game_controller_update_pointer =
        (sdl_game_controller_update_fn)lookup_handle(
            sdl_handle, "SDL_GameControllerUpdate");
    sdl_joystick_update_pointer =
        (sdl_joystick_update_fn)lookup_handle(sdl_handle, "SDL_JoystickUpdate");
    sdl_game_controller_close_pointer =
        (sdl_game_controller_close_fn)lookup_handle(
            sdl_handle, "SDL_GameControllerClose");
    sdl_joystick_close_pointer =
        (sdl_joystick_close_fn)lookup_handle(sdl_handle, "SDL_JoystickClose");
}

static int sdl_symbols_complete(void)
{
    return sdl_init_subsystem_pointer && sdl_quit_subsystem_pointer &&
           sdl_gl_set_attribute_pointer && sdl_get_desktop_display_mode_pointer &&
           sdl_create_window_pointer && sdl_destroy_window_pointer &&
           sdl_gl_create_context_pointer && sdl_gl_delete_context_pointer &&
           sdl_gl_make_current_pointer && sdl_gl_get_current_context_pointer &&
           sdl_gl_get_current_window_pointer &&
           sdl_gl_get_drawable_size_pointer && sdl_gl_swap_window_pointer &&
           sdl_get_current_video_driver_pointer;
}

static int set_owned_selector(const char *name, const char *value, int *owned)
{
    const char *existing = getenv(name);
    if (existing && strcmp(existing, value) != 0)
        return -1;
    if (!existing) {
        if (setenv(name, value, 1) != 0)
            return -1;
        *owned = 1;
    }
    return 0;
}

static int dfu_host_headless_requested(void)
{
#if defined(__aarch64__)
    return 0;
#else
    /* Host regression tests must not seize or display a visible window.  A
     * deliberate opt-in is required for a developer visual diagnostic. */
    const char *visible = getenv("DFU_HOST_VISIBLE_TESTS");
    return !(visible && strcmp(visible, "1") == 0);
#endif
}

static void restore_sdl_selectors(void)
{
    if (sdl_selector_video_owned)
        (void)unsetenv("SDL_VIDEODRIVER");
    if (sdl_selector_egl_owned)
        (void)unsetenv("SDL_VIDEO_EGL_DRIVER");
    if (sdl_selector_gl_owned)
        (void)unsetenv("SDL_VIDEO_GL_DRIVER");
    sdl_selector_video_owned = 0;
    sdl_selector_egl_owned = 0;
    sdl_selector_gl_owned = 0;
}

static void sdl_cleanup(void)
{
    if (sdl_root_context && sdl_gl_get_current_context_pointer &&
        sdl_gl_get_current_context_pointer() == sdl_root_context)
        dfu_perf_observatory_release_current_queries();
    /* The queue owns GL objects; destroy them while the context is current. */
    dfu_present_queue_shutdown();
    /* Also cover prepare-time failures after the virtual device was created;
     * normal shutdown calls this once before entering sdl_cleanup, so this is
     * intentionally idempotent. */
    dfu_automated_input_shutdown();
    dfu_input_shutdown();
    dfu_visual_cursor_renderer_reset();
    sdl_facade_active = 0;
    sdl_current_context = NULL;
    sdl_last_context = NULL;
    pthread_mutex_lock(&dfu_osk_model_lock);
    dfu_osk_published_valid = 0;
    pthread_mutex_unlock(&dfu_osk_model_lock);
    pthread_mutex_lock(&sdl_context_lock);
    sdl_window_context = NULL;
    sdl_window_presented = 0;
    sdl_window_swap_inflight = 0;
    sdl_guest_swap_calls = 0;
    sdl_host_swap_calls = 0;
    sdl_first_guest_swap_ns = 0;
    sdl_last_guest_swap_ns = 0;
    sdl_first_host_swap_ns = 0;
    sdl_last_host_swap_ns = 0;
    sdl_events_pumped = 0;
    sdl_input_diag_button_events = 0;
    sdl_input_diag_axis_events = 0;
    sdl_input_diag_pump_calls = 0;
    sdl_input_diag_snapshot_count = 0;
    sdl_input_diag_active = 0;
    sdl_input_diag_pump_reported = 0;
    sdl_input_diag_device_reported = 0;
    sdl_quit_events = 0;
    sdl_focus_lost_events = 0;
    sdl_focus_gained_events = 0;
    sdl_device_removed_events = 0;
    sdl_drawable_resize_events = 0;
    sdl_swap_handoff_attempts = 0;
    sdl_swap_handoff_failures = 0;
    sdl_swap_handoff_restores = 0;
    sdl_swap_handoff_restore_failures = 0;
    phase24_pop_barrier_seen = 0;
    phase24_pop_timestamp_ns = 0;
    phase24_pop_frame = 0;
    phase24_post_pop_present_count = 0;
    phase24_first_post_pop_frame = 0;
    phase24_third_post_pop_frame = 0;
    phase24_post_pop_capture_requested = 0;
    pthread_mutex_unlock(&sdl_context_lock);
    if (sdl_window && sdl_gl_make_current_pointer)
        (void)dfu_sdl_gl_make_current(sdl_window, NULL);
    if (sdl_root_context && sdl_gl_delete_context_pointer)
        dfu_sdl_gl_delete_context(sdl_root_context);
    if (sdl_window && sdl_destroy_window_pointer)
        sdl_destroy_window_pointer(sdl_window);
    sdl_root_context = NULL;
    sdl_window = NULL;
    if (sdl_gl_library_loaded_by_loader && sdl_gl_unload_library_pointer)
        sdl_gl_unload_library_pointer();
    sdl_gl_library_loaded_by_loader = 0;
    if (sdl_input_initialized_by_loader && sdl_quit_subsystem_pointer)
        sdl_quit_subsystem_pointer(SDL_INIT_GAMECONTROLLER |
                                   SDL_INIT_JOYSTICK);
    sdl_input_initialized_by_loader = 0;
    if (sdl_video_initialized_by_loader && sdl_quit_subsystem_pointer)
        sdl_quit_subsystem_pointer(SDL_INIT_VIDEO);
    sdl_video_initialized_by_loader = 0;
    restore_sdl_selectors();
    sdl_window_width = 0;
    sdl_window_height = 0;
    sdl_drawable_width = 0;
    sdl_drawable_height = 0;
}

static void graphics_failure(dfu_graphics_status *status, const char *text)
{
    if (!status)
        return;
    status->stage = DFU_GRAPHICS_FAILED;
    snprintf(status->failure, sizeof(status->failure), "%s", text);
    status->egl_error = sdl_facade_active
                            ? sdl_facade_error
                            : (egl_get_error_pointer ? egl_get_error_pointer()
                                                      : 0);
    dfu_diag_emit("graphics-failure", status->failure);
    if (sdl_get_error_pointer) {
        const char *error = sdl_get_error_pointer();
        if (error && *error)
            dfu_diag_emit("sdl-error", error);
    }
    {
        char error[32];
        (void)snprintf(error, sizeof(error), "%d", status->egl_error);
        dfu_diag_emit("egl-error", error);
    }
}

void dfu_graphics_status_init(dfu_graphics_status *status)
{
    dfu_graphics_quit_requested = 0;
    dfu_perf_observatory_set_dashboard_visible(0);
    dfu_performance_osd_reset(&dfu_input_performance);
    dfu_frame_proof_mode = -1;
    __atomic_store_n(&dfu_frame_proof_requests, 0u, __ATOMIC_RELAXED);
    phase24_pop_barrier_seen = 0;
    phase24_pop_timestamp_ns = 0;
    phase24_pop_frame = 0;
    phase24_post_pop_present_count = 0;
    phase24_first_post_pop_frame = 0;
    phase24_third_post_pop_frame = 0;
    phase24_post_pop_capture_requested = 0;
    if (!status)
        return;
    memset(status, 0, sizeof(*status));
    status->stage = DFU_GRAPHICS_NOT_ATTEMPTED;
}

void dfu_graphics_request_quit(void)
{
    if (dfu_graphics_quit_requested)
        return;
    dfu_graphics_quit_requested = 1;
    dfu_diag_emit("graceful-exit",
                  "request=double-start-select result=accepted");
}

static int prepare_sdl(dfu_graphics_status *status, int width, int height)
{
    EGLDisplay raw_display;
    EGLSurface raw_surface;
    EGLContext raw_context;
    egl_get_current_display_fn get_current_display;
    egl_get_current_surface_fn get_current_surface;
    egl_get_current_context_fn get_current_context;
    EGLint client_version = 0;
    const int host_headless = dfu_host_headless_requested();
    int window_width = width > 0 ? width : 640;
    int window_height = height > 0 ? height : 480;
    int was_initialized = sdl_was_init_pointer &&
                          sdl_was_init_pointer(SDL_INIT_VIDEO) != 0;
    /* A pre-set provider selector is an operator choice, not a launch error:
     * record the conflict and let SDL run with what it was given. */
    if (set_owned_selector("SDL_VIDEO_EGL_DRIVER", "libEGL.so.1",
                           &sdl_selector_egl_owned) != 0 ||
        set_owned_selector("SDL_VIDEO_GL_DRIVER", "libGLESv2.so.2",
                           &sdl_selector_gl_owned) != 0) {
        dfu_input_failure_diagnostics_log(
            "SDL-provider-selector state=preset-conflict action=fallback "
            "egl=%s gl=%s",
            getenv("SDL_VIDEO_EGL_DRIVER") ? getenv("SDL_VIDEO_EGL_DRIVER")
                                           : "unset",
            getenv("SDL_VIDEO_GL_DRIVER") ? getenv("SDL_VIDEO_GL_DRIVER")
                                          : "unset");
    }
    const char *session_wayland = getenv("WAYLAND_DISPLAY");
    const char *session_x11 = getenv("DISPLAY");
    /* A compositor session owns DRM master, so KMSDRM cannot initialize there.
     * Leave the driver to the session (Wayland/X11) and only fall back to
     * KMSDRM when the environment names no compositor at all. */
    int compositor_session = (session_wayland && *session_wayland) ||
                             (session_x11 && *session_x11);
    if (!host_headless && !compositor_session && !getenv("SDL_VIDEODRIVER") &&
        access("/dev/dri/card0", F_OK) == 0 &&
        set_owned_selector("SDL_VIDEODRIVER", "kmsdrm",
                           &sdl_selector_video_owned) != 0) {
        dfu_input_failure_diagnostics_log(
            "SDL-video-selector state=setup-failed action=fallback driver=%s",
            getenv("SDL_VIDEODRIVER") ? getenv("SDL_VIDEODRIVER") : "unset");
    }
    if (sdl_set_hint_pointer) {
        (void)sdl_set_hint_pointer("SDL_OPENGL_ES_DRIVER", "1");
        (void)sdl_set_hint_pointer("SDL_VIDEO_X11_FORCE_EGL", "1");
    }
    /* Guest input preparation is deferred to the first event pump.  A splash
     * launch only needs a presentable surface; it must not create the
     * automated-input uinput source or open controllers it never reads. */
    dfu_diag_set_last_operation("SDL_InitSubSystem:video");
    int video_initialized = sdl_init_subsystem_pointer(SDL_INIT_VIDEO) == 0;
    if (!video_initialized) {
        /* Autodetect failed.  Retry once with KMSDRM, but only when the port
         * owns the selector: overwriting a value the frontend or the operator
         * chose would change what restore_sdl_selectors has to put back.  The
         * retry is skipped in host-headless mode, which exists so a desktop
         * test run never seizes a DRM device. */
        const char *current_driver = getenv("SDL_VIDEODRIVER");
        int have_driver = current_driver && *current_driver;
        if (!host_headless && !have_driver &&
            access("/dev/dri/card0", F_OK) == 0) {
            (void)setenv("SDL_VIDEODRIVER", "kmsdrm", 1);
            sdl_selector_video_owned = 1;
            dfu_input_failure_diagnostics_log(
                "SDL-video-selector state=retry driver=kmsdrm");
            video_initialized = sdl_init_subsystem_pointer(SDL_INIT_VIDEO) == 0;
            if (video_initialized) {
                /* The first attempt's error would otherwise be re-emitted by
                 * any later, unrelated graphics failure. */
                if (sdl_clear_error_pointer)
                    sdl_clear_error_pointer();
            }
        }
    }
    if (!video_initialized) {
        graphics_failure(status, "SDL video initialization failed");
        return -1;
    }
    sdl_video_initialized_by_loader = !was_initialized;
    status->sdl_video_initialized = 1;
    if (sdl_gl_load_library_pointer) {
        dfu_diag_set_last_operation("SDL_GL_LoadLibrary:libGLESv2.so.2");
        if (sdl_gl_load_library_pointer("libGLESv2.so.2") != 0) {
            graphics_failure(status, "SDL GLES library load failed");
            return -1;
        }
        sdl_gl_library_loaded_by_loader = 1;
    }
    if (sdl_gl_reset_attributes_pointer)
        sdl_gl_reset_attributes_pointer();
    if (sdl_gl_set_attribute_pointer(SDL_GL_CONTEXT_PROFILE_MASK,
                                     SDL_GL_CONTEXT_PROFILE_ES) < 0 ||
        sdl_gl_set_attribute_pointer(SDL_GL_CONTEXT_MAJOR_VERSION, 3) < 0 ||
        sdl_gl_set_attribute_pointer(SDL_GL_CONTEXT_MINOR_VERSION, 0) < 0 ||
        sdl_gl_set_attribute_pointer(SDL_GL_RED_SIZE, 8) < 0 ||
        sdl_gl_set_attribute_pointer(SDL_GL_GREEN_SIZE, 8) < 0 ||
        sdl_gl_set_attribute_pointer(SDL_GL_BLUE_SIZE, 8) < 0 ||
        sdl_gl_set_attribute_pointer(SDL_GL_ALPHA_SIZE, 8) < 0 ||
        sdl_gl_set_attribute_pointer(SDL_GL_DEPTH_SIZE, 24) < 0 ||
        sdl_gl_set_attribute_pointer(SDL_GL_STENCIL_SIZE, 8) < 0 ||
        sdl_gl_set_attribute_pointer(SDL_GL_DOUBLEBUFFER, 1) < 0) {
        graphics_failure(status, "SDL GLES context attributes failed");
        return -1;
    }
    if (!host_headless && sdl_get_desktop_display_mode_pointer) {
        sdl_display_mode mode;
        memset(&mode, 0, sizeof(mode));
        if (sdl_get_desktop_display_mode_pointer(0, &mode) == 0 &&
            mode.width > 0 && mode.height > 0 && mode.width <= 16384 &&
            mode.height <= 16384) {
            window_width = mode.width;
            window_height = mode.height;
        }
    }
    dfu_diag_set_last_operation("SDL_CreateWindow:KMSDRM");
    unsigned window_flags = SDL_WINDOW_OPENGL;
    if (host_headless)
        window_flags |= SDL_WINDOW_HIDDEN;
    else
        window_flags |= SDL_WINDOW_SHOWN | SDL_WINDOW_FULLSCREEN_DESKTOP;
    sdl_window = sdl_create_window_pointer(
        "Daggerfall Unity", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        window_width, window_height,
        window_flags);
    if (!sdl_window) {
        graphics_failure(status, "SDL window creation failed");
        return -1;
    }
    sdl_window_width = window_width;
    sdl_window_height = window_height;
    dfu_input_update_event_geometry();
    {
        /* Announce the guest's own resolution before the guest resolves any GL
         * entry point: the framebuffer veneer is chosen at that moment.  The
         * drawable size is not queried yet at this point, and the guest size is
         * compared against it to decide whether a scaling target is needed, so
         * the window size stands in for it here: on this backend they are the
         * same surface. */
        int guest_width = 0;
        int guest_height = 0;

        if (dfu_input_guest_size(&guest_width, &guest_height))
            dfu_present_queue_set_guest_size(guest_width, guest_height,
                                             sdl_drawable_width > 0
                                                 ? sdl_drawable_width
                                                 : sdl_window_width,
                                             sdl_drawable_height > 0
                                                 ? sdl_drawable_height
                                                 : sdl_window_height);
    }
    status->sdl_window_created = 1;
    /* The frontend leaves its own pointer on the DRM cursor plane and the
     * KMSDRM backend would keep drawing it over the game; the port has its own
     * guest cursor. */
    if (sdl_show_cursor_pointer)
        (void)sdl_show_cursor_pointer(0);
    dfu_diag_set_last_operation("SDL_GL_CreateContext:GLES3");
    sdl_root_context = dfu_sdl_gl_create_context(sdl_window);
    if (!sdl_root_context) {
        graphics_failure(status, "SDL GLES context creation failed");
        return -1;
    }
    dfu_diag_set_last_operation("SDL_GL_MakeCurrent");
    if (dfu_sdl_gl_make_current(sdl_window, sdl_root_context) != 0 ||
        sdl_gl_get_current_window_pointer() != sdl_window ||
        sdl_gl_get_current_context_pointer() != sdl_root_context) {
        graphics_failure(status, "SDL current context validation failed");
        return -1;
    }
    status->sdl_context_current = 1;
    /* Lab override: the guest sets its own swap interval later, so apply the
     * requested present mode to the fresh context as well.  The real EGL
     * display needs it too; SDL only stores the value. */
    if (sdl_gl_set_swap_interval_pointer &&
        dfu_swap_interval_override(1) == 0) {
        (void)sdl_gl_set_swap_interval_pointer(0);
        dfu_apply_real_swap_interval(0);
    }
    sdl_drawable_width = 0;
    sdl_drawable_height = 0;
    sdl_gl_get_drawable_size_pointer(sdl_window, &sdl_drawable_width,
                                     &sdl_drawable_height);
    if (sdl_drawable_width <= 0 || sdl_drawable_height <= 0 ||
        sdl_drawable_width > 16384 || sdl_drawable_height > 16384) {
        graphics_failure(status, "SDL drawable is invalid");
        return -1;
    }
    if (dfu_present_queue_enabled())
        (void)dfu_present_queue_init(sdl_drawable_width, sdl_drawable_height);
    get_current_display = (egl_get_current_display_fn)raw_egl_lookup(
        "eglGetCurrentDisplay");
    get_current_surface = (egl_get_current_surface_fn)raw_egl_lookup(
        "eglGetCurrentSurface");
    get_current_context = (egl_get_current_context_fn)raw_egl_lookup(
        "eglGetCurrentContext");
    if (!get_current_display || !get_current_surface || !get_current_context) {
        graphics_failure(status, "EGL current-state entry point missing");
        return -1;
    }
    raw_display = get_current_display();
    raw_surface = get_current_surface(EGL_DRAW);
    raw_context = get_current_context();
    if (!raw_display || !raw_surface || !raw_context) {
        graphics_failure(status, "SDL EGL current state is incomplete");
        return -1;
    }
    const char *driver = sdl_get_current_video_driver_pointer();
    if (!driver || !*driver) {
        graphics_failure(status, "SDL video driver unavailable");
        return -1;
    }
    dfu_diag_emit("graphics-sdl-driver", driver);
    status->stage = DFU_GRAPHICS_EGL_INITIALIZED;
    dfu_diag_emit("graphics-egl", "initialized-via-sdl-current");
    egl_query_context_fn query_context =
        (egl_query_context_fn)raw_egl_lookup("eglQueryContext");
    if (!query_context || !query_context(raw_display, raw_context,
                                         EGL_CONTEXT_CLIENT_VERSION,
                                         &client_version) ||
        client_version != 3) {
        graphics_failure(status, "SDL EGL client context is not ES3");
        return -1;
    }
    status->context_client_version = client_version;
    dfu_diag_emit("graphics-context-client-version", "3");
    status->stage = DFU_GRAPHICS_CONTEXT_CREATED;
    typedef const unsigned char *(*gl_get_string_fn)(unsigned);
    gl_get_string_fn get_string =
        (gl_get_string_fn)lookup_handle(gles_handle, "glGetString");
    const unsigned char *gles_version = get_string ? get_string(0x1f02) : NULL;
    if (!gles_version || !*gles_version) {
        graphics_failure(status, "GLES version query failed");
        return -1;
    }
    snprintf(status->gles_version, sizeof(status->gles_version), "%s",
             (const char *)gles_version);
    dfu_diag_emit("graphics-gl-version", status->gles_version);
    if (dfu_frame_trace_armed()) {
        struct { unsigned char major, minor, patch; } version = {0};
        typedef void (*get_version_fn)(void *);
        get_version_fn get_version = (get_version_fn)lookup_handle(sdl_handle, "SDL_GetVersion");
        Dl_info sdl_info = {0}, egl_info = {0}, gl_info = {0};
        if (get_version) get_version(&version);
        (void)dladdr((void *)sdl_init_subsystem_pointer, &sdl_info);
        (void)dladdr(raw_egl_lookup("eglGetDisplay"), &egl_info);
        (void)dladdr((void *)get_string, &gl_info);
        const unsigned char *vendor = get_string ? get_string(0x1f00) : NULL;
        const unsigned char *renderer = get_string ? get_string(0x1f01) : NULL;
        fprintf(stderr, "DFU_NATIVE_PROVIDER SDL=%u.%u.%u SDL_path=%s EGL_path=%s GLES_path=%s vendor=%s renderer=%s video=%s\n",
                version.major, version.minor, version.patch,
                sdl_info.dli_fname ? sdl_info.dli_fname : "UNKNOWN",
                egl_info.dli_fname ? egl_info.dli_fname : "UNKNOWN",
                gl_info.dli_fname ? gl_info.dli_fname : "UNKNOWN",
                vendor ? (const char *)vendor : "UNKNOWN",
                renderer ? (const char *)renderer : "UNKNOWN", driver);
    }
    dfu_perf_observatory_capture_gl_capabilities(gles_handle);
    status->width = sdl_drawable_width;
    status->height = sdl_drawable_height;
    dfu_android_window_set_size(status->width, status->height);
    dfu_diag_emit("graphics-sdl-window", "real-window");
    dfu_diag_emit("graphics-sdl-drawable", "valid");
    dfu_diag_emit("graphics-drawable", "valid");
    status->stage = DFU_GRAPHICS_DRAWABLE_VALID;
    sdl_facade_active = 1;
    display = (EGLDisplay)&sdl_display_tag;
    surface = EGL_NO_SURFACE;
    context = EGL_NO_CONTEXT;
    return 0;
}

static int prepare_raw_egl(dfu_graphics_status *status, int width, int height)
{
    static const EGLint config_attributes[] = {
        EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT_KHR,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
        EGL_ALPHA_SIZE, 8, EGL_NONE,
    };
    EGLint context_attributes[] = {
        EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE,
    };
    EGLint pbuffer_attributes[] = {
        EGL_WIDTH, width > 0 ? width : 640,
        EGL_HEIGHT, height > 0 ? height : 480,
        EGL_NONE,
    };
    EGLConfig config = NULL;
    EGLint config_count = 0;
    EGLint major = 0;
    EGLint minor = 0;
    egl_get_display_fn get_display =
        (egl_get_display_fn)raw_egl_lookup("eglGetDisplay");
    egl_initialize_fn initialize =
        (egl_initialize_fn)raw_egl_lookup("eglInitialize");
    egl_bind_api_fn bind_api = (egl_bind_api_fn)raw_egl_lookup("eglBindAPI");
    egl_choose_config_fn choose_config =
        (egl_choose_config_fn)raw_egl_lookup("eglChooseConfig");
    egl_create_context_fn create_context =
        (egl_create_context_fn)raw_egl_lookup("eglCreateContext");
    egl_query_context_fn query_context =
        (egl_query_context_fn)raw_egl_lookup("eglQueryContext");
    egl_create_pbuffer_fn create_pbuffer =
        (egl_create_pbuffer_fn)raw_egl_lookup("eglCreatePbufferSurface");
    egl_make_current_pointer =
        (egl_make_current_fn)raw_egl_lookup("eglMakeCurrent");
    egl_destroy_surface_pointer =
        (egl_destroy_surface_fn)raw_egl_lookup("eglDestroySurface");
    egl_destroy_context_pointer =
        (egl_destroy_context_fn)raw_egl_lookup("eglDestroyContext");
    egl_terminate_pointer =
        (egl_terminate_fn)raw_egl_lookup("eglTerminate");
    egl_get_error_pointer =
        (egl_get_error_fn)raw_egl_lookup("eglGetError");
    if (!get_display || !initialize || !bind_api || !choose_config ||
        !create_context || !query_context || !create_pbuffer ||
        !egl_make_current_pointer) {
        graphics_failure(status, "EGL entry-point set incomplete");
        return -1;
    }
    dfu_diag_set_last_operation("eglGetDisplay");
    display = get_display(EGL_DEFAULT_DISPLAY);
    if (!display || !initialize(display, &major, &minor)) {
        graphics_failure(status, "eglInitialize failed");
        display = NULL;
        return -1;
    }
    status->stage = DFU_GRAPHICS_EGL_INITIALIZED;
    dfu_diag_emit("graphics-egl", "initialized");
    dfu_diag_set_last_operation("eglBindAPI+eglChooseConfig:ES3");
    if (!bind_api(EGL_OPENGL_ES_API) ||
        !choose_config(display, config_attributes, &config, 1,
                       &config_count) || config_count < 1) {
        graphics_failure(status, "EGL ES3 config selection failed");
        goto fail;
    }
    dfu_diag_emit("graphics-config", "ES3");
    dfu_diag_set_last_operation("eglCreateContext:ES3");
    context = create_context(display, config, NULL, context_attributes);
    if (!context) {
        graphics_failure(status, "eglCreateContext failed");
        goto fail;
    }
    if (!query_context(display, context, EGL_CONTEXT_CLIENT_VERSION,
                       &status->context_client_version) ||
        status->context_client_version != 3) {
        graphics_failure(status, "EGL client context is not ES3");
        goto fail;
    }
    dfu_diag_emit("graphics-context-client-version", "3");
    status->stage = DFU_GRAPHICS_CONTEXT_CREATED;
    dfu_diag_set_last_operation("eglCreatePbufferSurface+eglMakeCurrent");
    surface = create_pbuffer(display, config, pbuffer_attributes);
    if (!surface || !egl_make_current_pointer(display, surface, surface,
                                               context)) {
        graphics_failure(status, "EGL drawable/current surface failed");
        goto fail;
    }
    status->width = pbuffer_attributes[1];
    status->height = pbuffer_attributes[3];
    typedef const unsigned char *(*gl_get_string_fn)(unsigned);
    gl_get_string_fn get_string =
        (gl_get_string_fn)lookup_handle(gles_handle, "glGetString");
    const unsigned char *gles_version = get_string ? get_string(0x1f02) : NULL;
    if (!gles_version || !*gles_version) {
        graphics_failure(status, "GLES version query failed");
        goto fail;
    }
    snprintf(status->gles_version, sizeof(status->gles_version), "%s",
             (const char *)gles_version);
    dfu_diag_emit("graphics-gl-version", status->gles_version);
    dfu_perf_observatory_capture_gl_capabilities(gles_handle);
    dfu_android_window_set_size(status->width, status->height);
    dfu_diag_emit("graphics-drawable", "valid");
    status->stage = DFU_GRAPHICS_DRAWABLE_VALID;
    return 0;

fail:
    /* A failed raw-EGL prepare must not leave the display or its DRM master
     * owned: the next launch attempt and the frontend handoff both depend on
     * this path releasing what it acquired. */
    if (display && context && egl_make_current_pointer)
        (void)egl_make_current_pointer(display, NULL, NULL, NULL);
    if (display && surface && egl_destroy_surface_pointer)
        (void)egl_destroy_surface_pointer(display, surface);
    if (display && context && egl_destroy_context_pointer)
        (void)egl_destroy_context_pointer(display, context);
    if (display && egl_terminate_pointer)
        (void)egl_terminate_pointer(display);
    surface = NULL;
    context = NULL;
    display = NULL;
    status->stage = DFU_GRAPHICS_FAILED;
    dfu_diag_emit("graphics-raw-egl", "released-after-failure");
    return -1;
}

int dfu_graphics_prepare(dfu_graphics_status *status, int width, int height)
{
    static const char *const sdl_names[] = {
        "libSDL2-2.0.so.0", "libSDL2.so", NULL,
    };
    if (!status)
        return -1;
    dfu_graphics_status_init(status);
    status->requested_client_version = 3;
    dfu_diag_emit("graphics-requested-gles", "3");
    dfu_diag_set_last_operation("graphics-provider-lookup");
    if (!sdl_handle)
        sdl_handle = open_first(sdl_names);
    status->sdl_provider_found = sdl_handle != NULL;
    ensure_provider_handles();
    native_egl_current_context = (egl_get_current_context_fn)lookup_handle(
        egl_handle, "eglGetCurrentContext");
    dfu_perf_observatory_set_current_context_getter(graphics_native_current_context);
    dfu_perf_observatory_set_egl_get_proc_address(
        (dfu_perf_egl_get_proc_address_fn)lookup_handle(
            egl_handle, "eglGetProcAddress"));
    status->egl_provider_found = egl_handle != NULL;
    status->gles_provider_found = gles_handle != NULL;
    if (!status->egl_provider_found || !status->gles_provider_found) {
        graphics_failure(status, "EGL/GLES provider not found");
        return -1;
    }
    snprintf(status->provider, sizeof(status->provider), "%s%s",
             status->sdl_provider_found ? "SDL2+" : "", "EGL/GLES3");
    dfu_diag_emit("graphics-provider", status->provider);
    status->stage = DFU_GRAPHICS_PROVIDER_FOUND;
    egl_get_error_pointer =
        (egl_get_error_fn)raw_egl_lookup("eglGetError");
    if (status->sdl_provider_found) {
        load_sdl_symbols();
        status->sdl_event_pump_available =
            sdl_pump_events_pointer && sdl_poll_event_pointer;
        if (!sdl_symbols_complete()) {
            graphics_failure(status, "SDL provider entry-point set incomplete");
            return -1;
        }
        if (prepare_sdl(status, width, height) == 0)
            return 0;
        sdl_cleanup();
        return -1;
    }
    return prepare_raw_egl(status, width, height);
}

int dfu_graphics_present_once(dfu_graphics_status *status)
{
    if (!status || status->stage < DFU_GRAPHICS_DRAWABLE_VALID)
        return -1;
    if (sdl_facade_active) {
        uint64_t guest_swap_calls;
        uint64_t host_swap_calls;
        pthread_mutex_lock(&sdl_context_lock);
        guest_swap_calls = sdl_guest_swap_calls;
        host_swap_calls = sdl_host_swap_calls;
        status->first_guest_swap_ns = sdl_first_guest_swap_ns;
        status->last_guest_swap_ns = sdl_last_guest_swap_ns;
        status->first_host_swap_ns = sdl_first_host_swap_ns;
        status->last_host_swap_ns = sdl_last_host_swap_ns;
        status->sdl_events_pumped = sdl_events_pumped;
        status->sdl_quit_events = sdl_quit_events;
        status->sdl_focus_lost_events = sdl_focus_lost_events;
        status->sdl_focus_gained_events = sdl_focus_gained_events;
        status->sdl_device_removed_events = sdl_device_removed_events;
        pthread_mutex_unlock(&sdl_context_lock);
        status->guest_swap_calls = guest_swap_calls;
        status->host_swap_calls = host_swap_calls;
        status->sdl_event_pump_available =
            sdl_pump_events_pointer && sdl_poll_event_pointer;
        if (host_swap_calls > 0) {
            int first_observation = status->stage != DFU_GRAPHICS_FIRST_PRESENT;
            status->stage = DFU_GRAPHICS_FIRST_PRESENT;
            if (first_observation)
                dfu_diag_emit("graphics-present", "guest-egl-swap");
            return 0;
        }
        /* nxgl, Oceanhorn, and Gunbrick all make the real swap call the
         * presentation boundary.  This function is only an observer after
         * nativeRender returns; it must never create a second host swap when
         * the guest did not reach eglSwapBuffers. */
        return -1;
    }
    /* A raw pbuffer fallback has no authentic window present boundary. */
    return -1;
}

/* Re-read the live drawable after a window/mode change.  The size was captured
 * once at prepare time, so a mode change used to leave every overlay drawing
 * against a stale target (and the cursor permanently skipped).  Re-query both
 * SDL sizes, republish them, refresh the window surface the facade hands to
 * the guest, and re-bound the pointer state to the new window geometry. */
static int dfu_graphics_refresh_drawable_size(void)
{
    int drawable_width = 0;
    int drawable_height = 0;
    int previous_window_width;
    int previous_window_height;
    int changed = 0;
    char detail[128];

    if (!sdl_window || !sdl_gl_get_drawable_size_pointer)
        return 0;
    previous_window_width = sdl_window_width;
    previous_window_height = sdl_window_height;
    dfu_input_update_event_geometry();
    if (sdl_window_width != previous_window_width ||
        sdl_window_height != previous_window_height)
        changed = 1;
    sdl_gl_get_drawable_size_pointer(sdl_window, &drawable_width,
                                     &drawable_height);
    if (drawable_width <= 0 || drawable_height <= 0 ||
        drawable_width > 16384 || drawable_height > 16384) {
        dfu_input_diag("drawable-refresh=rejected invalid-size");
        return 0;
    }
    pthread_mutex_lock(&sdl_context_lock);
    if (drawable_width != sdl_drawable_width ||
        drawable_height != sdl_drawable_height) {
        dfu_sdl_context *window_context = sdl_window_context;
        dfu_sdl_surface *window_surface =
            window_context ? facade_surface(window_context->draw) : NULL;

        sdl_drawable_width = drawable_width;
        sdl_drawable_height = drawable_height;
        /* The guest queries the live window surface through the facade. */
        if (window_surface) {
            window_surface->width = drawable_width;
            window_surface->height = drawable_height;
        }
        changed = 1;
    }
    pthread_mutex_unlock(&sdl_context_lock);
    if (!changed)
        return 0;
    __atomic_add_fetch(&sdl_drawable_resize_events, 1u, __ATOMIC_RELAXED);
    dfu_input_update_pointer_geometry();
    /* The guest's declared buffer size is the screen Unity lays out
     * against.  A later drawable refresh must not replace it with the
     * panel size, or the managed UI is clipped by the guest FBO. */
    dfu_android_drawable_size_refresh(sdl_drawable_width, sdl_drawable_height);
    (void)snprintf(detail, sizeof(detail),
                   "drawable-refresh=window=%dx%d drawable=%dx%d",
                   sdl_window_width, sdl_window_height, sdl_drawable_width,
                   sdl_drawable_height);
    dfu_input_diag(detail);
    return 1;
}

static void dfu_input_diag_event_snapshot(void)
{
    static const uint64_t pump_thresholds[] = {300u, 900u, 1800u};
    uint64_t pump_calls = 0;
    uint64_t all_events = 0;
    uint64_t button_events = 0;
    uint64_t axis_events = 0;
    unsigned sample = 0;

    if (!sdl_input_diag_active)
        return;
    pthread_mutex_lock(&sdl_context_lock);
    if (sdl_input_diag_snapshot_count <
            sizeof(pump_thresholds) / sizeof(pump_thresholds[0]) &&
        sdl_input_diag_pump_calls >=
            pump_thresholds[sdl_input_diag_snapshot_count]) {
        sample = ++sdl_input_diag_snapshot_count;
        pump_calls = sdl_input_diag_pump_calls;
        all_events = sdl_events_pumped;
        button_events = sdl_input_diag_button_events;
        axis_events = sdl_input_diag_axis_events;
    }
    pthread_mutex_unlock(&sdl_context_lock);

    if (sample != 0u)
        dfu_input_failure_diagnostics_log(
            "SDL-event-snapshot sample=%u pump-calls=%" PRIu64
            " all-events=%" PRIu64 " button-events=%" PRIu64
            " axis-events=%" PRIu64,
            sample, pump_calls, all_events, button_events, axis_events);
}

int dfu_graphics_pump_events(uint64_t *events_pumped, uint64_t *quit_events,
                             uint64_t *focus_lost_events,
                             uint64_t *focus_gained_events,
                             uint64_t *device_removed_events)
{
    dfu_sdl_event event;
    uint64_t batch_events = 0;
    uint64_t batch_button_events = 0;
    uint64_t batch_axis_events = 0;
    uint64_t batch_quit_events = 0;
    uint64_t batch_focus_lost_events = 0;
    uint64_t batch_focus_gained_events = 0;
    uint64_t batch_device_removed_events = 0;

    if (!sdl_facade_active || !sdl_pump_events_pointer ||
        !sdl_poll_event_pointer) {
        if (!sdl_input_diag_pump_reported) {
            dfu_input_failure_diagnostics_log(
                "SDL-event-pump state=unavailable facade=%d pump=%d poll=%d",
                sdl_facade_active, sdl_pump_events_pointer != NULL,
                sdl_poll_event_pointer != NULL);
            sdl_input_diag_pump_reported = 1;
        }
        return -1;
    }
    if (!sdl_input_diag_pump_reported) {
        dfu_input_failure_diagnostics_log(
            "SDL-event-pump state=available facade=1 pump=1 poll=1");
        sdl_input_diag_pump_reported = 1;
    }
    /* The first pump is the authentic guest input boundary. */
    dfu_input_prepare_once();
    if (sdl_input_diag_active) {
        pthread_mutex_lock(&sdl_context_lock);
        ++sdl_input_diag_pump_calls;
        pthread_mutex_unlock(&sdl_context_lock);
    }
#if defined(DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME)
    dfu_controller_settings_refresh_gate();
#endif
    dfu_input_update_event_geometry();
    dfu_input_refresh_live_viewport();
    dfu_phase26_mapping_drain_evdev();
    sdl_pump_events_pointer();
    while (sdl_poll_event_pointer(&event) != 0) {
        /* Capture the raw physical button and its identity/filter decision
         * before the handler can discard a mismatched or duplicate event. */
        dfu_input_phase13_observe_button_event(&event);
        dfu_input_phase26_observe_sdl_event(&event);
        dfu_input_handle_event(&event);
        /* Counters are accumulated locally for this pump and published once at
         * the end.  Taking the shared context lock around every dispatch
         * stalled the presenting thread for the whole of an event burst. */
        ++batch_events;
        if (event.type == SDL_JOYBUTTONDOWN ||
            event.type == SDL_JOYBUTTONUP ||
            event.type == SDL_CONTROLLERBUTTONDOWN ||
            event.type == SDL_CONTROLLERBUTTONUP)
            ++batch_button_events;
        else if (event.type == SDL_JOYAXISMOTION ||
                 event.type == SDL_CONTROLLERAXISMOTION)
            ++batch_axis_events;
        if (event.type == SDL_QUIT) {
            ++batch_quit_events;
        } else if (event.type == SDL_WINDOWEVENT) {
            if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST)
                ++batch_focus_lost_events;
            else if (event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED)
                ++batch_focus_gained_events;
            else if (event.window.event == SDL_WINDOWEVENT_RESIZED ||
                     event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
                (void)dfu_graphics_refresh_drawable_size();
            }
        } else if (event.type == SDL_JOYDEVICEREMOVED ||
                   event.type == SDL_CONTROLLERDEVICEREMOVED) {
            ++batch_device_removed_events;
        }
        if (dfu_graphics_quit_requested)
            break;
    }
    pthread_mutex_lock(&sdl_context_lock);
    sdl_events_pumped += batch_events;
    sdl_input_diag_button_events += batch_button_events;
    sdl_input_diag_axis_events += batch_axis_events;
    sdl_quit_events += batch_quit_events;
    sdl_focus_lost_events += batch_focus_lost_events;
    sdl_focus_gained_events += batch_focus_gained_events;
    sdl_device_removed_events += batch_device_removed_events;
    pthread_mutex_unlock(&sdl_context_lock);
    dfu_input_diag_event_snapshot();
    if (dfu_graphics_quit_requested)
        return DFU_GRAPHICS_PUMP_QUIT;
    if (dfu_input_osk && dfu_osk_is_visible(dfu_input_osk))
        (void)dfu_osk_tick(dfu_input_osk, dfu_graphics_monotonic_nanos());
    if (dfu_input_poll() != 0)
        return DFU_GRAPHICS_PUMP_AUTOMATED_ABORT;
#if defined(DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME)
    dfu_controller_settings_sync_osk();
    dfu_controller_settings_tick(&dfu_input_controller_settings,
                                 dfu_graphics_monotonic_nanos());
#endif
    if (dfu_graphics_quit_requested)
        return DFU_GRAPHICS_PUMP_QUIT;
    /* Publish the frame's OSK state once, after every mutation this pump made,
     * so the presenting thread never reads the model while it is changing. */
    dfu_osk_publish_draw_state();
    pthread_mutex_lock(&sdl_context_lock);
    if (events_pumped)
        *events_pumped = sdl_events_pumped;
    if (quit_events)
        *quit_events = sdl_quit_events;
    if (focus_lost_events)
        *focus_lost_events = sdl_focus_lost_events;
    if (focus_gained_events)
        *focus_gained_events = sdl_focus_gained_events;
    if (device_removed_events)
        *device_removed_events = sdl_device_removed_events;
    pthread_mutex_unlock(&sdl_context_lock);
    return 0;
}

void dfu_graphics_shutdown(dfu_graphics_status *status)
{
    dfu_input_failure_diagnostics_log(
        "SDL-event-summary button-events=%" PRIu64 " axis-events=%" PRIu64
        " all-events=%" PRIu64 " quit-events=%" PRIu64
        " device-removed=%" PRIu64,
        sdl_input_diag_button_events, sdl_input_diag_axis_events,
        sdl_events_pumped, sdl_quit_events, sdl_device_removed_events);
    /* Always-on handoff receipt.  A failed cross-thread make_current keeps the
     * guest-visible EGL_TRUE but presents nothing, so the attempt, the miss and
     * the displaced-binding restore are counted for the whole run and reported
     * once here. */
    {
        uint64_t handoff_attempts =
            __atomic_load_n(&sdl_swap_handoff_attempts, __ATOMIC_RELAXED);
        uint64_t handoff_failures =
            __atomic_load_n(&sdl_swap_handoff_failures, __ATOMIC_RELAXED);
        uint64_t handoff_restores =
            __atomic_load_n(&sdl_swap_handoff_restores, __ATOMIC_RELAXED);
        uint64_t handoff_restore_failures = __atomic_load_n(
            &sdl_swap_handoff_restore_failures, __ATOMIC_RELAXED);
        uint64_t drawable_resizes =
            __atomic_load_n(&sdl_drawable_resize_events, __ATOMIC_RELAXED);
        char detail[192];

        dfu_input_failure_diagnostics_log(
            "SDL-swap-handoff attempts=%" PRIu64 " failures=%" PRIu64
            " restores=%" PRIu64 " restore-failures=%" PRIu64
            " drawable-resizes=%" PRIu64,
            handoff_attempts, handoff_failures, handoff_restores,
            handoff_restore_failures, drawable_resizes);
        (void)snprintf(detail, sizeof(detail),
                       "attempts=%" PRIu64 " failures=%" PRIu64
                       " restores=%" PRIu64 " restore-failures=%" PRIu64
                       " drawable-resizes=%" PRIu64,
                       handoff_attempts, handoff_failures, handoff_restores,
                       handoff_restore_failures, drawable_resizes);
        dfu_diag_emit("graphics-swap-handoff", detail);
    }
    dfu_automated_input_shutdown();
    if (sdl_facade_active || sdl_window || sdl_root_context) {
        sdl_cleanup();
        display = NULL;
        surface = NULL;
        context = NULL;
    } else {
        if (display && context && egl_make_current_pointer)
            (void)egl_make_current_pointer(display, NULL, NULL, NULL);
        if (display && surface && egl_destroy_surface_pointer)
            (void)egl_destroy_surface_pointer(display, surface);
        if (display && context && egl_destroy_context_pointer)
            (void)egl_destroy_context_pointer(display, context);
        if (display && egl_terminate_pointer)
            (void)egl_terminate_pointer(display);
        display = NULL;
        surface = NULL;
        context = NULL;
    }
    if (status)
        dfu_graphics_status_init(status);
}

const char *dfu_graphics_stage_string(dfu_graphics_stage stage)
{
    switch (stage) {
    case DFU_GRAPHICS_NOT_ATTEMPTED: return "not-attempted";
    case DFU_GRAPHICS_PROVIDER_FOUND: return "provider-found";
    case DFU_GRAPHICS_EGL_INITIALIZED: return "egl-initialized";
    case DFU_GRAPHICS_CONTEXT_CREATED: return "context-created";
    case DFU_GRAPHICS_DRAWABLE_VALID: return "drawable-valid";
    case DFU_GRAPHICS_FIRST_PRESENT: return "first-present";
    case DFU_GRAPHICS_FAILED: return "failed";
    default: return "unknown";
    }
}
