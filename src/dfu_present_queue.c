/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Queue presentation for the KMSDRM path.  See dfu_present_queue.h.
 *
 * The module owns three GBM buffers imported as EGLImages and used as FBO
 * colour targets.  The guest renders into fbo[frame % 3]; at the guest swap we
 * fence that frame and flip the previous one, so the render thread never waits
 * for the GPU to finish the frame it just submitted.  The first flip also
 * discovers the active CRTC by trying each id from DRM resources.
 */
#include "dfu_present_queue.h"
#include "dfu_graphics.h"

#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

typedef void *EGLDisplay;
typedef void *EGLConfig;
typedef void *EGLSurface;
typedef void *EGLContext;
typedef void *EGLImageKHR;
typedef void *EGLSyncKHR;
typedef unsigned int EGLBoolean;
typedef unsigned int EGLenum;
typedef int EGLint;
typedef unsigned int GLenum;
typedef unsigned int GLuint;
typedef int GLint;
typedef int GLsizei;
typedef void GLvoid;

#define EGL_NO_DISPLAY ((EGLDisplay)0)
#define EGL_NO_IMAGE_KHR ((EGLImageKHR)0)
#define EGL_NO_SYNC_KHR ((EGLSyncKHR)0)
#define EGL_NO_CONTEXT ((EGLContext)0)

#define EGL_WIDTH 0x3057
#define EGL_HEIGHT 0x3056
#define EGL_NONE 0x3038
#define EGL_LINUX_DMA_BUF_EXT 0x3270
#define EGL_LINUX_DRM_FOURCC_EXT 0x3271
#define EGL_DMA_BUF_PLANE0_FD_EXT 0x3272
#define EGL_DMA_BUF_PLANE0_OFFSET_EXT 0x3273
#define EGL_DMA_BUF_PLANE0_PITCH_EXT 0x3274
#define EGL_SYNC_FENCE_KHR 0x30F9
#define EGL_SYNC_FLUSH_COMMANDS_BIT_KHR 0x0001
#define EGL_TIMEOUT_EXPIRED_KHR 0x30F5
#define EGL_CONDITION_SATISFIED_KHR 0x30F6
#define EGL_ALREADY_SIGNALED_KHR 0x30F2

#define GL_TEXTURE_2D 0x0DE1
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_NEAREST 0x2600
#define GL_FRAMEBUFFER 0x8D40
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_RENDERBUFFER 0x8D41
#define GL_DEPTH24_STENCIL8 0x88F0
#define GL_DEPTH_STENCIL_ATTACHMENT 0x821A
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#define GL_TEXTURE_BINDING_2D 0x8069
#define GL_RENDERBUFFER_BINDING 0x8CA7
#define DRM_FORMAT_XRGB8888 0x34325258u
#define DRM_MODE_PAGE_FLIP_EVENT 0x01u
#define GBM_BO_USE_SCANOUT (1u << 0)
#define GBM_BO_USE_RENDERING (1u << 2)
#define GBM_FORMAT_XRGB8888 DRM_FORMAT_XRGB8888
#define GL_READ_FRAMEBUFFER 0x8CA8
#define GL_DRAW_FRAMEBUFFER 0x8CA9
#define GL_READ_FRAMEBUFFER_BINDING 0x8CAA
#define GL_DRAW_FRAMEBUFFER_BINDING 0x8CA6
#define GL_SCISSOR_TEST 0x0C11
#define GL_COLOR_BUFFER_BIT 0x00004000
#define GL_RGBA 0x1908
#define GL_UNSIGNED_BYTE 0x1401
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_LINEAR 0x2601
#define PQ_MODE_BLIT 1
#define PQ_MODE_FBO 2

typedef struct _drmModeRes {
    int count_fbs;
    uint32_t *fbs;
    int count_crtcs;
    uint32_t *crtcs;
    int count_connectors;
    uint32_t *connectors;
    int count_encoders;
    uint32_t *encoders;
    uint32_t min_width;
    uint32_t max_width;
    uint32_t min_height;
    uint32_t max_height;
} drmModeRes;

typedef struct _drmModeCrtcHead {
    uint32_t crtc_id;
    uint32_t buffer_id;
} drmModeCrtcHead;

typedef struct _drmEventContext {
    int version;
    void (*vblank_handler)(int fd, unsigned int sequence, unsigned int tv_sec,
                           unsigned int tv_usec, void *user_data);
    void (*page_flip_handler)(int fd, unsigned int sequence, unsigned int tv_sec,
                              unsigned int tv_usec, void *user_data);
} drmEventContext;

struct gbm_device;
struct gbm_bo;
union gbm_bo_handle {
    void *ptr;
    int32_t s32;
    uint32_t u32;
    int64_t s64;
    uint64_t u64;
};

typedef struct gbm_device *(*gbm_create_device_fn)(int fd);
typedef void (*gbm_device_destroy_fn)(struct gbm_device *gbm);
typedef struct gbm_bo *(*gbm_bo_create_fn)(struct gbm_device *gbm, uint32_t width,
                                           uint32_t height, uint32_t format,
                                           uint32_t flags);
typedef void (*gbm_bo_destroy_fn)(struct gbm_bo *bo);
typedef union gbm_bo_handle (*gbm_bo_get_handle_fn)(struct gbm_bo *bo);
typedef uint32_t (*gbm_bo_get_stride_fn)(struct gbm_bo *bo);
typedef int (*gbm_bo_get_fd_fn)(struct gbm_bo *bo);

typedef EGLImageKHR (*egl_create_image_fn)(EGLDisplay dpy, EGLContext ctx,
                                           EGLenum target, void *buffer,
                                           const EGLint *attrib_list);
typedef EGLBoolean (*egl_destroy_image_fn)(EGLDisplay dpy, EGLImageKHR image);
typedef EGLSyncKHR (*egl_create_sync_fn)(EGLDisplay dpy, EGLenum type,
                                         const void *attrib_list);
typedef EGLint (*egl_client_wait_sync_fn)(EGLDisplay dpy, EGLSyncKHR sync,
                                          EGLint flags, uint64_t timeout);
typedef EGLBoolean (*egl_destroy_sync_fn)(EGLDisplay dpy, EGLSyncKHR sync);
typedef void (*gl_image_target_texture_fn)(GLenum target, void *image);
typedef void (*gl_bind_framebuffer_fn)(GLenum target, GLuint framebuffer);
typedef void (*gl_gen_framebuffers_fn)(GLsizei n, GLuint *ids);
typedef void (*gl_delete_framebuffers_fn)(GLsizei n, const GLuint *ids);
typedef void (*gl_framebuffer_texture2d_fn)(GLenum target, GLenum attachment,
                                            GLenum textarget, GLuint texture,
                                            GLint level);
typedef GLenum (*gl_check_framebuffer_status_fn)(GLenum target);
typedef void (*gl_gen_textures_fn)(GLsizei n, GLuint *ids);
typedef void (*gl_delete_textures_fn)(GLsizei n, const GLuint *ids);
typedef void (*gl_bind_texture_fn)(GLenum target, GLuint texture);
typedef void (*gl_tex_parameteri_fn)(GLenum target, GLenum pname, GLint param);
typedef void (*gl_finish_fn)(void);
typedef void (*gl_clear_color_fn)(float r, float g, float b, float a);
typedef void (*gl_clear_fn)(GLenum mask);
typedef void (*gl_blit_framebuffer_fn)(GLint srcX0, GLint srcY0,
                                       GLint srcX1, GLint srcY1,
                                       GLint dstX0, GLint dstY0,
                                       GLint dstX1, GLint dstY1,
                                       GLenum mask, GLenum filter);
typedef void (*gl_get_integerv_fn)(GLenum pname, GLint *params);
typedef unsigned char (*gl_is_enabled_fn)(GLenum cap);
typedef void (*gl_enable_fn)(GLenum cap);
typedef void (*gl_disable_fn)(GLenum cap);
typedef void (*gl_read_pixels_fn)(GLint x, GLint y, GLsizei w,
                                  GLsizei h, GLenum format,
                                  GLenum type, void *pixels);
typedef GLenum (*gl_get_error_fn)(void);
typedef void (*gl_gen_renderbuffers_fn)(GLsizei n, GLuint *ids);
typedef void (*gl_delete_renderbuffers_fn)(GLsizei n, const GLuint *ids);
typedef void (*gl_bind_renderbuffer_fn)(GLenum target, GLuint rb);
typedef void (*gl_renderbuffer_storage_fn)(GLenum target, GLenum format,
                                           GLsizei width, GLsizei height);
typedef void (*gl_framebuffer_renderbuffer_fn)(GLenum target, GLenum attachment,
                                               GLenum renderbuffertarget,
                                               GLuint renderbuffer);
typedef void (*gl_tex_image_2d_fn)(GLenum target, GLint level,
                                   GLint internalformat, GLsizei width,
                                   GLsizei height, GLint border, GLenum format,
                                   GLenum type, const void *pixels);

struct pq_slot {
    struct gbm_bo *bo;
    EGLImageKHR image;
    GLuint tex;
    GLuint fbo;
    GLuint depth_rb;
    uint32_t fb;
    EGLSyncKHR fence;
    int fence_valid;
};

static int enabled_state = -1;
static int present_mode;
static int active;
static int width_px;
static int height_px;
static int drm_fd = -1;
static int dup_fd_owned;
static struct gbm_device *gbm_dev;
static EGLDisplay egl_dpy = EGL_NO_DISPLAY;
static struct pq_slot slots[3];
static int frame_index;
static uint32_t crtc_id;
static int crtc_known;
static int flip_inflight;
static volatile int flip_done;
static int flip_fail_streak;

static int wait_pending_flip(int timeout_ms);
static int flip_to(uint32_t fb);

static gbm_create_device_fn gbm_create_device_p;
static gbm_device_destroy_fn gbm_device_destroy_p;
static gbm_bo_create_fn gbm_bo_create_p;
static gbm_bo_destroy_fn gbm_bo_destroy_p;
static gbm_bo_get_handle_fn gbm_bo_get_handle_p;
static gbm_bo_get_stride_fn gbm_bo_get_stride_p;
static gbm_bo_get_fd_fn gbm_bo_get_fd_p;

static void *(*drm_mode_get_resources_p)(int fd);
static void (*drm_mode_free_resources_p)(drmModeRes *res);
static int (*drm_mode_add_fb_p)(int fd, uint32_t width, uint32_t height,
                                uint32_t depth, uint32_t bpp, uint32_t pitch,
                                uint32_t bo_handle, uint32_t *buf_id);
static int (*drm_mode_rm_fb_p)(int fd, uint32_t fb_id);
static int (*drm_mode_page_flip_p)(int fd, uint32_t crtc_id, uint32_t fb_id,
                                   uint32_t flags, void *user_data);
static int (*drm_handle_event_p)(int fd, drmEventContext *event_context);
static int (*drm_is_master_p)(int fd);
static void *(*drm_mode_get_crtc_p)(int fd, uint32_t crtc_id);
static void (*drm_mode_free_crtc_p)(void *crtc);

static egl_create_image_fn egl_create_image_p;
static egl_destroy_image_fn egl_destroy_image_p;
static egl_create_sync_fn egl_create_sync_p;
static egl_client_wait_sync_fn egl_client_wait_sync_p;
static egl_destroy_sync_fn egl_destroy_sync_p;
static gl_image_target_texture_fn gl_image_target_texture_p;
static gl_bind_framebuffer_fn gl_bind_framebuffer_p;
static gl_gen_framebuffers_fn gl_gen_framebuffers_p;
static gl_delete_framebuffers_fn gl_delete_framebuffers_p;
static gl_framebuffer_texture2d_fn gl_framebuffer_texture2d_p;
static gl_check_framebuffer_status_fn gl_check_framebuffer_status_p;
static gl_gen_textures_fn gl_gen_textures_p;
static gl_delete_textures_fn gl_delete_textures_p;
static gl_bind_texture_fn gl_bind_texture_p;
static gl_tex_parameteri_fn gl_tex_parameteri_p;
static gl_finish_fn gl_finish_p;
static gl_clear_color_fn gl_clear_color_p;
static gl_clear_fn gl_clear_p;
static gl_blit_framebuffer_fn gl_blit_framebuffer_p;
static gl_get_integerv_fn gl_get_integerv_p;
static gl_is_enabled_fn gl_is_enabled_p;
static gl_enable_fn gl_enable_p;
static gl_disable_fn gl_disable_p;
static gl_read_pixels_fn gl_read_pixels_p;
static gl_get_error_fn gl_get_error_p;
static gl_gen_renderbuffers_fn gl_gen_renderbuffers_p;
static gl_delete_renderbuffers_fn gl_delete_renderbuffers_p;
static gl_bind_renderbuffer_fn gl_bind_renderbuffer_p;
static gl_renderbuffer_storage_fn gl_renderbuffer_storage_p;
static gl_framebuffer_renderbuffer_fn gl_framebuffer_renderbuffer_p;
static gl_tex_image_2d_fn gl_tex_image_2d_p;

/* Guest render target.  The panel-sized window back buffer cannot serve a game
 * that runs at another resolution, so the guest is redirected into a texture of
 * its own size and the queue blits it onto the slot with independent X/Y
 * scaling.  All fields stay zero while the two sizes are equal, which keeps the
 * qualified present path byte-for-byte unchanged. */
static int guest_width;
static int guest_height;
static GLuint guest_fbo;
static GLuint guest_tex;
static GLuint guest_depth;

static void page_flip_handler(int fd, unsigned int sequence, unsigned int sec,
                              unsigned int usec, void *data)
{
    (void)fd; (void)sequence; (void)sec; (void)usec; (void)data;
    flip_done = 1;
}

int dfu_present_queue_enabled(void)
{
    if (enabled_state < 0) {
        const char *value = getenv("DFU_PRESENT_QUEUE");
        present_mode = 0;
        if (value && strcmp(value, "fbo") == 0)
            present_mode = PQ_MODE_FBO;
        else if (value && (strcmp(value, "1") == 0 ||
                           strcmp(value, "blit") == 0))
            present_mode = PQ_MODE_BLIT;
        enabled_state = present_mode ? 1 : 0;
    }
    return enabled_state;
}

/* True only when the guest itself renders into the queue buffers; the blit
 * mode leaves FBO 0 alone and therefore keeps every loader overlay working. */
int dfu_present_queue_redirects_guest(void)
{
    return active && present_mode == PQ_MODE_FBO && slots[0].fbo != 0;
}

int dfu_present_queue_active(void)
{
    return active;
}

static int find_card_fd(void)
{
    char path[64];
    char target[256];
    int first_fd = -1;
    int i;

    /* SDL holds DRM master on its own card0 fd; only a dup of that file
     * description inherits it, so pick the fd that actually reports master
     * and fall back to the first card0 match if the ioctl is unavailable. */
    for (i = 3; i < 1024; i++) {
        ssize_t len;
        int fd;
        snprintf(path, sizeof(path), "/proc/self/fd/%d", i);
        len = readlink(path, target, sizeof(target) - 1);
        if (len <= 0)
            continue;
        target[len] = '\0';
        if (strcmp(target, "/dev/dri/card0") != 0)
            continue;
        fd = dup(i);
        if (fd < 0)
            continue;
        (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
        if (drm_is_master_p && drm_is_master_p(fd)) {
            if (first_fd >= 0)
                close(first_fd);
            return fd;
        }
        if (first_fd < 0)
            first_fd = fd;
        else
            close(fd);
    }
    return first_fd;
}

static int resolve_symbols(void)
{
    void *gbm = dlopen("libgbm.so.1", RTLD_NOW | RTLD_LOCAL);
    void *drm = dlopen("libdrm.so.2", RTLD_NOW | RTLD_LOCAL);

    if (!gbm || !drm)
        return -1;
    gbm_create_device_p = (gbm_create_device_fn)dlsym(gbm, "gbm_create_device");
    gbm_device_destroy_p = (gbm_device_destroy_fn)dlsym(gbm, "gbm_device_destroy");
    gbm_bo_create_p = (gbm_bo_create_fn)dlsym(gbm, "gbm_bo_create");
    gbm_bo_destroy_p = (gbm_bo_destroy_fn)dlsym(gbm, "gbm_bo_destroy");
    gbm_bo_get_handle_p = (gbm_bo_get_handle_fn)dlsym(gbm, "gbm_bo_get_handle");
    gbm_bo_get_stride_p = (gbm_bo_get_stride_fn)dlsym(gbm, "gbm_bo_get_stride");
    gbm_bo_get_fd_p = (gbm_bo_get_fd_fn)dlsym(gbm, "gbm_bo_get_fd");

    drm_mode_get_resources_p = dlsym(drm, "drmModeGetResources");
    drm_mode_free_resources_p = dlsym(drm, "drmModeFreeResources");
    drm_mode_add_fb_p = dlsym(drm, "drmModeAddFB");
    drm_mode_rm_fb_p = dlsym(drm, "drmModeRmFB");
    drm_mode_page_flip_p = dlsym(drm, "drmModePageFlip");
    drm_handle_event_p = dlsym(drm, "drmHandleEvent");
    drm_is_master_p = (int (*)(int))dlsym(drm, "drmIsMaster");
    drm_mode_get_crtc_p = dlsym(drm, "drmModeGetCrtc");
    drm_mode_free_crtc_p = dlsym(drm, "drmModeFreeCrtc");

    /* SDL loads EGL/GLES local to its provider, so RTLD_DEFAULT does not see
     * them; resolve through the same handles the rest of the loader uses. */
    egl_create_image_p = (egl_create_image_fn)dfu_graphics_raw_egl_symbol(
        "eglCreateImageKHR");
    egl_destroy_image_p = (egl_destroy_image_fn)dfu_graphics_raw_egl_symbol(
        "eglDestroyImageKHR");
    egl_create_sync_p = (egl_create_sync_fn)dfu_graphics_raw_egl_symbol(
        "eglCreateSyncKHR");
    egl_client_wait_sync_p =
        (egl_client_wait_sync_fn)dfu_graphics_raw_egl_symbol(
            "eglClientWaitSyncKHR");
    egl_destroy_sync_p = (egl_destroy_sync_fn)dfu_graphics_raw_egl_symbol(
        "eglDestroySyncKHR");
    gl_image_target_texture_p =
        (gl_image_target_texture_fn)dfu_graphics_raw_gl_symbol(
            "glEGLImageTargetTexture2DOES");
    gl_bind_framebuffer_p = (gl_bind_framebuffer_fn)dfu_graphics_raw_gl_symbol(
        "glBindFramebuffer");
    gl_gen_framebuffers_p = (gl_gen_framebuffers_fn)dfu_graphics_raw_gl_symbol(
        "glGenFramebuffers");
    gl_tex_image_2d_p = (gl_tex_image_2d_fn)dfu_graphics_raw_gl_symbol(
        "glTexImage2D");
    gl_delete_framebuffers_p =
        (gl_delete_framebuffers_fn)dfu_graphics_raw_gl_symbol(
            "glDeleteFramebuffers");
    gl_framebuffer_texture2d_p =
        (gl_framebuffer_texture2d_fn)dfu_graphics_raw_gl_symbol(
            "glFramebufferTexture2D");
    gl_check_framebuffer_status_p =
        (gl_check_framebuffer_status_fn)dfu_graphics_raw_gl_symbol(
            "glCheckFramebufferStatus");
    gl_gen_textures_p = (gl_gen_textures_fn)dfu_graphics_raw_gl_symbol(
        "glGenTextures");
    gl_delete_textures_p = (gl_delete_textures_fn)dfu_graphics_raw_gl_symbol(
        "glDeleteTextures");
    gl_bind_texture_p = (gl_bind_texture_fn)dfu_graphics_raw_gl_symbol(
        "glBindTexture");
    gl_tex_parameteri_p = (gl_tex_parameteri_fn)dfu_graphics_raw_gl_symbol(
        "glTexParameteri");
    gl_finish_p = (gl_finish_fn)dfu_graphics_raw_gl_symbol("glFinish");
    gl_clear_color_p = (gl_clear_color_fn)dfu_graphics_raw_gl_symbol(
        "glClearColor");
    gl_clear_p = (gl_clear_fn)dfu_graphics_raw_gl_symbol("glClear");
    gl_blit_framebuffer_p =
        (gl_blit_framebuffer_fn)dfu_graphics_raw_gl_symbol(
            "glBlitFramebuffer");
    gl_get_integerv_p = (gl_get_integerv_fn)dfu_graphics_raw_gl_symbol(
        "glGetIntegerv");
    gl_is_enabled_p = (gl_is_enabled_fn)dfu_graphics_raw_gl_symbol(
        "glIsEnabled");
    gl_enable_p = (gl_enable_fn)dfu_graphics_raw_gl_symbol("glEnable");
    gl_disable_p = (gl_disable_fn)dfu_graphics_raw_gl_symbol("glDisable");
    gl_read_pixels_p = (gl_read_pixels_fn)dfu_graphics_raw_gl_symbol(
        "glReadPixels");
    gl_get_error_p = (gl_get_error_fn)dfu_graphics_raw_gl_symbol(
        "glGetError");
    gl_gen_renderbuffers_p =
        (gl_gen_renderbuffers_fn)dfu_graphics_raw_gl_symbol(
            "glGenRenderbuffers");
    gl_delete_renderbuffers_p =
        (gl_delete_renderbuffers_fn)dfu_graphics_raw_gl_symbol(
            "glDeleteRenderbuffers");
    gl_bind_renderbuffer_p =
        (gl_bind_renderbuffer_fn)dfu_graphics_raw_gl_symbol(
            "glBindRenderbuffer");
    gl_renderbuffer_storage_p =
        (gl_renderbuffer_storage_fn)dfu_graphics_raw_gl_symbol(
            "glRenderbufferStorage");
    gl_framebuffer_renderbuffer_p =
        (gl_framebuffer_renderbuffer_fn)dfu_graphics_raw_gl_symbol(
            "glFramebufferRenderbuffer");

    if (!gbm_create_device_p || !gbm_bo_create_p || !gbm_bo_get_handle_p ||
        !gbm_bo_get_stride_p || !gbm_bo_get_fd_p ||
        !drm_mode_get_resources_p || !drm_mode_page_flip_p ||
        !drm_handle_event_p || !drm_mode_add_fb_p ||
        !egl_create_image_p || !egl_create_sync_p ||
        !egl_client_wait_sync_p ||
        !gl_image_target_texture_p || !gl_bind_framebuffer_p ||
        !gl_gen_framebuffers_p || !gl_framebuffer_texture2d_p ||
        !gl_check_framebuffer_status_p || !gl_gen_textures_p ||
        !gl_bind_texture_p || !gl_gen_renderbuffers_p ||
        !gl_bind_renderbuffer_p || !gl_renderbuffer_storage_p ||
        !gl_framebuffer_renderbuffer_p)
        return -1;
    if (present_mode == PQ_MODE_BLIT && !gl_blit_framebuffer_p)
        return -1;
    return 0;
}

static int create_slot_drm(struct pq_slot *slot)
{
    slot->bo = gbm_bo_create_p(gbm_dev, (uint32_t)width_px, (uint32_t)height_px,
                               GBM_FORMAT_XRGB8888,
                               GBM_BO_USE_SCANOUT | GBM_BO_USE_RENDERING);
    if (!slot->bo)
        return -1;
    if (drm_mode_add_fb_p(drm_fd, (uint32_t)width_px, (uint32_t)height_px, 24, 32,
                          gbm_bo_get_stride_p(slot->bo),
                          gbm_bo_get_handle_p(slot->bo).u32, &slot->fb) != 0)
        return -1;
    return 0;
}

/* EGLImage association and the FBO live in the context that actually renders
 * the frame, which is not the prepare-time root context on this driver; the
 * objects are therefore created on the first present. */
static int create_slot_gl(struct pq_slot *slot)
{
    EGLint attrs[24];
    int n = 0;
    int fd;

    if (slot->fbo)
        return 0;
    fd = gbm_bo_get_fd_p(slot->bo);
    if (fd < 0)
        return -1;
    attrs[n++] = EGL_WIDTH; attrs[n++] = width_px;
    attrs[n++] = EGL_HEIGHT; attrs[n++] = height_px;
    attrs[n++] = EGL_LINUX_DRM_FOURCC_EXT; attrs[n++] = (EGLint)DRM_FORMAT_XRGB8888;
    attrs[n++] = EGL_DMA_BUF_PLANE0_FD_EXT; attrs[n++] = fd;
    attrs[n++] = EGL_DMA_BUF_PLANE0_OFFSET_EXT; attrs[n++] = 0;
    attrs[n++] = EGL_DMA_BUF_PLANE0_PITCH_EXT;
    attrs[n++] = (EGLint)gbm_bo_get_stride_p(slot->bo);
    attrs[n++] = EGL_NONE;
    slot->image = egl_create_image_p(egl_dpy, EGL_NO_CONTEXT,
                                     (EGLenum)EGL_LINUX_DMA_BUF_EXT, NULL, attrs);
    close(fd);
    if (slot->image == EGL_NO_IMAGE_KHR)
        return -1;
    /* The guest's GLES device caches bindings, so everything touched here is
     * saved and restored: this runs inside the guest's presenting context. */
    GLint previous_texture = 0;
    GLint previous_renderbuffer = 0;
    GLint previous_draw = 0;
    GLint previous_read = 0;
    if (gl_get_integerv_p) {
        gl_get_integerv_p(GL_TEXTURE_BINDING_2D, &previous_texture);
        gl_get_integerv_p(GL_RENDERBUFFER_BINDING, &previous_renderbuffer);
        gl_get_integerv_p(GL_DRAW_FRAMEBUFFER_BINDING, &previous_draw);
        gl_get_integerv_p(GL_READ_FRAMEBUFFER_BINDING, &previous_read);
    }
    gl_gen_textures_p(1, &slot->tex);
    gl_bind_texture_p(GL_TEXTURE_2D, slot->tex);
    gl_image_target_texture_p(GL_TEXTURE_2D, slot->image);
    if (gl_tex_parameteri_p) {
        gl_tex_parameteri_p(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        gl_tex_parameteri_p(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
    gl_gen_framebuffers_p(1, &slot->fbo);
    gl_bind_framebuffer_p(GL_FRAMEBUFFER, slot->fbo);
    gl_framebuffer_texture2d_p(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                               slot->tex, 0);
    gl_gen_renderbuffers_p(1, &slot->depth_rb);
    gl_bind_renderbuffer_p(GL_RENDERBUFFER, slot->depth_rb);
    gl_renderbuffer_storage_p(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width_px,
                              height_px);
    gl_framebuffer_renderbuffer_p(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                                  GL_RENDERBUFFER, slot->depth_rb);
    if (gl_check_framebuffer_status_p(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        gl_bind_texture_p(GL_TEXTURE_2D, (GLuint)previous_texture);
        gl_bind_renderbuffer_p(GL_RENDERBUFFER, (GLuint)previous_renderbuffer);
        gl_bind_framebuffer_p(GL_DRAW_FRAMEBUFFER, (GLuint)previous_draw);
        gl_bind_framebuffer_p(GL_READ_FRAMEBUFFER, (GLuint)previous_read);
        return -1;
    }
    if (gl_clear_color_p && gl_clear_p) {
        gl_clear_color_p(0.0f, 0.0f, 0.0f, 1.0f);
        gl_clear_p(GL_COLOR_BUFFER_BIT);
    }
    gl_bind_texture_p(GL_TEXTURE_2D, (GLuint)previous_texture);
    gl_bind_renderbuffer_p(GL_RENDERBUFFER, (GLuint)previous_renderbuffer);
    gl_bind_framebuffer_p(GL_DRAW_FRAMEBUFFER, (GLuint)previous_draw);
    gl_bind_framebuffer_p(GL_READ_FRAMEBUFFER, (GLuint)previous_read);
    return 0;
}

static int ensure_gl_slots(void)
{
    int i;

    for (i = 0; i < 3; i++) {
        if (create_slot_gl(&slots[i]) != 0) {
            fprintf(stderr, "PRESENT_QUEUE glsetup=FAIL slot=%d\n", i);
            return -1;
        }
    }
    /* create_slot_gl restores the guest's own draw/read bindings, so nothing
     * is forced here: the queue must not unbind a RenderTexture the guest
     * still has current at the swap boundary. */
    fprintf(stderr, "PRESENT_QUEUE glsetup=PASS slots=3\n");
    return 0;
}

int dfu_present_queue_init(int width, int height)
{
    int i;

    if (!dfu_present_queue_enabled() || active)
        return active ? 0 : -1;
    if (width <= 0 || height <= 0)
        return -1;
    width_px = width;
    height_px = height;
    if (resolve_symbols() != 0) {
        fprintf(stderr, "PRESENT_QUEUE init=FAIL reason=symbols\n");
        return -1;
    }
    drm_fd = find_card_fd();
    if (drm_fd < 0) {
        fprintf(stderr, "PRESENT_QUEUE init=FAIL reason=card-fd\n");
        return -1;
    }
    dup_fd_owned = 1;
    gbm_dev = gbm_create_device_p(drm_fd);
    if (!gbm_dev) {
        fprintf(stderr, "PRESENT_QUEUE init=FAIL reason=gbm-device\n");
        dfu_present_queue_shutdown();
        return -1;
    }
    {
        EGLDisplay (*get_current_display)(void) =
            (EGLDisplay (*)(void))dfu_graphics_raw_egl_symbol(
                "eglGetCurrentDisplay");
        egl_dpy = get_current_display ? get_current_display() : EGL_NO_DISPLAY;
    }
    if (egl_dpy == EGL_NO_DISPLAY) {
        fprintf(stderr, "PRESENT_QUEUE init=FAIL reason=egl-display\n");
        dfu_present_queue_shutdown();
        return -1;
    }
    for (i = 0; i < 3; i++) {
        if (create_slot_drm(&slots[i]) != 0) {
            fprintf(stderr, "PRESENT_QUEUE init=FAIL reason=slot-%d\n", i);
            dfu_present_queue_shutdown();
            return -1;
        }
    }
    active = 1;
    frame_index = 0;
    fprintf(stderr, "PRESENT_QUEUE init=PASS size=%dx%d slots=3 mode=%s\n",
            width, height, present_mode == PQ_MODE_FBO ? "fbo" : "blit");
    return 0;
}

void dfu_present_queue_bind_target(void)
{
    if (!active || present_mode != PQ_MODE_FBO || !gl_bind_framebuffer_p)
        return;
    gl_bind_framebuffer_p(GL_FRAMEBUFFER, slots[frame_index % 3].fbo);
}

static int guest_scaling_active(void)
{
    return guest_width > 0 && guest_height > 0 &&
           (guest_width != width_px || guest_height != height_px);
}

/* Create the guest target on first use, while a GL context is current. */
static int ensure_guest_target(void)
{
    GLint prev_draw = 0;
    GLint prev_read = 0;
    GLenum status;

    if (!guest_scaling_active())
        return 0;
    if (guest_fbo && guest_tex)
        return 1;
    if (!gl_tex_image_2d_p || !gl_gen_framebuffers_p ||
        !gl_gen_textures_p)
        (void)resolve_symbols();
    if (!gl_tex_image_2d_p || !gl_gen_textures_p || !gl_bind_texture_p ||
        !gl_gen_framebuffers_p || !gl_bind_framebuffer_p ||
        !gl_framebuffer_texture2d_p || !gl_gen_renderbuffers_p ||
        !gl_bind_renderbuffer_p || !gl_renderbuffer_storage_p ||
        !gl_framebuffer_renderbuffer_p || !gl_check_framebuffer_status_p) {
        fprintf(stderr, "PRESENT_QUEUE guest-target=FAIL reason=symbols\n");
        return -1;
    }
    if (gl_get_integerv_p) {
        gl_get_integerv_p(GL_READ_FRAMEBUFFER_BINDING, &prev_read);
        gl_get_integerv_p(GL_DRAW_FRAMEBUFFER_BINDING, &prev_draw);
    }
    gl_gen_textures_p(1, &guest_tex);
    gl_bind_texture_p(GL_TEXTURE_2D, guest_tex);
    if (gl_tex_parameteri_p) {
        gl_tex_parameteri_p(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gl_tex_parameteri_p(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl_tex_parameteri_p(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl_tex_parameteri_p(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    gl_tex_image_2d_p(GL_TEXTURE_2D, 0, GL_RGBA, guest_width, guest_height, 0,
                      GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    gl_gen_framebuffers_p(1, &guest_fbo);
    gl_bind_framebuffer_p(GL_FRAMEBUFFER, guest_fbo);
    gl_framebuffer_texture2d_p(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                               GL_TEXTURE_2D, guest_tex, 0);
    gl_gen_renderbuffers_p(1, &guest_depth);
    gl_bind_renderbuffer_p(GL_RENDERBUFFER, guest_depth);
    gl_renderbuffer_storage_p(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8,
                              guest_width, guest_height);
    gl_framebuffer_renderbuffer_p(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                                  GL_RENDERBUFFER, guest_depth);
    status = gl_check_framebuffer_status_p(GL_FRAMEBUFFER);
    gl_bind_texture_p(GL_TEXTURE_2D, 0);
    gl_bind_framebuffer_p(GL_READ_FRAMEBUFFER, (GLuint)prev_read);
    gl_bind_framebuffer_p(GL_DRAW_FRAMEBUFFER, (GLuint)prev_draw);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        fprintf(stderr, "PRESENT_QUEUE guest-target=FAIL status=0x%x\n",
                (unsigned)status);
        guest_fbo = 0;
        guest_tex = 0;
        return -1;
    }
    fprintf(stderr, "PRESENT_QUEUE guest-target=PASS size=%dx%d drawable=%dx%d\n",
            guest_width, guest_height, width_px, height_px);
    return 1;
}

void dfu_present_queue_set_guest_size(int width, int height, int drawable_width,
                                      int drawable_height)
{
    /* The drawable can follow a window change, so keep it current instead of
     * latching the value from the first call.  When the queue owns the
     * scanout, width_px/height_px are its buffer size and stay untouched. */
    if (drawable_width > 0 && drawable_height > 0 && !active) {
        width_px = drawable_width;
        height_px = drawable_height;
    }
    if (width < 0 || height < 0)
        return;
    if (width == guest_width && height == guest_height)
        return;
    guest_width = width;
    guest_height = height;
    /* The old target belongs to the previous resolution. Do not delete it
     * here: it may still be the guest's cached framebuffer 0, and the
     * resolution-change path has no guaranteed rebind before the next draw.
     * Dropping the handles lets the next target be created safely. */
    guest_fbo = 0;
    guest_tex = 0;
    guest_depth = 0;
    fprintf(stderr, "PRESENT_QUEUE guest-size=%dx%d drawable=%dx%d\n", width,
            height, width_px, height_px);
}

unsigned dfu_present_queue_map_fbo(unsigned framebuffer)
{
    if (framebuffer == 0 && guest_scaling_active()) {
        if (ensure_guest_target() > 0)
            return guest_fbo;
        return 0;
    }
    if (!active)
        return framebuffer;
    if (framebuffer == 0 && present_mode == PQ_MODE_FBO)
        return slots[frame_index % 3].fbo;
    return framebuffer;
}

/* Stretch the guest frame into the window back buffer.  Used by the ordinary
 * SDL present path when the guest resolution differs from the drawable. */
int dfu_present_queue_blit_guest_to_default(int dst_width, int dst_height)
{
    GLint prev_read = 0;
    GLint prev_draw = 0;
    int scissor = 0;

    if (!guest_scaling_active() || !guest_fbo || !gl_blit_framebuffer_p ||
        !gl_bind_framebuffer_p)
        return 0;
    if (dst_width <= 0 || dst_height <= 0)
        return 0;
    if (gl_get_integerv_p) {
        gl_get_integerv_p(GL_READ_FRAMEBUFFER_BINDING, &prev_read);
        gl_get_integerv_p(GL_DRAW_FRAMEBUFFER_BINDING, &prev_draw);
    }
    /* A guest scissor box is in guest pixels and would clip the stretch into
     * the drawable, leaving an uncovered band on the panel. */
    if (gl_is_enabled_p && gl_disable_p && gl_enable_p &&
        gl_is_enabled_p(GL_SCISSOR_TEST)) {
        scissor = 1;
        gl_disable_p(GL_SCISSOR_TEST);
    }
    gl_bind_framebuffer_p(GL_READ_FRAMEBUFFER, guest_fbo);
    gl_bind_framebuffer_p(GL_DRAW_FRAMEBUFFER, 0);
    gl_blit_framebuffer_p(0, 0, guest_width, guest_height, 0, 0, dst_width,
                          dst_height, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    if (scissor)
        gl_enable_p(GL_SCISSOR_TEST);
    gl_bind_framebuffer_p(GL_READ_FRAMEBUFFER, (GLuint)prev_read);
    gl_bind_framebuffer_p(GL_DRAW_FRAMEBUFFER, (GLuint)prev_draw);
    return 1;
}

static int wait_pending_flip(int timeout_ms)
{
    struct pollfd pfd;
    drmEventContext ev;

    if (!flip_inflight)
        return 1;
    pfd.fd = drm_fd;
    pfd.events = POLLIN;
    pfd.revents = 0;
    if (poll(&pfd, 1, timeout_ms) <= 0)
        return 0;
    memset(&ev, 0, sizeof(ev));
    ev.version = 2;
    ev.page_flip_handler = page_flip_handler;
    flip_done = 0;
    if (drm_handle_event_p(drm_fd, &ev) != 0)
        return 0;
    if (flip_done)
        flip_inflight = 0;
    return flip_done;
}

static int flip_to(uint32_t fb)
{
    drmModeRes *res;
    int i;

    if (crtc_known) {
        if (drm_mode_page_flip_p(drm_fd, crtc_id, fb, DRM_MODE_PAGE_FLIP_EVENT,
                                 NULL) != 0)
            return -1;
        flip_inflight = 1;
        flip_done = 0;
        return 0;
    }
    res = (drmModeRes *)drm_mode_get_resources_p(drm_fd);
    if (!res)
        return -1;
    /* The active CRTC is the one with a scanout buffer; a trial flip could be
     * accepted by an idle CRTC and then locked in for the whole process. */
    if (drm_mode_get_crtc_p) {
        for (i = 0; i < res->count_crtcs; i++) {
            drmModeCrtcHead *crtc = (drmModeCrtcHead *)drm_mode_get_crtc_p(
                drm_fd, res->crtcs[i]);
            int active = crtc && crtc->buffer_id != 0;
            if (crtc && drm_mode_free_crtc_p)
                drm_mode_free_crtc_p(crtc);
            if (active) {
                crtc_id = res->crtcs[i];
                crtc_known = 1;
                break;
            }
        }
    }
    if (!crtc_known && res->count_crtcs > 0) {
        /* No scanout query available: the only CRTC is the active one. */
        crtc_id = res->crtcs[0];
        crtc_known = 1;
    }
    if (drm_mode_free_resources_p)
        drm_mode_free_resources_p(res);
    if (!crtc_known)
        return -1;
    if (drm_mode_page_flip_p(drm_fd, crtc_id, fb, DRM_MODE_PAGE_FLIP_EVENT,
                             NULL) != 0)
        return -1;
    flip_inflight = 1;
    flip_done = 0;
    return 0;
}

/* Copy the finished guest frame from the window back buffer into the current
 * queue slot.  The guest never sees the queue buffers, so its own FBO state,
 * the loader overlays and the frame capture all keep working unchanged. */
static void present_blit_to_slot(int slot)
{
    GLint prev_read = 0;
    GLint prev_draw = 0;
    int scissor = 0;

    if (!gl_blit_framebuffer_p || !gl_get_integerv_p)
        return;
    gl_get_integerv_p(GL_READ_FRAMEBUFFER_BINDING, &prev_read);
    gl_get_integerv_p(GL_DRAW_FRAMEBUFFER_BINDING, &prev_draw);
    if (gl_is_enabled_p && gl_disable_p && gl_enable_p &&
        gl_is_enabled_p(GL_SCISSOR_TEST)) {
        scissor = 1;
        gl_disable_p(GL_SCISSOR_TEST);
    }
    gl_bind_framebuffer_p(GL_READ_FRAMEBUFFER,
                          guest_scaling_active() && guest_fbo ? guest_fbo : 0);
    gl_bind_framebuffer_p(GL_DRAW_FRAMEBUFFER, slots[slot].fbo);
    /* GL's window origin is bottom-left; the panel scans row 0 from the top,
     * so the copy has to invert Y or the picture appears upside down. */
    if (guest_scaling_active() && guest_fbo) {
        /* The guest rendered at its own resolution: stretch the whole frame
         * onto the panel instead of copying it one-to-one. */
        gl_blit_framebuffer_p(0, guest_height, guest_width, 0, 0, 0, width_px,
                              height_px, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    } else {
        gl_blit_framebuffer_p(0, height_px, width_px, 0, 0, 0, width_px,
                              height_px, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }
    if (scissor)
        gl_enable_p(GL_SCISSOR_TEST);
    gl_bind_framebuffer_p(GL_READ_FRAMEBUFFER, (GLuint)prev_read);
    gl_bind_framebuffer_p(GL_DRAW_FRAMEBUFFER, (GLuint)prev_draw);
}

int dfu_present_queue_submit(uint64_t *block_ns)
{
    struct timespec ts0, ts1;
    uint64_t start;
    int slot;
    EGLint status;

    if (!active)
        return -1;
    if (!slots[0].fbo && ensure_gl_slots() != 0) {
        fprintf(stderr, "PRESENT_QUEUE fallback=sdl reason=glsetup\n");
        active = 0;
        return -1;
    }
    clock_gettime(CLOCK_MONOTONIC, &ts0);
    start = (uint64_t)ts0.tv_sec * 1000000000ull + (uint64_t)ts0.tv_nsec;
    slot = frame_index % 3;
    if (present_mode == PQ_MODE_BLIT) {
        /* The slot about to be written was put on screen by the flip issued
         * two frames ago and is released when the flip issued last frame
         * lands. Waiting after the blit would tear that frame. */
        if (flip_inflight)
            (void)wait_pending_flip(20);
        present_blit_to_slot(slot);
        {
            /* Lab-only probe.  Parse the switch once: getenv per frame is a
             * documented no-go, and glGetError would consume the guest's own
             * pending error at the present boundary. */
            static int probe_enabled = -1;
            if (probe_enabled < 0)
                probe_enabled = getenv("DFU_PRESENT_PROBE") != NULL;
            if (probe_enabled && gl_read_pixels_p && gl_get_integerv_p &&
                (frame_index == 5 || (frame_index % 120) == 0)) {
                unsigned char win_px[4] = {0, 0, 0, 0};
                unsigned char slot_px[4] = {0, 0, 0, 0};
                GLint probe_prev_read = 0;

                gl_get_integerv_p(GL_READ_FRAMEBUFFER_BINDING, &probe_prev_read);
                gl_read_pixels_p(320, 240, 1, 1, 0x1908, 0x1401, win_px);
                gl_bind_framebuffer_p(GL_READ_FRAMEBUFFER, slots[slot].fbo);
                gl_read_pixels_p(320, 240, 1, 1, 0x1908, 0x1401, slot_px);
                gl_bind_framebuffer_p(GL_READ_FRAMEBUFFER,
                                      (GLuint)probe_prev_read);
                fprintf(stderr,
                        "PRESENT_PROBE frame=%d window=%02x%02x%02x "
                        "slot=%02x%02x%02x\n",
                        frame_index, win_px[0], win_px[1], win_px[2],
                        slot_px[0], slot_px[1], slot_px[2]);
            }
        }
    }
    if (slots[slot].fence && egl_destroy_sync_p) {
        egl_destroy_sync_p(egl_dpy, slots[slot].fence);
        slots[slot].fence = EGL_NO_SYNC_KHR;
        slots[slot].fence_valid = 0;
    }
    slots[slot].fence = egl_create_sync_p(egl_dpy, (EGLenum)EGL_SYNC_FENCE_KHR, NULL);
    if (slots[slot].fence != EGL_NO_SYNC_KHR)
        slots[slot].fence_valid = 1;

    if (frame_index >= 1) {
        int prev = (frame_index - 1) % 3;
        int gpu_ready = 1;
        if (slots[prev].fence_valid && egl_client_wait_sync_p) {
            int attempts = 0;
            status = egl_client_wait_sync_p(egl_dpy, slots[prev].fence,
                                            EGL_SYNC_FLUSH_COMMANDS_BIT_KHR, 0);
            while (status == EGL_TIMEOUT_EXPIRED_KHR && attempts++ < 2)
                status = egl_client_wait_sync_p(egl_dpy, slots[prev].fence,
                                                EGL_SYNC_FLUSH_COMMANDS_BIT_KHR,
                                                50000000ull);
            /* A frame that never signals is dropped rather than flipped
             * half-rendered; the next frame flips its own predecessor. */
            if (status == EGL_TIMEOUT_EXPIRED_KHR)
                gpu_ready = 0;
        }
        if (!slots[prev].fence_valid && gl_finish_p)
            gl_finish_p();
        if (gpu_ready) {
            if (flip_inflight)
                (void)wait_pending_flip(50);
            if (flip_to(slots[prev].fb) == 0) {
                flip_inflight = 1;
                flip_done = 0;
                flip_fail_streak = 0;
            } else {
                flip_fail_streak++;
            }
        }
    }
    /* If the CRTC refuses flips the picture would freeze on the last SDL
     * frame; hand presentation back to SDL instead of running blind. */
    if (flip_fail_streak >= 8 && frame_index > 10) {
        fprintf(stderr, "PRESENT_QUEUE fallback=sdl reason=flip\n");
        if (present_mode == PQ_MODE_FBO && gl_bind_framebuffer_p)
            gl_bind_framebuffer_p(GL_FRAMEBUFFER, 0);
        active = 0;
        return -1;
    }
    frame_index++;
    clock_gettime(CLOCK_MONOTONIC, &ts1);
    if (block_ns) {
        uint64_t end = (uint64_t)ts1.tv_sec * 1000000000ull + (uint64_t)ts1.tv_nsec;
        *block_ns = end >= start ? end - start : 0;
    }
    return 0;
}

void dfu_present_queue_shutdown(void)
{
    int i;
    int have_context = 0;

    if (!active && drm_fd < 0)
        return;
    {
        EGLContext (*get_current_context)(void) =
            (EGLContext (*)(void))dfu_graphics_raw_egl_symbol(
                "eglGetCurrentContext");
        have_context = get_current_context && get_current_context() != NULL;
    }
    if (flip_inflight && drm_fd >= 0)
        (void)wait_pending_flip(100);
    active = 0;
    for (i = 0; i < 3; i++) {
        if (!have_context) {
            slots[i].fence = EGL_NO_SYNC_KHR;
            slots[i].fbo = 0;
            slots[i].depth_rb = 0;
            slots[i].tex = 0;
        }
        if (slots[i].fence && egl_destroy_sync_p)
            egl_destroy_sync_p(egl_dpy, slots[i].fence);
        slots[i].fence = EGL_NO_SYNC_KHR;
        if (slots[i].fbo && gl_delete_framebuffers_p)
            gl_delete_framebuffers_p(1, &slots[i].fbo);
        slots[i].fbo = 0;
        if (slots[i].depth_rb && gl_delete_renderbuffers_p)
            gl_delete_renderbuffers_p(1, &slots[i].depth_rb);
        slots[i].depth_rb = 0;
        if (slots[i].tex && gl_delete_textures_p)
            gl_delete_textures_p(1, &slots[i].tex);
        slots[i].tex = 0;
        if (slots[i].image && egl_destroy_image_p)
            egl_destroy_image_p(egl_dpy, slots[i].image);
        slots[i].image = EGL_NO_IMAGE_KHR;
        if (slots[i].fb && drm_mode_rm_fb_p && drm_fd >= 0)
            drm_mode_rm_fb_p(drm_fd, slots[i].fb);
        slots[i].fb = 0;
        if (slots[i].bo && gbm_bo_destroy_p)
            gbm_bo_destroy_p(slots[i].bo);
        slots[i].bo = NULL;
    }
    if (gbm_dev && gbm_device_destroy_p)
        gbm_device_destroy_p(gbm_dev);
    gbm_dev = NULL;
    if (drm_fd >= 0 && dup_fd_owned)
        close(drm_fd);
    drm_fd = -1;
    dup_fd_owned = 0;
    egl_dpy = EGL_NO_DISPLAY;
    frame_index = 0;
    flip_fail_streak = 0;
    crtc_known = 0;
    crtc_id = 0;
    flip_inflight = 0;
    fprintf(stderr, "PRESENT_QUEUE shutdown=done\n");
}

/* The raw entry point normally comes from the provider library the graphics
 * layer opened.  A process that already has GLES loaded under another soname
 * still exports the symbol, so fall back once before declaring the veneer
 * unusable. */
static gl_bind_framebuffer_fn resolve_bind_framebuffer(void)
{
    void *address;

    if (gl_bind_framebuffer_p)
        return gl_bind_framebuffer_p;
    address = dfu_graphics_raw_gl_symbol("glBindFramebuffer");
    if (!address)
        address = dlsym(RTLD_DEFAULT, "glBindFramebuffer");
    gl_bind_framebuffer_p = (gl_bind_framebuffer_fn)address;
    return gl_bind_framebuffer_p;
}

int dfu_present_queue_bind_ready(void)
{
    if (!resolve_bind_framebuffer())
        return 0;
    /* The guest resolves GL entry points once, when it creates its context.
     * Whether the guest needs a guest-sized target at that moment says nothing
     * about the rest of the session: a game that starts at the panel size and
     * is switched to a smaller size later still has to be intercepted.  The
     * veneer therefore stays installed for every bind and forwards unchanged
     * while no target is needed. */
    return 1;
}

int dfu_present_queue_guest_size(int *width, int *height)
{
    if (guest_width <= 0 || guest_height <= 0)
        return 0;
    if (width)
        *width = guest_width;
    if (height)
        *height = guest_height;
    return 1;
}

int dfu_present_queue_guest_target_ready(void)
{
    return guest_fbo != 0;
}

void dfu_present_queue_bind_raw(unsigned target, unsigned framebuffer)
{
    gl_bind_framebuffer_fn bind = resolve_bind_framebuffer();

    if (bind)
        bind((GLenum)target, (GLuint)framebuffer);
}

unsigned dfu_present_queue_current_fbo(void)
{
    if (!active)
        return 0;
    return slots[frame_index % 3].fbo;
}
