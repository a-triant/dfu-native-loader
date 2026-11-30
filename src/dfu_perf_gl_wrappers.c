/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_perf_observatory.h"
#include "dfu_perf_render_graph.h"
#include "dfu_perf_terrain_profile.h"
#include "dfu_frame_timing.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

typedef unsigned GLenum;
typedef unsigned GLuint;
typedef int GLint;
typedef int GLsizei;
typedef unsigned char GLboolean;
typedef ptrdiff_t GLintptr;
typedef ptrdiff_t GLsizeiptr;
typedef uint64_t GLuint64;
typedef void *GLsync;

#define GL_RGBA 0x1908u
#define GL_UNSIGNED_BYTE 0x1401u
#define GL_TEXTURE_BASE_LEVEL 0x813cu
#define GL_TEXTURE_MAX_LEVEL 0x813du

static uint64_t wrapper_now_ns(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return 0;
    return (uint64_t)now.tv_sec * UINT64_C(1000000000) +
           (uint64_t)now.tv_nsec;
}

#define RAW_SLOT(name, signature) static __typeof__(signature) raw_##name

RAW_SLOT(glDrawArrays, void (*)(GLenum, GLint, GLsizei));
RAW_SLOT(glDrawElements, void (*)(GLenum, GLsizei, GLenum, const void *));
RAW_SLOT(glDrawArraysInstanced, void (*)(GLenum, GLint, GLsizei, GLsizei));
RAW_SLOT(glDrawArraysInstancedEXT,
         void (*)(GLenum, GLint, GLsizei, GLsizei));
RAW_SLOT(glDrawElementsInstanced,
         void (*)(GLenum, GLsizei, GLenum, const void *, GLsizei));
RAW_SLOT(glDrawElementsInstancedEXT,
         void (*)(GLenum, GLsizei, GLenum, const void *, GLsizei));
RAW_SLOT(glUseProgram, void (*)(GLuint));
RAW_SLOT(glActiveTexture, void (*)(GLenum));
RAW_SLOT(glBindTexture, void (*)(GLenum, GLuint));
RAW_SLOT(glDeleteTextures, void (*)(GLsizei, const GLuint *));
RAW_SLOT(glBindBuffer, void (*)(GLenum, GLuint));
RAW_SLOT(glGenFramebuffers, void (*)(GLsizei, GLuint *));
RAW_SLOT(glDeleteFramebuffers, void (*)(GLsizei, const GLuint *));
RAW_SLOT(glBindFramebuffer, void (*)(GLenum, GLuint));
RAW_SLOT(glBindFramebufferOES, void (*)(GLenum, GLuint));
RAW_SLOT(glFramebufferTexture2D,
         void (*)(GLenum, GLenum, GLenum, GLuint, GLint));
RAW_SLOT(glFramebufferTexture,
         void (*)(GLenum, GLenum, GLuint, GLint));
RAW_SLOT(glFramebufferTextureLayer,
         void (*)(GLenum, GLenum, GLuint, GLint, GLint));
RAW_SLOT(glFramebufferRenderbuffer,
         void (*)(GLenum, GLenum, GLenum, GLuint));
RAW_SLOT(glGenRenderbuffers, void (*)(GLsizei, GLuint *));
RAW_SLOT(glDeleteRenderbuffers, void (*)(GLsizei, const GLuint *));
RAW_SLOT(glBindRenderbuffer, void (*)(GLenum, GLuint));
RAW_SLOT(glViewport, void (*)(GLint, GLint, GLsizei, GLsizei));
RAW_SLOT(glScissor, void (*)(GLint, GLint, GLsizei, GLsizei));
RAW_SLOT(glEnable, void (*)(GLenum));
RAW_SLOT(glDisable, void (*)(GLenum));
RAW_SLOT(glBlendFunc, void (*)(GLenum, GLenum));
RAW_SLOT(glBlendFuncSeparate,
         void (*)(GLenum, GLenum, GLenum, GLenum));
RAW_SLOT(glBlendEquation, void (*)(GLenum));
RAW_SLOT(glBlendEquationSeparate, void (*)(GLenum, GLenum));
RAW_SLOT(glDepthMask, void (*)(GLboolean));
RAW_SLOT(glDepthFunc, void (*)(GLenum));
RAW_SLOT(glCullFace, void (*)(GLenum));
RAW_SLOT(glFrontFace, void (*)(GLenum));
RAW_SLOT(glTexParameteri, void (*)(GLenum, GLenum, GLint));
RAW_SLOT(glTexParameterf, void (*)(GLenum, GLenum, float));
RAW_SLOT(glTexParameteriv, void (*)(GLenum, GLenum, const GLint *));
RAW_SLOT(glTexParameterfv, void (*)(GLenum, GLenum, const float *));
RAW_SLOT(glBufferData,
         void (*)(GLenum, GLsizeiptr, const void *, GLenum));
RAW_SLOT(glBufferSubData,
         void (*)(GLenum, GLintptr, GLsizeiptr, const void *));
RAW_SLOT(glTexImage2D,
         void (*)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum,
                  GLenum, const void *));
RAW_SLOT(glTexImage3D,
         void (*)(GLenum, GLint, GLint, GLsizei, GLsizei, GLsizei, GLint,
                  GLenum, GLenum, const void *));
RAW_SLOT(glTexSubImage2D,
         void (*)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum,
                  GLenum, const void *));
RAW_SLOT(glTexSubImage3D,
         void (*)(GLenum, GLint, GLint, GLint, GLint, GLsizei, GLsizei,
                  GLsizei, GLenum, GLenum, const void *));
RAW_SLOT(glCompressedTexImage2D,
         void (*)(GLenum, GLint, GLenum, GLsizei, GLsizei, GLint, GLsizei,
                  const void *));
RAW_SLOT(glCompressedTexImage3D,
         void (*)(GLenum, GLint, GLenum, GLsizei, GLsizei, GLsizei, GLint,
                  GLsizei, const void *));
RAW_SLOT(glCompressedTexSubImage2D,
         void (*)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum,
                  GLsizei, const void *));
RAW_SLOT(glCompressedTexSubImage3D,
         void (*)(GLenum, GLint, GLint, GLint, GLint, GLsizei, GLsizei,
                  GLsizei, GLenum, GLsizei, const void *));
RAW_SLOT(glTexStorage2D, void (*)(GLenum, GLsizei, GLenum, GLsizei, GLsizei));
RAW_SLOT(glTexStorage3D,
         void (*)(GLenum, GLsizei, GLenum, GLsizei, GLsizei, GLsizei));
RAW_SLOT(glGenerateMipmap, void (*)(GLenum));
RAW_SLOT(glGenerateMipmapOES, void (*)(GLenum));
RAW_SLOT(glFinish, void (*)(void));
RAW_SLOT(glFlush, void (*)(void));
RAW_SLOT(glReadPixels,
         void (*)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *));
RAW_SLOT(glMapBufferOES, void *(*)(GLenum, GLenum));
RAW_SLOT(glMapBufferRange,
         void *(*)(GLenum, GLintptr, GLsizeiptr, unsigned));
RAW_SLOT(glFenceSync, GLsync (*)(GLenum, unsigned));
RAW_SLOT(glClientWaitSync, GLenum (*)(GLsync, unsigned, GLuint64));
RAW_SLOT(glWaitSync, void (*)(GLsync, unsigned, GLuint64));
RAW_SLOT(glClear, void (*)(unsigned));
RAW_SLOT(glBlitFramebuffer,
         void (*)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint,
                  unsigned, GLenum));
RAW_SLOT(glCopyTexImage2D,
         void (*)(GLenum, GLint, GLenum, GLint, GLint, GLsizei, GLsizei,
                  GLint));
RAW_SLOT(glCopyTexSubImage2D,
         void (*)(GLenum, GLint, GLint, GLint, GLint, GLint, GLsizei,
                  GLsizei));
RAW_SLOT(glCopyTexSubImage3D,
         void (*)(GLenum, GLint, GLint, GLint, GLint, GLint, GLint, GLsizei,
                  GLsizei));
RAW_SLOT(glRenderbufferStorage,
         void (*)(GLenum, GLenum, GLsizei, GLsizei));
RAW_SLOT(glRenderbufferStorageMultisample,
         void (*)(GLenum, GLsizei, GLenum, GLsizei, GLsizei));
RAW_SLOT(glGetError, GLenum (*)(void));
RAW_SLOT(glCreateShader, GLuint (*)(GLenum));
RAW_SLOT(glShaderSource,
         void (*)(GLuint, GLsizei, const char *const *, const GLint *));
RAW_SLOT(glCompileShader, void (*)(GLuint));
RAW_SLOT(glDeleteShader, void (*)(GLuint));
RAW_SLOT(glCreateProgram, GLuint (*)(void));
RAW_SLOT(glAttachShader, void (*)(GLuint, GLuint));
RAW_SLOT(glLinkProgram, void (*)(GLuint));
RAW_SLOT(glDeleteProgram, void (*)(GLuint));

RAW_SLOT(eglCreateSyncKHR, void *(*)(void *, unsigned, const int *));
RAW_SLOT(eglDestroySyncKHR, unsigned (*)(void *, void *));
RAW_SLOT(eglClientWaitSyncKHR,
         int (*)(void *, void *, int, uint64_t));
RAW_SLOT(eglWaitSyncKHR, unsigned (*)(void *, void *, int));

#define UNIFORM_RAW(name, signature) RAW_SLOT(name, signature)
UNIFORM_RAW(glUniform1f, void (*)(GLint, float));
UNIFORM_RAW(glUniform2f, void (*)(GLint, float, float));
UNIFORM_RAW(glUniform3f, void (*)(GLint, float, float, float));
UNIFORM_RAW(glUniform4f, void (*)(GLint, float, float, float, float));
UNIFORM_RAW(glUniform1i, void (*)(GLint, GLint));
UNIFORM_RAW(glUniform2i, void (*)(GLint, GLint, GLint));
UNIFORM_RAW(glUniform3i, void (*)(GLint, GLint, GLint, GLint));
UNIFORM_RAW(glUniform4i, void (*)(GLint, GLint, GLint, GLint, GLint));
UNIFORM_RAW(glUniform1ui, void (*)(GLint, GLuint));
UNIFORM_RAW(glUniform2ui, void (*)(GLint, GLuint, GLuint));
UNIFORM_RAW(glUniform3ui, void (*)(GLint, GLuint, GLuint, GLuint));
UNIFORM_RAW(glUniform4ui, void (*)(GLint, GLuint, GLuint, GLuint, GLuint));
UNIFORM_RAW(glUniform1fv, void (*)(GLint, GLsizei, const float *));
UNIFORM_RAW(glUniform2fv, void (*)(GLint, GLsizei, const float *));
UNIFORM_RAW(glUniform3fv, void (*)(GLint, GLsizei, const float *));
UNIFORM_RAW(glUniform4fv, void (*)(GLint, GLsizei, const float *));
UNIFORM_RAW(glUniform1iv, void (*)(GLint, GLsizei, const GLint *));
UNIFORM_RAW(glUniform2iv, void (*)(GLint, GLsizei, const GLint *));
UNIFORM_RAW(glUniform3iv, void (*)(GLint, GLsizei, const GLint *));
UNIFORM_RAW(glUniform4iv, void (*)(GLint, GLsizei, const GLint *));
UNIFORM_RAW(glUniform1uiv, void (*)(GLint, GLsizei, const GLuint *));
UNIFORM_RAW(glUniform2uiv, void (*)(GLint, GLsizei, const GLuint *));
UNIFORM_RAW(glUniform3uiv, void (*)(GLint, GLsizei, const GLuint *));
UNIFORM_RAW(glUniform4uiv, void (*)(GLint, GLsizei, const GLuint *));
UNIFORM_RAW(glUniformMatrix2fv,
            void (*)(GLint, GLsizei, GLboolean, const float *));
UNIFORM_RAW(glUniformMatrix3fv,
            void (*)(GLint, GLsizei, GLboolean, const float *));
UNIFORM_RAW(glUniformMatrix4fv,
            void (*)(GLint, GLsizei, GLboolean, const float *));
UNIFORM_RAW(glUniformMatrix2x3fv,
            void (*)(GLint, GLsizei, GLboolean, const float *));
UNIFORM_RAW(glUniformMatrix3x2fv,
            void (*)(GLint, GLsizei, GLboolean, const float *));
UNIFORM_RAW(glUniformMatrix2x4fv,
            void (*)(GLint, GLsizei, GLboolean, const float *));
UNIFORM_RAW(glUniformMatrix4x2fv,
            void (*)(GLint, GLsizei, GLboolean, const float *));
UNIFORM_RAW(glUniformMatrix3x4fv,
            void (*)(GLint, GLsizei, GLboolean, const float *));
UNIFORM_RAW(glUniformMatrix4x3fv,
            void (*)(GLint, GLsizei, GLboolean, const float *));

#undef RAW_SLOT
#undef UNIFORM_RAW

static void wrap_glDrawArrays(GLenum mode, GLint first, GLsizei count)
{
    DFU_TRACE_SCOPE(submit_timing, DFU_TRACE_GL_SUBMIT);
    dfu_perf_account_draw(mode, count, 1, 0);
    dfu_perf_render_graph_draw(mode, count, 1, 0);
    raw_glDrawArrays(mode, first, count);
}

static void wrap_glDrawElements(GLenum mode, GLsizei count, GLenum type,
                                const void *indices)
{
    DFU_TRACE_SCOPE(submit_timing, DFU_TRACE_GL_SUBMIT);
    dfu_perf_account_draw(mode, count, 1, 1);
    dfu_perf_render_graph_draw(mode, count, 1, 1);
    raw_glDrawElements(mode, count, type, indices);
}

static void wrap_glDrawArraysInstanced(GLenum mode, GLint first,
                                       GLsizei count, GLsizei instances)
{
    DFU_TRACE_SCOPE(submit_timing, DFU_TRACE_GL_SUBMIT);
    dfu_perf_account_draw(mode, count, instances, 0);
    dfu_perf_render_graph_draw(mode, count, instances, 0);
    raw_glDrawArraysInstanced(mode, first, count, instances);
}

static void wrap_glDrawArraysInstancedEXT(GLenum mode, GLint first,
                                          GLsizei count, GLsizei instances)
{
    DFU_TRACE_SCOPE(submit_timing, DFU_TRACE_GL_SUBMIT);
    dfu_perf_account_draw(mode, count, instances, 0);
    dfu_perf_render_graph_draw(mode, count, instances, 0);
    raw_glDrawArraysInstancedEXT(mode, first, count, instances);
}

static void wrap_glDrawElementsInstanced(GLenum mode, GLsizei count,
                                         GLenum type, const void *indices,
                                         GLsizei instances)
{
    DFU_TRACE_SCOPE(submit_timing, DFU_TRACE_GL_SUBMIT);
    dfu_perf_account_draw(mode, count, instances, 1);
    dfu_perf_render_graph_draw(mode, count, instances, 1);
    raw_glDrawElementsInstanced(mode, count, type, indices, instances);
}

static void wrap_glDrawElementsInstancedEXT(GLenum mode, GLsizei count,
                                            GLenum type, const void *indices,
                                            GLsizei instances)
{
    DFU_TRACE_SCOPE(submit_timing, DFU_TRACE_GL_SUBMIT);
    dfu_perf_account_draw(mode, count, instances, 1);
    dfu_perf_render_graph_draw(mode, count, instances, 1);
    raw_glDrawElementsInstancedEXT(mode, count, type, indices, instances);
}

static void wrap_glUseProgram(GLuint program)
{
    dfu_perf_account_use_program(program);
    dfu_perf_render_graph_use_program(program);
    raw_glUseProgram(program);
}

static void wrap_glActiveTexture(GLenum texture)
{
    dfu_perf_account_active_texture(texture);
    dfu_perf_render_graph_active_texture(texture);
    raw_glActiveTexture(texture);
}

static void wrap_glBindTexture(GLenum target, GLuint texture)
{
    dfu_perf_account_bind_texture(target, texture);
    dfu_perf_render_graph_bind_texture(target, texture);
    dfu_perf_terrain_profile_bind_texture(target, texture);
    raw_glBindTexture(target, texture);
}

static void wrap_glDeleteTextures(GLsizei count, const GLuint *textures)
{
    dfu_perf_account_delete_textures(count, textures);
    dfu_perf_render_graph_delete_textures(count, textures);
    dfu_perf_terrain_profile_delete_textures(count, textures);
    raw_glDeleteTextures(count, textures);
}

static void wrap_glBindBuffer(GLenum target, GLuint buffer)
{
    dfu_perf_account_bind_buffer(target, buffer);
    raw_glBindBuffer(target, buffer);
}

static void wrap_glGenFramebuffers(GLsizei count, GLuint *framebuffers)
{
    raw_glGenFramebuffers(count, framebuffers);
    dfu_perf_render_graph_gen_framebuffers(count, framebuffers);
}

static void wrap_glDeleteFramebuffers(GLsizei count,
                                      const GLuint *framebuffers)
{
    dfu_perf_render_graph_delete_framebuffers(count, framebuffers);
    raw_glDeleteFramebuffers(count, framebuffers);
}

static void wrap_glBindFramebuffer(GLenum target, GLuint framebuffer)
{
    dfu_perf_account_bind_framebuffer(target, framebuffer);
    dfu_perf_render_graph_bind_framebuffer(target, framebuffer);
    raw_glBindFramebuffer(target, framebuffer);
}

static void wrap_glBindFramebufferOES(GLenum target, GLuint framebuffer)
{
    dfu_perf_account_bind_framebuffer(target, framebuffer);
    dfu_perf_render_graph_bind_framebuffer(target, framebuffer);
    raw_glBindFramebufferOES(target, framebuffer);
}

static void wrap_glFramebufferTexture2D(GLenum target, GLenum attachment,
                                        GLenum textarget, GLuint texture,
                                        GLint level)
{
    dfu_perf_render_graph_framebuffer_texture_2d(
        target, attachment, textarget, texture, level);
    raw_glFramebufferTexture2D(target, attachment, textarget, texture, level);
}

static void wrap_glFramebufferTexture(GLenum target, GLenum attachment,
                                      GLuint texture, GLint level)
{
    dfu_perf_render_graph_framebuffer_texture(target, attachment, texture,
                                              level);
    raw_glFramebufferTexture(target, attachment, texture, level);
}

static void wrap_glFramebufferTextureLayer(GLenum target, GLenum attachment,
                                           GLuint texture, GLint level,
                                           GLint layer)
{
    dfu_perf_render_graph_framebuffer_texture_layer(
        target, attachment, texture, level, layer);
    raw_glFramebufferTextureLayer(target, attachment, texture, level, layer);
}

static void wrap_glFramebufferRenderbuffer(GLenum target, GLenum attachment,
                                           GLenum renderbuffer_target,
                                           GLuint renderbuffer)
{
    dfu_perf_render_graph_framebuffer_renderbuffer(
        target, attachment, renderbuffer);
    raw_glFramebufferRenderbuffer(target, attachment, renderbuffer_target,
                                  renderbuffer);
}

static void wrap_glGenRenderbuffers(GLsizei count, GLuint *renderbuffers)
{
    raw_glGenRenderbuffers(count, renderbuffers);
    dfu_perf_render_graph_gen_renderbuffers(count, renderbuffers);
}

static void wrap_glDeleteRenderbuffers(GLsizei count,
                                       const GLuint *renderbuffers)
{
    dfu_perf_render_graph_delete_renderbuffers(count, renderbuffers);
    raw_glDeleteRenderbuffers(count, renderbuffers);
}

static void wrap_glBindRenderbuffer(GLenum target, GLuint renderbuffer)
{
    dfu_perf_render_graph_bind_renderbuffer(target, renderbuffer);
    raw_glBindRenderbuffer(target, renderbuffer);
}

static void wrap_glViewport(GLint x, GLint y, GLsizei width, GLsizei height)
{
    dfu_perf_account_viewport(x, y, width, height);
    dfu_perf_render_graph_viewport(x, y, width, height);
    raw_glViewport(x, y, width, height);
}

static void wrap_glScissor(GLint x, GLint y, GLsizei width, GLsizei height)
{
    dfu_perf_account_scissor(x, y, width, height);
    raw_glScissor(x, y, width, height);
}

static void wrap_glEnable(GLenum capability)
{
    dfu_perf_account_enable(capability, 1);
    dfu_perf_render_graph_set_capability(capability, 1);
    raw_glEnable(capability);
}

static void wrap_glDisable(GLenum capability)
{
    dfu_perf_account_enable(capability, 0);
    dfu_perf_render_graph_set_capability(capability, 0);
    raw_glDisable(capability);
}

static void wrap_glBlendFunc(GLenum source, GLenum destination)
{
    dfu_perf_account_blend_func(source, destination, source, destination);
    dfu_perf_render_graph_blend_func(source, destination, source, destination);
    raw_glBlendFunc(source, destination);
}

static void wrap_glBlendFuncSeparate(GLenum src_rgb, GLenum dst_rgb,
                                     GLenum src_alpha, GLenum dst_alpha)
{
    dfu_perf_account_blend_func(src_rgb, dst_rgb, src_alpha, dst_alpha);
    dfu_perf_render_graph_blend_func(src_rgb, dst_rgb, src_alpha, dst_alpha);
    raw_glBlendFuncSeparate(src_rgb, dst_rgb, src_alpha, dst_alpha);
}

static void wrap_glBlendEquation(GLenum mode)
{
    dfu_perf_account_blend_equation(mode, mode);
    raw_glBlendEquation(mode);
}

static void wrap_glBlendEquationSeparate(GLenum rgb, GLenum alpha)
{
    dfu_perf_account_blend_equation(rgb, alpha);
    raw_glBlendEquationSeparate(rgb, alpha);
}

static void wrap_glDepthMask(GLboolean enabled)
{
    dfu_perf_account_depth_mask(enabled);
    dfu_perf_render_graph_depth_mask(enabled);
    raw_glDepthMask(enabled);
}

static void wrap_glDepthFunc(GLenum function)
{
    dfu_perf_account_depth_func(function);
    raw_glDepthFunc(function);
}

static void wrap_glCullFace(GLenum mode)
{
    dfu_perf_account_cull_face(mode);
    dfu_perf_render_graph_cull_face(mode);
    raw_glCullFace(mode);
}

static void wrap_glFrontFace(GLenum mode)
{
    dfu_perf_account_front_face(mode);
    dfu_perf_render_graph_front_face(mode);
    raw_glFrontFace(mode);
}

static void wrap_glTexParameteri(GLenum target, GLenum parameter, GLint value)
{
    GLint effective = value;

    dfu_perf_account_texture_parameter();
    if (dfu_perf_terrain_profile_should_override_anisotropy(target, parameter)) {
        dfu_perf_terrain_profile_note_anisotropy_override((float)value);
        effective = 1;
    } else if (dfu_perf_terrain_profile_should_override_mip(
                   target, parameter, &effective)) {
        dfu_perf_terrain_profile_note_mip_override(value, effective);
    }
    dfu_perf_render_graph_texture_parameter(target, parameter, effective);
    raw_glTexParameteri(target, parameter, effective);
}

static void wrap_glTexParameterf(GLenum target, GLenum parameter, float value)
{
    float effective = value;
    GLint mip_effective;

    dfu_perf_account_texture_parameter();
    if (dfu_perf_terrain_profile_should_override_anisotropy(target, parameter)) {
        dfu_perf_terrain_profile_note_anisotropy_override(value);
        effective = 1.0f;
    } else if (dfu_perf_terrain_profile_should_override_mip(
                   target, parameter, &mip_effective)) {
        dfu_perf_terrain_profile_note_mip_override((int)value, mip_effective);
        effective = (float)mip_effective;
    }
    dfu_perf_render_graph_texture_parameter(target, parameter, (GLint)effective);
    raw_glTexParameterf(target, parameter, effective);
}

static void wrap_glTexParameteriv(GLenum target, GLenum parameter,
                                  const GLint *value)
{
    GLint effective;

    dfu_perf_account_texture_parameter();
    if (value &&
        dfu_perf_terrain_profile_should_override_anisotropy(target, parameter)) {
        dfu_perf_terrain_profile_note_anisotropy_override((float)*value);
        effective = 1;
        dfu_perf_render_graph_texture_parameter(target, parameter, effective);
        raw_glTexParameteriv(target, parameter, &effective);
    } else {
        if (value &&
            dfu_perf_terrain_profile_should_override_mip(
                target, parameter, &effective)) {
            dfu_perf_terrain_profile_note_mip_override(*value, effective);
            dfu_perf_render_graph_texture_parameter(target, parameter,
                                                    effective);
            raw_glTexParameteriv(target, parameter, &effective);
        } else {
            dfu_perf_render_graph_texture_parameter(
                target, parameter, value ? *value : 0);
            raw_glTexParameteriv(target, parameter, value);
        }
    }
}

static void wrap_glTexParameterfv(GLenum target, GLenum parameter,
                                  const float *value)
{
    float effective;
    GLint mip_effective;

    dfu_perf_account_texture_parameter();
    if (value &&
        dfu_perf_terrain_profile_should_override_anisotropy(target, parameter)) {
        dfu_perf_terrain_profile_note_anisotropy_override(*value);
        effective = 1.0f;
        raw_glTexParameterfv(target, parameter, &effective);
    } else {
        if (value &&
            dfu_perf_terrain_profile_should_override_mip(
                target, parameter, &mip_effective)) {
            effective = (float)mip_effective;
            dfu_perf_terrain_profile_note_mip_override((int)*value,
                                                       mip_effective);
            dfu_perf_render_graph_texture_parameter(
                target, parameter, mip_effective);
            raw_glTexParameterfv(target, parameter, &effective);
            return;
        }
        dfu_perf_render_graph_texture_parameter(
            target, parameter, value ? (GLint)*value : 0);
        raw_glTexParameterfv(target, parameter, value);
    }
}

static void wrap_glBufferData(GLenum target, GLsizeiptr size,
                              const void *data, GLenum usage)
{
    dfu_perf_account_buffer_upload(0, size);
    raw_glBufferData(target, size, data, usage);
}

static void wrap_glBufferSubData(GLenum target, GLintptr offset,
                                 GLsizeiptr size, const void *data)
{
    dfu_perf_account_buffer_upload(1, size);
    raw_glBufferSubData(target, offset, size, data);
}

static void maybe_force_last_mip(GLenum target)
{
    if (!raw_glTexParameteri ||
        !dfu_perf_terrain_profile_should_force_last_mip(target))
        return;
    raw_glTexParameteri(target, GL_TEXTURE_BASE_LEVEL, 6);
    dfu_perf_render_graph_texture_parameter(target, GL_TEXTURE_BASE_LEVEL, 6);
    dfu_perf_terrain_profile_note_mip_override(0, 6);
    raw_glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, 6);
    dfu_perf_render_graph_texture_parameter(target, GL_TEXTURE_MAX_LEVEL, 6);
    dfu_perf_terrain_profile_note_mip_override(0, 6);
}

static void wrap_glTexImage2D(GLenum target, GLint level, GLint internal,
                              GLsizei width, GLsizei height, GLint border,
                              GLenum format, GLenum type, const void *pixels)
{
    dfu_perf_account_texture_upload(target, level, (unsigned)internal, width,
                                    height, 1, format, type, 0, 0, 0, 0);
    dfu_perf_render_graph_texture_image(target, level, width, height, 1,
                                        (unsigned)internal, 0);
    raw_glTexImage2D(target, level, internal, width, height, border, format,
                     type, pixels);
}

static void wrap_glTexImage3D(GLenum target, GLint level, GLint internal,
                              GLsizei width, GLsizei height, GLsizei depth,
                              GLint border, GLenum format, GLenum type,
                              const void *pixels)
{
    dfu_perf_account_texture_upload(target, level, (unsigned)internal, width,
                                    height, depth, format, type, 0, 0, 0, 0);
    dfu_perf_render_graph_texture_image(target, level, width, height, depth,
                                        (unsigned)internal, 0);
    dfu_perf_terrain_profile_texture_storage(
        target, level, width, height, depth, (unsigned)internal, 0);
    raw_glTexImage3D(target, level, internal, width, height, depth, border,
                     format, type, pixels);
    maybe_force_last_mip(target);
}

static void wrap_glTexSubImage2D(GLenum target, GLint level, GLint x,
                                 GLint y, GLsizei width, GLsizei height,
                                 GLenum format, GLenum type,
                                 const void *pixels)
{
    dfu_perf_account_texture_upload(target, level, 0, width, height, 1,
                                    format, type, 0, 0, 1, 0);
    raw_glTexSubImage2D(target, level, x, y, width, height, format, type,
                        pixels);
}

static void wrap_glTexSubImage3D(GLenum target, GLint level, GLint x,
                                 GLint y, GLint z, GLsizei width,
                                 GLsizei height, GLsizei depth, GLenum format,
                                 GLenum type, const void *pixels)
{
    dfu_perf_account_texture_upload(target, level, 0, width, height, depth,
                                    format, type, 0, 0, 1, 0);
    raw_glTexSubImage3D(target, level, x, y, z, width, height, depth, format,
                        type, pixels);
}

static void wrap_glCompressedTexImage2D(
    GLenum target, GLint level, GLenum internal, GLsizei width,
    GLsizei height, GLint border, GLsizei size, const void *data)
{
    dfu_perf_account_texture_upload(target, level, internal, width, height, 1,
                                    0, 0, size, 1, 0, 0);
    dfu_perf_render_graph_texture_image(target, level, width, height, 1,
                                        internal, 0);
    raw_glCompressedTexImage2D(target, level, internal, width, height, border,
                               size, data);
}

static void wrap_glCompressedTexImage3D(
    GLenum target, GLint level, GLenum internal, GLsizei width,
    GLsizei height, GLsizei depth, GLint border, GLsizei size,
    const void *data)
{
    dfu_perf_account_texture_upload(target, level, internal, width, height,
                                    depth, 0, 0, size, 1, 0, 0);
    dfu_perf_render_graph_texture_image(target, level, width, height, depth,
                                        internal, 0);
    dfu_perf_terrain_profile_texture_storage(
        target, level, width, height, depth, internal, 0);
    raw_glCompressedTexImage3D(target, level, internal, width, height, depth,
                               border, size, data);
    maybe_force_last_mip(target);
}

static void wrap_glCompressedTexSubImage2D(
    GLenum target, GLint level, GLint x, GLint y, GLsizei width,
    GLsizei height, GLenum format, GLsizei size, const void *data)
{
    dfu_perf_account_texture_upload(target, level, 0, width, height, 1,
                                    format, 0, size, 1, 1, 0);
    raw_glCompressedTexSubImage2D(target, level, x, y, width, height, format,
                                  size, data);
}

static void wrap_glCompressedTexSubImage3D(
    GLenum target, GLint level, GLint x, GLint y, GLint z, GLsizei width,
    GLsizei height, GLsizei depth, GLenum format, GLsizei size,
    const void *data)
{
    dfu_perf_account_texture_upload(target, level, 0, width, height,
                                    depth, format, 0, size, 1, 1, 0);
    raw_glCompressedTexSubImage3D(target, level, x, y, z, width, height,
                                  depth, format, size, data);
}

static void wrap_glTexStorage2D(GLenum target, GLsizei levels,
                                GLenum internal, GLsizei width,
                                GLsizei height)
{
    dfu_perf_account_texture_upload(target, 0, internal, width, height, 1,
                                    internal, GL_UNSIGNED_BYTE, 0, 0, 0,
                                    levels);
    dfu_perf_render_graph_texture_image(target, 0, width, height, 1, internal,
                                        (unsigned)levels);
    raw_glTexStorage2D(target, levels, internal, width, height);
}

static void wrap_glTexStorage3D(GLenum target, GLsizei levels,
                                GLenum internal, GLsizei width,
                                GLsizei height, GLsizei depth)
{
    dfu_perf_account_texture_upload(target, 0, internal, width, height, depth,
                                    internal, GL_UNSIGNED_BYTE, 0, 0, 0,
                                    levels);
    dfu_perf_render_graph_texture_image(target, 0, width, height, depth,
                                        internal, (unsigned)levels);
    dfu_perf_terrain_profile_texture_storage(
        target, 0, width, height, depth, internal, (unsigned)levels);
    raw_glTexStorage3D(target, levels, internal, width, height, depth);
    maybe_force_last_mip(target);
}

static void wrap_glGenerateMipmap(GLenum target)
{
    dfu_perf_account_generate_mipmap(target);
    dfu_perf_terrain_profile_generate_mipmap(target);
    raw_glGenerateMipmap(target);
    maybe_force_last_mip(target);
}

static void wrap_glGenerateMipmapOES(GLenum target)
{
    dfu_perf_account_generate_mipmap(target);
    dfu_perf_terrain_profile_generate_mipmap(target);
    raw_glGenerateMipmapOES(target);
    maybe_force_last_mip(target);
}

static void wrap_glFinish(void)
{
    dfu_frame_timing_scope timing_scope;
    dfu_frame_timing_begin(&timing_scope, DFU_FRAME_TIMING_GL_FINISH);
    dfu_perf_account_sync(DFU_PERF_SYNC_FINISH, 0);
    raw_glFinish();
    dfu_frame_timing_end(&timing_scope);
}

static void wrap_glFlush(void)
{
    dfu_frame_timing_scope timing_scope;
    dfu_frame_timing_begin(&timing_scope, DFU_FRAME_TIMING_GL_FLUSH);
    dfu_perf_account_sync(DFU_PERF_SYNC_FLUSH, 0);
    raw_glFlush();
    dfu_frame_timing_end(&timing_scope);
}

static void wrap_glReadPixels(GLint x, GLint y, GLsizei width,
                              GLsizei height, GLenum format, GLenum type,
                              void *pixels)
{
    uint64_t bytes = dfu_perf_estimate_texture_bytes(
        0, format, type, width, height, 1);
    dfu_perf_account_sync(DFU_PERF_SYNC_READ_PIXELS, bytes);
    raw_glReadPixels(x, y, width, height, format, type, pixels);
}

static void *wrap_glMapBufferOES(GLenum target, GLenum access)
{
    dfu_perf_account_sync(DFU_PERF_SYNC_MAP_BUFFER, 0);
    return raw_glMapBufferOES(target, access);
}

static void *wrap_glMapBufferRange(GLenum target, GLintptr offset,
                                   GLsizeiptr length, unsigned access)
{
    dfu_perf_account_sync(DFU_PERF_SYNC_MAP_BUFFER,
                          length > 0 ? (uint64_t)length : 0);
    return raw_glMapBufferRange(target, offset, length, access);
}

static GLsync wrap_glFenceSync(GLenum condition, unsigned flags)
{
    dfu_frame_timing_scope timing_scope;
    GLsync result;
    dfu_frame_timing_begin(&timing_scope, DFU_FRAME_TIMING_GL_FENCE);
    dfu_perf_account_sync(DFU_PERF_SYNC_FENCE, 0);
    result = raw_glFenceSync(condition, flags);
    dfu_frame_timing_end(&timing_scope);
    return result;
}

static GLenum wrap_glClientWaitSync(GLsync sync, unsigned flags,
                                    GLuint64 timeout)
{
    dfu_frame_timing_scope timing_scope;
    GLenum result;
    dfu_frame_timing_begin(&timing_scope,
                           DFU_FRAME_TIMING_GL_CLIENT_WAIT);
    dfu_perf_account_sync(DFU_PERF_SYNC_WAIT, 0);
    result = raw_glClientWaitSync(sync, flags, timeout);
    dfu_frame_timing_end(&timing_scope);
    return result;
}

static void wrap_glWaitSync(GLsync sync, unsigned flags, GLuint64 timeout)
{
    dfu_frame_timing_scope timing_scope;
    dfu_frame_timing_begin(&timing_scope, DFU_FRAME_TIMING_GL_WAIT);
    dfu_perf_account_sync(DFU_PERF_SYNC_WAIT, 0);
    raw_glWaitSync(sync, flags, timeout);
    dfu_frame_timing_end(&timing_scope);
}

static void wrap_glClear(unsigned mask)
{
    dfu_perf_account_clear();
    dfu_perf_render_graph_clear(mask);
    raw_glClear(mask);
}

static void wrap_glBlitFramebuffer(
    GLint sx0, GLint sy0, GLint sx1, GLint sy1, GLint dx0, GLint dy0,
    GLint dx1, GLint dy1, unsigned mask, GLenum filter)
{
    dfu_perf_account_blit(sx0, sy0, sx1, sy1, dx0, dy0, dx1, dy1);
    dfu_perf_render_graph_blit(sx0, sy0, sx1, sy1, dx0, dy0, dx1, dy1);
    raw_glBlitFramebuffer(sx0, sy0, sx1, sy1, dx0, dy0, dx1, dy1, mask,
                          filter);
}

static void wrap_glCopyTexImage2D(GLenum target, GLint level,
                                  GLenum internal, GLint x, GLint y,
                                  GLsizei width, GLsizei height, GLint border)
{
    dfu_perf_account_copy_texture(width, height);
    raw_glCopyTexImage2D(target, level, internal, x, y, width, height, border);
}

static void wrap_glCopyTexSubImage2D(GLenum target, GLint level, GLint xoff,
                                     GLint yoff, GLint x, GLint y,
                                     GLsizei width, GLsizei height)
{
    dfu_perf_account_copy_texture(width, height);
    raw_glCopyTexSubImage2D(target, level, xoff, yoff, x, y, width, height);
}

static void wrap_glCopyTexSubImage3D(GLenum target, GLint level, GLint xoff,
                                     GLint yoff, GLint zoff, GLint x, GLint y,
                                     GLsizei width, GLsizei height)
{
    dfu_perf_account_copy_texture(width, height);
    raw_glCopyTexSubImage3D(target, level, xoff, yoff, zoff, x, y, width,
                            height);
}

static void wrap_glRenderbufferStorage(GLenum target, GLenum internal,
                                       GLsizei width, GLsizei height)
{
    dfu_perf_account_renderbuffer_storage(width, height, 1, internal);
    dfu_perf_render_graph_renderbuffer_storage((unsigned)width,
                                               (unsigned)height, 1, internal);
    raw_glRenderbufferStorage(target, internal, width, height);
}

static void wrap_glRenderbufferStorageMultisample(
    GLenum target, GLsizei samples, GLenum internal, GLsizei width,
    GLsizei height)
{
    dfu_perf_account_renderbuffer_storage(width, height, samples, internal);
    dfu_perf_render_graph_renderbuffer_storage((unsigned)width,
                                               (unsigned)height,
                                               (unsigned)samples, internal);
    raw_glRenderbufferStorageMultisample(target, samples, internal, width,
                                         height);
}

static GLenum wrap_glGetError(void)
{
    GLenum result = raw_glGetError();
    dfu_perf_account_gl_error(result);
    return result;
}

static GLuint wrap_glCreateShader(GLenum type)
{
    GLuint result = raw_glCreateShader(type);
    dfu_perf_account_shader_create(result, type);
    return result;
}

static void wrap_glShaderSource(GLuint shader, GLsizei count,
                                const char *const *strings,
                                const GLint *lengths)
{
    dfu_perf_account_shader_source(shader, count, strings, lengths);
    raw_glShaderSource(shader, count, strings, lengths);
}

static void wrap_glCompileShader(GLuint shader)
{
    uint64_t start = wrapper_now_ns();
    raw_glCompileShader(shader);
    uint64_t end = wrapper_now_ns();
    dfu_perf_account_shader_compile(shader, end >= start ? end - start : 0);
}

static void wrap_glDeleteShader(GLuint shader)
{
    dfu_perf_account_shader_delete(shader);
    raw_glDeleteShader(shader);
}

static GLuint wrap_glCreateProgram(void)
{
    GLuint result = raw_glCreateProgram();
    dfu_perf_account_program_create(result);
    return result;
}

static void wrap_glAttachShader(GLuint program, GLuint shader)
{
    dfu_perf_account_program_attach(program, shader);
    raw_glAttachShader(program, shader);
}

static void wrap_glLinkProgram(GLuint program)
{
    uint64_t start = wrapper_now_ns();
    raw_glLinkProgram(program);
    uint64_t end = wrapper_now_ns();
    dfu_perf_account_program_link(program, end >= start ? end - start : 0);
}

static void wrap_glDeleteProgram(GLuint program)
{
    dfu_perf_account_program_delete(program);
    raw_glDeleteProgram(program);
}

static void *wrap_eglCreateSyncKHR(void *display, unsigned type,
                                   const int *attributes)
{
    dfu_frame_timing_scope timing_scope;
    void *result;
    dfu_frame_timing_begin(&timing_scope,
                           DFU_FRAME_TIMING_EGL_SYNC_CREATE);
    dfu_perf_account_sync(DFU_PERF_SYNC_FENCE, 0);
    result = raw_eglCreateSyncKHR(display, type, attributes);
    dfu_frame_timing_end(&timing_scope);
    return result;
}

static unsigned wrap_eglDestroySyncKHR(void *display, void *sync)
{
    dfu_frame_timing_scope timing_scope;
    unsigned result;
    dfu_frame_timing_begin(&timing_scope,
                           DFU_FRAME_TIMING_EGL_SYNC_DESTROY);
    result = raw_eglDestroySyncKHR(display, sync);
    dfu_frame_timing_end(&timing_scope);
    return result;
}

static int wrap_eglClientWaitSyncKHR(void *display, void *sync, int flags,
                                     uint64_t timeout)
{
    dfu_frame_timing_scope timing_scope;
    int result;
    dfu_frame_timing_begin(&timing_scope,
                           DFU_FRAME_TIMING_EGL_CLIENT_WAIT);
    dfu_perf_account_sync(DFU_PERF_SYNC_EGL_WAIT, 0);
    result = raw_eglClientWaitSyncKHR(display, sync, flags, timeout);
    dfu_frame_timing_end(&timing_scope);
    return result;
}

static unsigned wrap_eglWaitSyncKHR(void *display, void *sync, int flags)
{
    dfu_frame_timing_scope timing_scope;
    unsigned result;
    dfu_frame_timing_begin(&timing_scope, DFU_FRAME_TIMING_EGL_WAIT);
    dfu_perf_account_sync(DFU_PERF_SYNC_EGL_WAIT, 0);
    result = raw_eglWaitSyncKHR(display, sync, flags);
    dfu_frame_timing_end(&timing_scope);
    return result;
}

#define UNIFORM_WRAPPER(name, args, call_args)                                \
    static void wrap_##name args                                             \
    {                                                                         \
        dfu_perf_account_uniform_update();                                    \
        raw_##name call_args;                                                 \
    }

UNIFORM_WRAPPER(glUniform1f, (GLint a, float b), (a, b))
UNIFORM_WRAPPER(glUniform2f, (GLint a, float b, float c), (a, b, c))
UNIFORM_WRAPPER(glUniform3f, (GLint a, float b, float c, float d),
                (a, b, c, d))
UNIFORM_WRAPPER(glUniform4f,
                (GLint a, float b, float c, float d, float e),
                (a, b, c, d, e))
UNIFORM_WRAPPER(glUniform1i, (GLint a, GLint b), (a, b))
UNIFORM_WRAPPER(glUniform2i, (GLint a, GLint b, GLint c), (a, b, c))
UNIFORM_WRAPPER(glUniform3i, (GLint a, GLint b, GLint c, GLint d),
                (a, b, c, d))
UNIFORM_WRAPPER(glUniform4i,
                (GLint a, GLint b, GLint c, GLint d, GLint e),
                (a, b, c, d, e))
UNIFORM_WRAPPER(glUniform1ui, (GLint a, GLuint b), (a, b))
UNIFORM_WRAPPER(glUniform2ui, (GLint a, GLuint b, GLuint c), (a, b, c))
UNIFORM_WRAPPER(glUniform3ui, (GLint a, GLuint b, GLuint c, GLuint d),
                (a, b, c, d))
UNIFORM_WRAPPER(glUniform4ui,
                (GLint a, GLuint b, GLuint c, GLuint d, GLuint e),
                (a, b, c, d, e))

#define VECTOR_UNIFORM(name, type)                                            \
    UNIFORM_WRAPPER(name, (GLint a, GLsizei b, const type *c), (a, b, c))
VECTOR_UNIFORM(glUniform1fv, float)
VECTOR_UNIFORM(glUniform2fv, float)
VECTOR_UNIFORM(glUniform3fv, float)
VECTOR_UNIFORM(glUniform4fv, float)
VECTOR_UNIFORM(glUniform1iv, GLint)
VECTOR_UNIFORM(glUniform2iv, GLint)
VECTOR_UNIFORM(glUniform3iv, GLint)
VECTOR_UNIFORM(glUniform4iv, GLint)
VECTOR_UNIFORM(glUniform1uiv, GLuint)
VECTOR_UNIFORM(glUniform2uiv, GLuint)
VECTOR_UNIFORM(glUniform3uiv, GLuint)
VECTOR_UNIFORM(glUniform4uiv, GLuint)

#define MATRIX_UNIFORM(name)                                                  \
    UNIFORM_WRAPPER(name,                                                     \
                    (GLint a, GLsizei b, GLboolean c, const float *d),        \
                    (a, b, c, d))
MATRIX_UNIFORM(glUniformMatrix2fv)
MATRIX_UNIFORM(glUniformMatrix3fv)
MATRIX_UNIFORM(glUniformMatrix4fv)
MATRIX_UNIFORM(glUniformMatrix2x3fv)
MATRIX_UNIFORM(glUniformMatrix3x2fv)
MATRIX_UNIFORM(glUniformMatrix2x4fv)
MATRIX_UNIFORM(glUniformMatrix4x2fv)
MATRIX_UNIFORM(glUniformMatrix3x4fv)
MATRIX_UNIFORM(glUniformMatrix4x3fv)

#undef MATRIX_UNIFORM
#undef VECTOR_UNIFORM
#undef UNIFORM_WRAPPER

/* These are the fixed, low-cost live-dashboard veneer.  The loader resolves
 * each GL symbol once, so the veneer cannot be installed only for the short
 * interval in which a user opens the dashboard.  Its accounting entry points
 * therefore fail closed while the dashboard is hidden; formal capture still
 * selects the complete wrapper set through lookup_for_mode(..., 1). */
static int is_live_draw_symbol(const char *name)
{
    if (!name)
        return 0;
    return strcmp(name, "glDrawArrays") == 0 ||
           strcmp(name, "glDrawElements") == 0 ||
           strcmp(name, "glDrawArraysInstanced") == 0 ||
           strcmp(name, "glDrawArraysInstancedEXT") == 0 ||
           strcmp(name, "glDrawElementsInstanced") == 0 ||
           strcmp(name, "glDrawElementsInstancedEXT") == 0 ||
           strcmp(name, "glUseProgram") == 0 ||
           strcmp(name, "glActiveTexture") == 0 ||
           strcmp(name, "glBindTexture") == 0 ||
           strcmp(name, "glDeleteTextures") == 0 ||
           strcmp(name, "glBindBuffer") == 0 ||
           strcmp(name, "glBindFramebuffer") == 0 ||
           strcmp(name, "glBindFramebufferOES") == 0 ||
           strcmp(name, "glViewport") == 0 ||
           strcmp(name, "glScissor") == 0 ||
           strcmp(name, "glEnable") == 0 ||
           strcmp(name, "glDisable") == 0 ||
           strcmp(name, "glBlendFunc") == 0 ||
           strcmp(name, "glBlendFuncSeparate") == 0 ||
           strcmp(name, "glBlendEquation") == 0 ||
           strcmp(name, "glBlendEquationSeparate") == 0 ||
           strcmp(name, "glDepthMask") == 0 ||
           strcmp(name, "glDepthFunc") == 0 ||
           strcmp(name, "glCullFace") == 0 ||
           strcmp(name, "glFrontFace") == 0 ||
           strcmp(name, "glTexParameteri") == 0 ||
           strcmp(name, "glTexParameterf") == 0 ||
           strcmp(name, "glTexParameteriv") == 0 ||
           strcmp(name, "glTexParameterfv") == 0 ||
           strcmp(name, "glBufferData") == 0 ||
           strcmp(name, "glBufferSubData") == 0 ||
           strcmp(name, "glTexImage2D") == 0 ||
           strcmp(name, "glTexImage3D") == 0 ||
           strcmp(name, "glTexSubImage2D") == 0 ||
           strcmp(name, "glTexSubImage3D") == 0 ||
           strcmp(name, "glCompressedTexImage2D") == 0 ||
           strcmp(name, "glCompressedTexImage3D") == 0 ||
           strcmp(name, "glCompressedTexSubImage2D") == 0 ||
           strcmp(name, "glCompressedTexSubImage3D") == 0 ||
           strcmp(name, "glTexStorage2D") == 0 ||
           strcmp(name, "glTexStorage3D") == 0 ||
           strcmp(name, "glGenerateMipmap") == 0 ||
           strcmp(name, "glGenerateMipmapOES") == 0 ||
           strcmp(name, "glClear") == 0 ||
           strcmp(name, "glBlitFramebuffer") == 0 ||
           strcmp(name, "glCopyTexImage2D") == 0 ||
           strcmp(name, "glCopyTexSubImage2D") == 0 ||
           strcmp(name, "glCopyTexSubImage3D") == 0 ||
           strcmp(name, "glRenderbufferStorage") == 0 ||
           strcmp(name, "glRenderbufferStorageMultisample") == 0;
}

#define MAP_WRAPPER(symbol)                                                   \
    do {                                                                      \
        if (strcmp(name, #symbol) == 0) {                                     \
            raw_##symbol = (__typeof__(raw_##symbol))raw_address;             \
            return raw_address ? (void *)wrap_##symbol : NULL;                \
        }                                                                     \
    } while (0)

void *dfu_perf_observatory_lookup_for_mode(const char *name,
                                           void *raw_address, int enabled)
{
    if (!name || !raw_address)
        return raw_address;
    /* This public mode switch remains the exact formal-capture/raw-pointer
     * contract.  The production route below opts the selected live symbols
     * into this complete mapping one symbol at a time. */
    if (!enabled)
        return raw_address;
    MAP_WRAPPER(glDrawArrays);
    MAP_WRAPPER(glDrawElements);
    MAP_WRAPPER(glDrawArraysInstanced);
    MAP_WRAPPER(glDrawArraysInstancedEXT);
    MAP_WRAPPER(glDrawElementsInstanced);
    MAP_WRAPPER(glDrawElementsInstancedEXT);
    MAP_WRAPPER(glUseProgram);
    MAP_WRAPPER(glActiveTexture);
    MAP_WRAPPER(glBindTexture);
    MAP_WRAPPER(glDeleteTextures);
    MAP_WRAPPER(glBindBuffer);
    MAP_WRAPPER(glGenFramebuffers);
    MAP_WRAPPER(glDeleteFramebuffers);
    MAP_WRAPPER(glBindFramebuffer);
    MAP_WRAPPER(glBindFramebufferOES);
    MAP_WRAPPER(glFramebufferTexture2D);
    MAP_WRAPPER(glFramebufferTexture);
    MAP_WRAPPER(glFramebufferTextureLayer);
    MAP_WRAPPER(glFramebufferRenderbuffer);
    MAP_WRAPPER(glGenRenderbuffers);
    MAP_WRAPPER(glDeleteRenderbuffers);
    MAP_WRAPPER(glBindRenderbuffer);
    MAP_WRAPPER(glViewport);
    MAP_WRAPPER(glScissor);
    MAP_WRAPPER(glEnable);
    MAP_WRAPPER(glDisable);
    MAP_WRAPPER(glBlendFunc);
    MAP_WRAPPER(glBlendFuncSeparate);
    MAP_WRAPPER(glBlendEquation);
    MAP_WRAPPER(glBlendEquationSeparate);
    MAP_WRAPPER(glDepthMask);
    MAP_WRAPPER(glDepthFunc);
    MAP_WRAPPER(glCullFace);
    MAP_WRAPPER(glFrontFace);
    MAP_WRAPPER(glTexParameteri);
    MAP_WRAPPER(glTexParameterf);
    MAP_WRAPPER(glTexParameteriv);
    MAP_WRAPPER(glTexParameterfv);
    MAP_WRAPPER(glBufferData);
    MAP_WRAPPER(glBufferSubData);
    MAP_WRAPPER(glTexImage2D);
    MAP_WRAPPER(glTexImage3D);
    MAP_WRAPPER(glTexSubImage2D);
    MAP_WRAPPER(glTexSubImage3D);
    MAP_WRAPPER(glCompressedTexImage2D);
    MAP_WRAPPER(glCompressedTexImage3D);
    MAP_WRAPPER(glCompressedTexSubImage2D);
    MAP_WRAPPER(glCompressedTexSubImage3D);
    MAP_WRAPPER(glTexStorage2D);
    MAP_WRAPPER(glTexStorage3D);
    MAP_WRAPPER(glGenerateMipmap);
    MAP_WRAPPER(glGenerateMipmapOES);
    MAP_WRAPPER(glFinish);
    MAP_WRAPPER(glFlush);
    MAP_WRAPPER(glReadPixels);
    MAP_WRAPPER(glMapBufferOES);
    MAP_WRAPPER(glMapBufferRange);
    MAP_WRAPPER(glFenceSync);
    MAP_WRAPPER(glClientWaitSync);
    MAP_WRAPPER(glWaitSync);
    MAP_WRAPPER(glClear);
    MAP_WRAPPER(glBlitFramebuffer);
    MAP_WRAPPER(glCopyTexImage2D);
    MAP_WRAPPER(glCopyTexSubImage2D);
    MAP_WRAPPER(glCopyTexSubImage3D);
    MAP_WRAPPER(glRenderbufferStorage);
    MAP_WRAPPER(glRenderbufferStorageMultisample);
    MAP_WRAPPER(glGetError);
    MAP_WRAPPER(glCreateShader);
    MAP_WRAPPER(glShaderSource);
    MAP_WRAPPER(glCompileShader);
    MAP_WRAPPER(glDeleteShader);
    MAP_WRAPPER(glCreateProgram);
    MAP_WRAPPER(glAttachShader);
    MAP_WRAPPER(glLinkProgram);
    MAP_WRAPPER(glDeleteProgram);
    MAP_WRAPPER(glUniform1f);
    MAP_WRAPPER(glUniform2f);
    MAP_WRAPPER(glUniform3f);
    MAP_WRAPPER(glUniform4f);
    MAP_WRAPPER(glUniform1i);
    MAP_WRAPPER(glUniform2i);
    MAP_WRAPPER(glUniform3i);
    MAP_WRAPPER(glUniform4i);
    MAP_WRAPPER(glUniform1ui);
    MAP_WRAPPER(glUniform2ui);
    MAP_WRAPPER(glUniform3ui);
    MAP_WRAPPER(glUniform4ui);
    MAP_WRAPPER(glUniform1fv);
    MAP_WRAPPER(glUniform2fv);
    MAP_WRAPPER(glUniform3fv);
    MAP_WRAPPER(glUniform4fv);
    MAP_WRAPPER(glUniform1iv);
    MAP_WRAPPER(glUniform2iv);
    MAP_WRAPPER(glUniform3iv);
    MAP_WRAPPER(glUniform4iv);
    MAP_WRAPPER(glUniform1uiv);
    MAP_WRAPPER(glUniform2uiv);
    MAP_WRAPPER(glUniform3uiv);
    MAP_WRAPPER(glUniform4uiv);
    MAP_WRAPPER(glUniformMatrix2fv);
    MAP_WRAPPER(glUniformMatrix3fv);
    MAP_WRAPPER(glUniformMatrix4fv);
    MAP_WRAPPER(glUniformMatrix2x3fv);
    MAP_WRAPPER(glUniformMatrix3x2fv);
    MAP_WRAPPER(glUniformMatrix2x4fv);
    MAP_WRAPPER(glUniformMatrix4x2fv);
    MAP_WRAPPER(glUniformMatrix3x4fv);
    MAP_WRAPPER(glUniformMatrix4x3fv);
    MAP_WRAPPER(eglCreateSyncKHR);
    MAP_WRAPPER(eglDestroySyncKHR);
    MAP_WRAPPER(eglClientWaitSyncKHR);
    MAP_WRAPPER(eglWaitSyncKHR);
    return raw_address;
}

#undef MAP_WRAPPER

void *dfu_perf_observatory_lookup(const char *name, void *raw_address)
{
    return dfu_perf_observatory_lookup_route(name, raw_address, "direct");
}

void *dfu_perf_observatory_lookup_route(const char *name, void *raw_address,
                                        const char *route)
{
    int formal = dfu_perf_observatory_enabled();
    int graph_enabled = dfu_perf_render_graph_enabled();
    int terrain_profile = dfu_perf_terrain_profile_requires_wrappers();
    int timing_sync = (dfu_frame_timing_enabled() || dfu_frame_trace_armed()) &&
                      dfu_frame_timing_is_sync_symbol(name);
    void *observed = raw_address;

    if (formal || terrain_profile || is_live_draw_symbol(name) ||
        graph_enabled || timing_sync)
        observed = dfu_perf_observatory_lookup_for_mode(name, raw_address, 1);
    if (observed && observed != raw_address)
        dfu_perf_observatory_note_wrapper_route(route);
    return observed;
}
