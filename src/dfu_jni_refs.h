/* SPDX-License-Identifier: GPL-3.0-only */
/* Ownership and local-frame tracking for the fake JNI object model. */

#ifndef DFU_JNI_REFS_H
#define DFU_JNI_REFS_H

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

#define DFU_JNI_REF_MAGIC      UINT32_C(0x47424a52)
#define DFU_JNI_REF_DEAD_MAGIC UINT32_C(0xdead4a52)

typedef void (*dfu_jni_ref_destructor)(void *);

typedef struct {
    uint32_t magic;
    _Atomic uint32_t refs;
    uint8_t permanent;
    uint8_t reserved[3];
    dfu_jni_ref_destructor destroy;
} dfu_jni_ref_header;

typedef struct {
    size_t objects_created;
    size_t objects_destroyed;
    size_t objects_live;
    size_t objects_peak;
    size_t thread_local_refs;
    unsigned local_depth;
} dfu_jni_ref_stats;

int dfu_jni_ref_init(void *object, int permanent,
                    dfu_jni_ref_destructor destroy);
int dfu_jni_ref_is_managed(const void *object);
int dfu_jni_ref_is_permanent(const void *object);
void dfu_jni_ref_retain(void *object);
void dfu_jni_ref_release(void *object);

int dfu_jni_ref_push_local_frame(int capacity);
void *dfu_jni_ref_pop_local_frame(void *result);
void *dfu_jni_ref_new_local(void *object);
void *dfu_jni_ref_new_global(void *object);
void dfu_jni_ref_delete_local(void *object);
void dfu_jni_ref_delete_global(void *object);

int dfu_jni_ref_scope_begin(void);
void dfu_jni_ref_scope_end(int token);
unsigned dfu_jni_ref_scope_depth(void);
void dfu_jni_ref_get_stats(dfu_jni_ref_stats *out);

#endif /* DFU_JNI_REFS_H */
