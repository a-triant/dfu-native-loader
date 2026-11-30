/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Narrow fake JavaVM/JNIEnv surface for Unity's audited native boundary. */
#ifndef DFU_JNI_H
#define DFU_JNI_H

#include <stddef.h>
#include <stdint.h>

#define DFU_JNI_VERSION ((int32_t)0x00010006)

typedef struct dfu_jni_native_method {
    const char *name;
    const char *signature;
    void *function;
} dfu_jni_native_method;

int dfu_jni_init(void);
void *dfu_jni_env(void);
void *dfu_jni_vm(void);
void *dfu_jni_find_native(const char *name, const char *signature);
void *dfu_jni_find_native_for_class(const char *class_name, const char *name,
                                    const char *signature);
size_t dfu_jni_registered_native_count(void);
void *dfu_jni_find_native_by_name(const char *name);

/* Unity 2022's active Android frame-pacing bridge creates a HandlerThread
 * and invokes IL2CPP callbacks from that thread.  The hooks are optional: a
 * port that has not resolved the corresponding IL2CPP exports still gets the
 * safe JNI/Looper object semantics, but the callback thread is not attached
 * to the managed domain. */
typedef void *(*dfu_jni_il2cpp_domain_get_fn)(void);
typedef void *(*dfu_jni_il2cpp_thread_attach_fn)(void *domain);
void dfu_jni_set_il2cpp_thread_hooks(
    dfu_jni_il2cpp_domain_get_fn domain_get,
    dfu_jni_il2cpp_thread_attach_fn thread_attach);
void dfu_jni_choreographer_shutdown(void);

#ifdef DFU_CHOREOGRAPHER_TEST_HOOKS
/* Host-only contract receipt hooks; never used by the runtime path. */
typedef struct dfu_jni_choreographer_test_receipt {
    uint64_t frame_callbacks;
    uint64_t invoke_calls;
    uint64_t find_class_calls;
    uint64_t find_method_calls;
    uint64_t class_scan_steps;
    uint64_t method_scan_steps;
    uint64_t callback_registrations;
    uint64_t proxy_replacements;
    uint64_t wait_count;
    uint64_t timed_wait_count;
    uint64_t timeout_count;
    uint64_t signal_count;
    uint64_t immediate_iterations;
    uint64_t cache_hits;
    uint64_t cache_misses;
} dfu_jni_choreographer_test_receipt;

void dfu_jni_choreographer_test_reset_receipt(void);
int dfu_jni_choreographer_test_set_period_ns(int64_t period_ns);
void dfu_jni_choreographer_test_get_receipt(
    dfu_jni_choreographer_test_receipt *receipt);
uint64_t dfu_jni_choreographer_test_wait_count(void);
uint64_t dfu_jni_choreographer_test_timed_wait_count(void);
uint64_t dfu_jni_choreographer_test_timeout_count(void);
uint64_t dfu_jni_choreographer_test_signal_count(void);
int64_t dfu_jni_choreographer_test_last_frame_time(void);
void dfu_jni_choreographer_test_signal_spurious(void);
#endif

/* Adapter-owned Java stand-ins.  They are opaque JNI handles and are never
 * copied into the guest payload. */
void *dfu_jni_find_class(const char *class_name);
void *dfu_jni_new_object(const char *class_name);
void *dfu_jni_new_string(const char *text);
/* Host-owned storage exposed through the standard JNI direct-buffer slots.
 * The returned local handle does not own the pointed-to bytes. */
void *dfu_jni_new_direct_buffer(void *address, size_t capacity);
/* Native input bridge objects.  These are adapter-owned Android stand-ins;
 * the guest consumes them through UnityPlayer.nativeInjectEvent. */
void *dfu_jni_input_key_event(int action, int keycode, int scancode);
void *dfu_jni_input_key_event_source(int action, int keycode, int scancode,
                                     int source, int device_id);
void *dfu_jni_input_motion_event(float left_x, float left_y, float right_x,
                                 float right_y, float left_trigger,
                                 float right_trigger, float hat_x,
                                 float hat_y);
uint64_t dfu_jni_input_event_sequence(const void *event);
int64_t dfu_jni_input_event_time(const void *event);
int64_t dfu_jni_input_down_time(const void *event);
void *dfu_jni_input_pointer_event(int action, float x, float y,
                                  int button_state);
void dfu_jni_set_input_enabled(int enabled);
/* Keep static InputDevice publication fail-closed while allowing an explicit
 * joystick/key event to resolve its own non-null InputEvent.getDevice(). */
void dfu_jni_set_input_event_device_enabled(int enabled);
void dfu_jni_set_paths(const char *native_library_dir,
                       const char *files_dir, const char *cache_dir,
                       const char *package_name);

/* Unimplemented-slot receipt.  Every call through an absent JNI slot is
 * counted; the diagnostic also reports the guest caller so the vtable load at
 * that address identifies the slot.  Host tests use the counter. */
size_t dfu_jni_absent_slot_hits(void);

/* The original managed importer remains responsible for extraction,
 * validation, and installation.  The bridge privately records the exact
 * regular file delivered through OnFilePicked; this operation removes that
 * same file only after the caller has observed the original managed success
 * state. */
int dfu_jni_import_cleanup_source(void);

#endif
