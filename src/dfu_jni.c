/* SPDX-License-Identifier: GPL-3.0-or-later */

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "dfu_jni.h"
#include "dfu_frame_trace.h"

#include "dfu_android.h"
#include "dfu_audio.h"
#include "dfu_diagnostics.h"
#include "dfu_jni_refs.h"
#include "dfu_jni_slots.h"

#include <errno.h>
#include <dirent.h>
#include <inttypes.h>
#include <limits.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define DFU_JNI_VTABLE_COUNT JNI_SLOT_COUNT
#define DFU_JNI_VM_VTABLE_COUNT 8
#define DFU_JNI_NATIVE_MAX 512u
#define DFU_JNI_STRING_MAX_UTF16_UNITS (1024u * 1024u)

enum dfu_object_kind {
    DFU_OBJECT_CLASS = 1,
    DFU_OBJECT_METHOD = 2,
    DFU_OBJECT_STRING = 3,
    DFU_OBJECT_INSTANCE = 4,
    DFU_OBJECT_FIELD = 5,
    DFU_OBJECT_BYTE_ARRAY = 6,
    DFU_OBJECT_OBJECT_ARRAY = 7,
    DFU_OBJECT_INT_ARRAY = 8,
    DFU_OBJECT_DIRECT_BUFFER = 9,
};

typedef union dfu_jvalue {
    int32_t i;
    int64_t j;
    void *l;
} dfu_jvalue;

typedef struct dfu_object {
    dfu_jni_ref_header ref;
    enum dfu_object_kind kind;
    struct dfu_object *owner;
    struct dfu_object *next;
    char *class_name;
    char *name;
    char *signature;
    char *text;
    size_t text_length;
    uint16_t *utf16_chars;
    size_t utf16_length;
    char *modified_utf8;
    size_t modified_utf8_length;
    int has_utf16;
    unsigned char *array_data;
    size_t array_length;
    int32_t *int_array;
    struct dfu_object **object_elements;
    size_t object_count;
    uint32_t flags;
    int64_t number;
    int64_t length;
    void *direct_data;
    size_t direct_capacity;
    unsigned input_kind;
    int input_action;
    int input_keycode;
    int input_source;
    int input_device_id;
    int input_tool_type;
    int input_meta_state;
    int input_button_state;
    int input_repeat;
    int input_scancode;
    int input_event_flags;
    int input_unicode;
    int input_action_button;
    int input_axis_id;
    int input_range_source;
    unsigned input_range_count;
    unsigned input_iterator_position;
    struct dfu_object *input_iterator_list;
    int input_device_sources;
    int input_device_vendor;
    int input_device_product;
    int input_device_controller_number;
    float input_range_min;
    float input_range_max;
    float input_range_flat;
    float input_range_fuzz;
    float input_range_resolution;
    int64_t input_event_time;
    int64_t input_down_time;
    uint64_t input_event_sequence;
    float input_axis[32];
} dfu_object;

typedef struct dfu_native_entry {
    dfu_object *owner;
    char *name;
    char *signature;
    void *function;
} dfu_native_entry;

static void *env_table[DFU_JNI_VTABLE_COUNT];
static void *vm_table[DFU_JNI_VM_VTABLE_COUNT];
static _Thread_local void *env_table_pointer;
static void *vm_table_pointer;
static pthread_mutex_t object_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t native_lock = PTHREAD_MUTEX_INITIALIZER;
/* Searchable identities only. Other permanent stand-ins are registry-rooted.
 * Link class/method descriptors here only after metadata is complete. */
static dfu_object *objects;
static dfu_native_entry natives[DFU_JNI_NATIVE_MAX];
static size_t native_count;
static pthread_once_t jni_table_once = PTHREAD_ONCE_INIT;
static _Thread_local dfu_object *pending_exception;
/* A guest-created throwable is a transient object: the pending exception must
 * own a global reference or it can be released with the local frame before the
 * guest calls ExceptionOccurred. */
static _Thread_local void *pending_exception_ref;
static dfu_object *io_exception_object;
static dfu_object *null_pointer_exception_object;
static dfu_object *file_not_found_exception_object;
static dfu_object *index_out_of_bounds_exception_object;
static pthread_mutex_t path_lock = PTHREAD_MUTEX_INITIALIZER;
static char native_library_dir[1024] = ".";
static char files_dir[1024] = "/tmp/dfu-files";
static char cache_dir[1024] = "/tmp/dfu-cache";
static char package_name[256] = "com.dfworkshop.daggerfallunity";
static dfu_object *application_info_object_value;
static dfu_object *package_manager_object_value;
static dfu_object *package_info_object_value;
static dfu_object *process_priority_illegal_exception;
static dfu_object *process_priority_security_exception;
static dfu_object *process_priority_runtime_exception;
static volatile unsigned process_priority_diag_count;
static pthread_mutex_t import_source_lock = PTHREAD_MUTEX_INITIALIZER;
static char import_source_path[PATH_MAX];
static struct stat import_source_identity;
static int import_source_recorded;
static int import_source_cleanup_done;

/* Unity's nativeInjectEvent path observes the Java event object while the
 * call is in flight and may retain a small amount of queue state afterward.
 * Keep a bounded ring of immutable-per-injection handles, matching the
 * proven Oceanhorn/Gunbrick adapter instead of reusing one mutable object for
 * every SDL event. */
#define DFU_INPUT_KEY_EVENT_SLOTS 64u
#define DFU_INPUT_MOTION_EVENT_SLOTS 32u
#define DFU_INPUT_MOTION_EVENT_CLONE_SLOTS 64u
#define DFU_INPUT_MOTION_RANGE_COUNT 8u
#define DFU_INPUT_SOURCE_GAMEPAD UINT32_C(0x01000611)
#define DFU_INPUT_SOURCE_JOYSTICK UINT32_C(0x01000010)
#define DFU_INPUT_SOURCE_TOUCHSCREEN UINT32_C(0x00001002)
#define DFU_INPUT_SOURCE_MOUSE UINT32_C(0x00002002)

enum {
    DFU_INPUT_NONE = 0,
    DFU_INPUT_KEY_EVENT = 1,
    DFU_INPUT_MOTION_EVENT = 2,
    DFU_INPUT_DEVICE = 3,
    DFU_INPUT_MOTION_RANGE = 4,
    DFU_INPUT_MOTION_RANGE_LIST = 5,
    DFU_INPUT_MOTION_RANGE_ITERATOR = 6,
    DFU_INPUT_DEVICE_MANAGER = 7,
};

static pthread_mutex_t input_object_lock = PTHREAD_MUTEX_INITIALIZER;
static dfu_object *input_key_event_slots[DFU_INPUT_KEY_EVENT_SLOTS];
static dfu_object *input_motion_event_slots[DFU_INPUT_MOTION_EVENT_SLOTS];
static dfu_object *input_motion_event_clone_slots[
    DFU_INPUT_MOTION_EVENT_CLONE_SLOTS];
static unsigned input_key_event_position;
static unsigned input_motion_event_position;
static unsigned input_motion_event_clone_position;
static int64_t input_key_down_time[256];
static dfu_object *input_device_object_value;
static dfu_object *input_touch_device_object_value;
static dfu_object *input_manager_object_value;
static dfu_object *input_motion_range_list_value;
static dfu_object *input_touch_motion_range_list_value;
static dfu_object *input_motion_range_iterator_value;
static dfu_object *input_touch_motion_range_iterator_value;
static dfu_object *input_motion_ranges[DFU_INPUT_MOTION_RANGE_COUNT];
static volatile int input_device_enabled;
static volatile int input_event_device_enabled;
static int64_t input_pointer_down_time;
static uint64_t input_event_sequence;
static const int input_motion_range_axes[DFU_INPUT_MOTION_RANGE_COUNT] = {
    0, 1, 11, 14, 15, 16, 17, 18,
};

static volatile unsigned input_contract_diag_count;
static volatile unsigned input_event_diag_count;
static volatile unsigned input_key_diag_count;
static volatile unsigned input_range_diag_count;

static int input_contract_diag_enabled(void)
{
    const char *setting = getenv("DFU_INPUT_CONTRACT_DIAGNOSTICS");
    return setting && strcmp(setting, "1") == 0;
}

static void input_contract_diag(const char *key, const char *detail)
{
    unsigned sequence;

    if (!input_contract_diag_enabled() || !dfu_diag_is_active() || !key ||
        !detail)
        return;
    sequence = __sync_fetch_and_add(&input_contract_diag_count, 1);
    if (sequence >= 96u)
        return;
    dfu_diag_emit(key, detail);
}

static void input_bounded_diag(const char *key, const char *detail,
                               volatile unsigned *counter,
                               unsigned limit)
{
    unsigned sequence;

    if (!input_contract_diag_enabled() || !dfu_diag_is_active() || !key ||
        !detail || !counter)
        return;
    sequence = __sync_fetch_and_add(counter, 1);
    if (sequence >= limit)
        return;
    dfu_diag_emit(key, detail);
}

static void input_event_diag(const char *detail)
{
    input_bounded_diag("input-event-axis", detail, &input_event_diag_count,
                       96u);
}

static void input_key_diag(const dfu_object *value, const char *method,
                           int64_t result)
{
    char detail[320];

    if (!value || !method || !dfu_diag_is_active() ||
        !input_contract_diag_enabled())
        return;
    (void)snprintf(detail, sizeof(detail),
                   "path=KeyEvent.%s seq=%" PRIu64
                   " action=%d keycode=%d source=0x%x device=%d result=%" PRId64,
                   method, value->input_event_sequence, value->input_action,
                   value->input_keycode, (unsigned)value->input_source,
                   value->input_device_id, result);
    input_bounded_diag("input-event-key", detail, &input_key_diag_count,
                       96u);
}

static void input_range_diag(const char *detail)
{
    input_bounded_diag("input-motion-range", detail, &input_range_diag_count,
                       96u);
}

static dfu_object *new_instance(const char *class_name);

#define DFU_INPUT_STREAM_CLOSED UINT32_C(1)
static volatile unsigned asset_open_diag_count;
static volatile unsigned asset_read_diag_count;

/* Unity 2022's active Android frame-pacing path is not an optional
 * diagnostic: libunity contains the Choreographer/HandlerThread bridge and
 * calls it on the normal render path.  Keep this state deliberately narrow
 * and adapter-owned.  It does not call nativeRender or issue an EGL/SDL swap;
 * it only reproduces the Java proxy/message/frame-callback ordering used by
 * the proven Unity ports. */
#define DFU_PROXY_HANDLER_CALLBACK UINT32_C(1)
#define DFU_PROXY_FRAME_CALLBACK   UINT32_C(2)
#define DFU_PROXY_RUNNABLE         UINT32_C(4)
#define DFU_PROXY_REFLECTION       UINT32_C(8)

/* v1.1.1.9's FolderBrowserAndroid calls NativeFilePicker.PickFile with the
 * MIME filter application/zip.  The Android plugin reaches that operation as
 * NativeFilePicker.RequestPermission/PickFiles plus an AndroidJavaProxy
 * callback.  The R36S port replaces only that unavailable platform picker:
 * one regular .zip in the PortMaster import inbox is returned through the
 * same OnFilePicked callback, while zero or multiple candidates return null.
 * The original managed unzip/validation/copy path remains authoritative. */

/* External lifecycle operations serialize across join. Never take this lock
 * from the worker: an external stopper may hold it while joining us. */
static pthread_mutex_t choreo_lifecycle_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t choreo_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t choreo_condition;
static pthread_once_t choreo_condition_once = PTHREAD_ONCE_INIT;
static int choreo_condition_init_result;
static dfu_object *choreo_proxy;
static dfu_object *choreo_looper;
static dfu_object *choreo_choreographer;
static dfu_object *choreo_message;
static dfu_object *choreo_frame_box;
static dfu_object *choreo_frame_args;
static dfu_object *choreo_message_args;
static pthread_mutex_t choreo_initialization_lock = PTHREAD_MUTEX_INITIALIZER;
static _Atomic int choreo_objects_initialized;
static _Atomic int choreo_callback_methods_initialized;
static dfu_object *choreo_handler_class_cache;
static dfu_object *choreo_handler_method_cache;
static dfu_object *choreo_frame_class_cache;
static dfu_object *choreo_frame_method_cache;
static pthread_t choreo_thread;
static int choreo_thread_started;
static int choreo_thread_stop;
static int choreo_message_pending;
static dfu_jni_il2cpp_domain_get_fn choreo_domain_get;
static dfu_jni_il2cpp_thread_attach_fn choreo_thread_attach;
static uint64_t choreo_new_proxy_count;
static uint64_t choreo_handler_thread_start_count;
static uint64_t choreo_looper_count;
static uint64_t choreo_message_obtain_count;
static uint64_t choreo_message_send_count;
static uint64_t choreo_handle_message_count;
static uint64_t choreo_post_frame_count;
static uint64_t choreo_do_frame_count;
static uint64_t choreo_il2cpp_attach_count;
static uint64_t choreo_first_use_sequence;
static int choreo_summary_emitted;
#ifdef DFU_CHOREOGRAPHER_TEST_HOOKS
static uint64_t choreo_test_frame_callbacks;
static uint64_t choreo_test_invoke_calls;
static uint64_t choreo_test_find_class_calls;
static uint64_t choreo_test_find_method_calls;
static uint64_t choreo_test_class_scan_steps;
static uint64_t choreo_test_method_scan_steps;
static uint64_t choreo_test_callback_registrations;
static uint64_t choreo_test_proxy_replacements;
static uint64_t choreo_test_wait_count;
static uint64_t choreo_test_timed_wait_count;
static uint64_t choreo_test_timeout_count;
static uint64_t choreo_test_signal_count;
static uint64_t choreo_test_immediate_iterations;
static uint64_t choreo_test_cache_hits;
static uint64_t choreo_test_cache_misses;
static int64_t choreo_test_last_frame_time;
static int64_t choreo_test_period_ns = INT64_C(16666667);
#endif

static void initialize_choreographer_condition(void)
{
    pthread_condattr_t attributes;
    int result = pthread_condattr_init(&attributes);
    int attributes_initialized = result == 0;

    if (result == 0)
        result = pthread_condattr_setclock(&attributes, CLOCK_MONOTONIC);
    if (result == 0)
        result = pthread_cond_init(&choreo_condition, &attributes);
    if (attributes_initialized)
        (void)pthread_condattr_destroy(&attributes);
    choreo_condition_init_result = result;
}

static int choreographer_condition_ready(void)
{
    (void)pthread_once(&choreo_condition_once,
                       initialize_choreographer_condition);
    return choreo_condition_init_result == 0;
}

static int monotonic_deadline_timespec(int64_t deadline,
                                       struct timespec *result)
{
    if (!result || deadline < 0)
        return -1;
    result->tv_sec = (time_t)(deadline / INT64_C(1000000000));
    result->tv_nsec = (long)(deadline % INT64_C(1000000000));
    return 0;
}

static int choreographer_condition_wait_locked(void)
{
    DFU_TRACE_SCOPE(choreo_wait_timing, DFU_TRACE_CHOREO_WAIT);
#ifdef DFU_CHOREOGRAPHER_TEST_HOOKS
    choreo_test_wait_count++;
#endif
    return pthread_cond_wait(&choreo_condition, &choreo_lock);
}

static int choreographer_condition_timedwait_locked(
    const struct timespec *deadline)
{
    DFU_TRACE_SCOPE(choreo_wait_timing, DFU_TRACE_CHOREO_WAIT);
    int result;
#ifdef DFU_CHOREOGRAPHER_TEST_HOOKS
    choreo_test_timed_wait_count++;
#endif
    result = pthread_cond_timedwait(&choreo_condition, &choreo_lock,
                                    deadline);
#ifdef DFU_CHOREOGRAPHER_TEST_HOOKS
    if (result == ETIMEDOUT)
        choreo_test_timeout_count++;
#endif
    return result;
}

static void choreographer_condition_signal_locked(void)
{
#ifdef DFU_CHOREOGRAPHER_TEST_HOOKS
    choreo_test_signal_count++;
#endif
    (void)pthread_cond_signal(&choreo_condition);
}

static void choreographer_note(const char *event, uint64_t *counter)
{
    uint64_t count;
    uint64_t order;
    char detail[160];
    if (!event || !counter)
        return;
    count = __sync_add_and_fetch(counter, 1);
    if (count != 1)
        return;
    order = __sync_add_and_fetch(&choreo_first_use_sequence, 1);
    (void)snprintf(detail, sizeof(detail),
                   "event=%s order=%" PRIu64 " count=1", event, order);
    dfu_diag_emit("choreographer-first-use", detail);
}

static void choreographer_emit_summary(void)
{
    char detail[512];
    if (!dfu_diag_is_active() || choreo_summary_emitted)
        return;
    (void)snprintf(
        detail, sizeof(detail),
        "newInterfaceProxy=%" PRIu64 " HandlerThread.start=%" PRIu64
        " Looper=%" PRIu64 " Message.obtain=%" PRIu64
        " Message.sendToTarget=%" PRIu64 " handleMessage=%" PRIu64
        " postFrameCallback=%" PRIu64 " doFrame=%" PRIu64
        " il2cpp_thread_attach=%" PRIu64,
        __atomic_load_n(&choreo_new_proxy_count, __ATOMIC_RELAXED), __atomic_load_n(&choreo_handler_thread_start_count, __ATOMIC_RELAXED),
        __atomic_load_n(&choreo_looper_count, __ATOMIC_RELAXED), __atomic_load_n(&choreo_message_obtain_count, __ATOMIC_RELAXED),
        __atomic_load_n(&choreo_message_send_count, __ATOMIC_RELAXED), __atomic_load_n(&choreo_handle_message_count, __ATOMIC_RELAXED),
        __atomic_load_n(&choreo_post_frame_count, __ATOMIC_RELAXED), __atomic_load_n(&choreo_do_frame_count, __ATOMIC_RELAXED),
        __atomic_load_n(&choreo_il2cpp_attach_count, __ATOMIC_RELAXED));
    dfu_diag_emit("choreographer-summary", detail);
    choreo_summary_emitted = 1;
}

static dfu_object *find_class(const char *name);
static dfu_object *find_method(dfu_object *owner, const char *name,
                               const char *signature);
static int object_has_class(const dfu_object *object, const char *class_name);

static void jni_diag_lookup(const char *operation, const char *class_name,
                            const char *name, const char *signature)
{
    char text[256];
    if (!dfu_diag_is_active())
        return;
    (void)snprintf(text, sizeof(text), "JNI.%s:%s:%s:%s",
                   operation ? operation : "operation",
                   class_name ? class_name : "?", name ? name : "?",
                   signature ? signature : "?");
    dfu_diag_set_last_operation(text);
}

static void jni_diag_method_call(const char *operation, dfu_object *method)
{
    const char *class_name = NULL;
    if (method && method->owner)
        class_name = method->owner->class_name;
    jni_diag_lookup(operation, class_name, method ? method->name : NULL,
                    method ? method->signature : NULL);
}

/* The resolution investigation needs the values crossing the Android display
 * boundary, but a full JNI trace would drown the late-frame evidence.  Keep a
 * bounded opt-in receipt for only the display/metrics members that can affect
 * Unity's Screen.currentResolution and refresh-rate decisions.  This helper
 * observes the existing fallback values; it does not change them. */
static volatile unsigned display_contract_diag_count;

static int jni_display_field_name(const char *name)
{
    return name && (strcmp(name, "widthPixels") == 0 ||
                    strcmp(name, "heightPixels") == 0 ||
                    strcmp(name, "densityDpi") == 0 ||
                    strcmp(name, "density") == 0 ||
                    strcmp(name, "scaledDensity") == 0 ||
                    strcmp(name, "xdpi") == 0 ||
                    strcmp(name, "ydpi") == 0);
}

static int jni_display_method_name(const char *name)
{
    return name && (strcmp(name, "getSystemService") == 0 ||
                    strcmp(name, "getDefaultDisplay") == 0 ||
                    strcmp(name, "getMetrics") == 0 ||
                    strcmp(name, "getRealMetrics") == 0 ||
                    strcmp(name, "getWidth") == 0 ||
                    strcmp(name, "getRawWidth") == 0 ||
                    strcmp(name, "getHeight") == 0 ||
                    strcmp(name, "getRawHeight") == 0 ||
                    strcmp(name, "getRotation") == 0 ||
                    strcmp(name, "getDisplayId") == 0 ||
                    strcmp(name, "getRefreshRate") == 0);
}

static void jni_diag_display_contract(const char *operation,
                                      const char *class_name,
                                      const char *member,
                                      const char *signature,
                                      const char *result_class,
                                      int has_integer,
                                      int64_t integer_value)
{
    char detail[512];
    unsigned sequence;

    if (!dfu_diag_is_active() ||
        (!jni_display_field_name(member) && !jni_display_method_name(member)))
        return;
    sequence = __sync_fetch_and_add(&display_contract_diag_count, 1);
    if (sequence >= 128u)
        return;
    if (has_integer) {
        (void)snprintf(detail, sizeof(detail),
                       "op=%s class=%s member=%s signature=%s result_class=%s value=%" PRId64,
                       operation ? operation : "unknown",
                       class_name ? class_name : "?", member ? member : "?",
                       signature ? signature : "?",
                       result_class ? result_class : "?", integer_value);
    } else {
        (void)snprintf(detail, sizeof(detail),
                       "op=%s class=%s member=%s signature=%s result_class=%s value=unavailable",
                       operation ? operation : "unknown",
                       class_name ? class_name : "?", member ? member : "?",
                       signature ? signature : "?",
                       result_class ? result_class : "?");
    }
    dfu_diag_emit("android-display-contract", detail);
}

static void destroy_object(void *opaque)
{
    dfu_object *object = opaque;
    if (!object)
        return;
    if (object->object_elements) {
        for (size_t index = 0; index < object->object_count; ++index)
            dfu_jni_ref_release(object->object_elements[index]);
    }
    free(object->class_name);
    free(object->name);
    free(object->signature);
    free(object->text);
    free(object->utf16_chars);
    free(object->modified_utf8);
    free(object->array_data);
    free(object->int_array);
    free(object->object_elements);
    free(object);
}

static dfu_object *new_object(enum dfu_object_kind kind, int permanent)
{
    dfu_object *object = calloc(1, sizeof(*object));
    if (!object || dfu_jni_ref_init(object, permanent, destroy_object) != 0) {
        free(object);
        return NULL;
    }
    object->kind = kind;
    return object;
}

/* Only constructor-private candidates may be discarded. No lookup list or
 * returned handle owns them yet. Drop local nodes as well as registry refs;
 * permanent candidates have a single private construction reference. Never
 * call this under object_lock: final destruction can reenter JNI. */
static void discard_unpublished_object(dfu_object *object)
{
    int saved_errno = errno;
    if (!object)
        return;
    if (object->ref.permanent) {
        object->ref.permanent = 0;
        dfu_jni_ref_release(object);
    } else {
        dfu_jni_ref_delete_local(object);
    }
    errno = saved_errno;
}

static dfu_object *managed_object(void *handle)
{
    return dfu_jni_ref_is_managed(handle) ? (dfu_object *)handle : NULL;
}

static dfu_object *new_instance(const char *class_name)
{
    dfu_object *object = new_object(DFU_OBJECT_INSTANCE, 1);
    if (!object)
        return NULL;
    object->class_name = strdup(class_name ? class_name :
                                "java/lang/Object");
    if (!object->class_name) {
        discard_unpublished_object(object);
        return NULL;
    }
    return object;
}

/* Android hands an instance created inside a native call back as a local
 * reference: it is mutable state for one call, not process identity.  Route
 * those objects through the ordinary non-permanent ownership path so the
 * registry counts them and the owning thread's frame/detach can reclaim them,
 * while identity singletons and class/method descriptors stay permanent.
 * Ownership survives return to the guest because the adapter's base frame is
 * only dropped by an explicit frame pop or DetachCurrentThread. */
static dfu_object *new_transient_instance(const char *class_name)
{
    dfu_object *object = new_object(DFU_OBJECT_INSTANCE, 0);
    if (!object)
        return NULL;
    object->class_name = strdup(class_name ? class_name :
                                "java/lang/Object");
    if (!object->class_name) {
        discard_unpublished_object(object);
        return NULL;
    }
    return object;
}

#define DFU_SHADOW_FILES_ASSET "pram-shadow-files"
#define DFU_IO_EXCEPTION_CLASS "java/io/IOException"
#define DFU_FILE_NOT_FOUND_EXCEPTION_CLASS "java/io/FileNotFoundException"
#define DFU_INDEX_OUT_OF_BOUNDS_EXCEPTION_CLASS \
    "java/lang/IndexOutOfBoundsException"

/* Allocation failure must not mark a permanent singleton initialized. Build
 * privately, publish once, and permit a later caller to retry after OOM. */
static dfu_object *singleton_instance(dfu_object **slot, const char *class_name)
{
    pthread_mutex_lock(&object_lock);
    dfu_object *result = *slot;
    pthread_mutex_unlock(&object_lock);
    if (result) return result;
    dfu_object *candidate = new_instance(class_name);
    if (!candidate) return NULL;
    pthread_mutex_lock(&object_lock);
    result = *slot;
    if (!result) { *slot = candidate; result = candidate; }
    pthread_mutex_unlock(&object_lock);
    if (result != candidate) discard_unpublished_object(candidate);
    return result;
}

/* Exactly one pending exception per thread.  A guest Throw() holds a global
 * reference while an adapter-raised singleton is a plain object; recording a
 * new exception must drop the previous reference, or ExceptionOccurred keeps
 * returning the older throwable and a type-based catch sees the wrong class. */
static void set_pending_exception(dfu_object *value)
{
    if (!value)
        return;
    if (pending_exception_ref) {
        dfu_jni_ref_delete_global(pending_exception_ref);
        pending_exception_ref = NULL;
    }
    pending_exception = value;
}

static void raise_shadow_files_missing_exception(void)
{
    dfu_object *value = singleton_instance(&io_exception_object, DFU_IO_EXCEPTION_CLASS);
    set_pending_exception(value);
}

/* Raise one of the adapter's typed throwables.  The object is a process-lifetime
 * singleton: Unity clears, stringifies and may rethrow the same pending
 * exception, so a per-call object would be freed while the guest still holds
 * it.  Allocation failure leaves no pending exception rather than publishing a
 * partially built one, and a later caller can retry. */
static dfu_object *raise_adapter_exception(dfu_object **slot,
                                          const char *class_name)
{
    dfu_object *value = singleton_instance(slot, class_name);
    set_pending_exception(value);
    return value;
}

#define DFU_ANDROID_THREAD_PRIORITY_MIN (-20)
#define DFU_ANDROID_THREAD_PRIORITY_MAX 19

static void process_priority_raise_exception(const char *class_name)
{
    dfu_object **slot = strcmp(class_name, "java/lang/IllegalArgumentException") == 0
        ? &process_priority_illegal_exception
        : strcmp(class_name, "java/lang/SecurityException") == 0
        ? &process_priority_security_exception : &process_priority_runtime_exception;
    dfu_object *value = singleton_instance(slot, class_name);
    set_pending_exception(value);
}

static void process_priority_failure_diag(int android_tid, int target_tid,
                                          int priority, int error_number,
                                          const char *exception_class)
{
    char detail[256];
    unsigned sequence;

    if (!dfu_diag_is_active() || !exception_class)
        return;
    sequence = __sync_fetch_and_add(&process_priority_diag_count, 1);
    if (sequence >= 32u)
        return;
    (void)snprintf(detail, sizeof(detail),
                   "tid=%d target=%d priority=%d errno=%d exception=%s",
                   android_tid, target_tid, priority, error_number,
                   exception_class);
    dfu_diag_emit("android-process-priority", detail);
}

static int process_priority_current_tid(void)
{
#ifdef SYS_gettid
    long value = syscall(SYS_gettid);
    if (value <= 0 || value > INT_MAX) {
        errno = EINVAL;
        return -1;
    }
    return (int)value;
#else
    errno = ENOSYS;
    return -1;
#endif
}

static int process_priority_method(const dfu_object *method)
{
    return method && method->name && method->signature &&
           strcmp(method->name, "setThreadPriority") == 0 &&
           strcmp(method->signature, "(II)V") == 0;
}

static void dispatch_android_process_set_thread_priority(
    const dfu_jvalue *arguments)
{
    int android_tid;
    int target_tid;
    int priority;
    int error_number;
    const char *exception_class;

    if (!arguments) {
        process_priority_raise_exception("java/lang/IllegalArgumentException");
        process_priority_failure_diag(0, -1, 0, EINVAL,
                                      "java/lang/IllegalArgumentException");
        return;
    }

    android_tid = arguments[0].i;
    priority = arguments[1].i;
    target_tid = android_tid;
    if (android_tid < 0 || priority < DFU_ANDROID_THREAD_PRIORITY_MIN ||
        priority > DFU_ANDROID_THREAD_PRIORITY_MAX) {
        process_priority_raise_exception("java/lang/IllegalArgumentException");
        process_priority_failure_diag(
            android_tid, target_tid, priority, EINVAL,
            "java/lang/IllegalArgumentException");
        return;
    }
    if (target_tid == 0)
        target_tid = process_priority_current_tid();
    if (target_tid <= 0) {
        error_number = errno ? errno : EINVAL;
        exception_class = "java/lang/IllegalArgumentException";
        process_priority_raise_exception(exception_class);
        process_priority_failure_diag(android_tid, target_tid, priority,
                                      error_number, exception_class);
        return;
    }

    if (setpriority(PRIO_PROCESS, (id_t)target_tid, priority) == 0)
        return;

    error_number = errno;
    if (error_number == EACCES || error_number == EPERM)
        exception_class = "java/lang/SecurityException";
    else if (error_number == EINVAL || error_number == ESRCH)
        exception_class = "java/lang/IllegalArgumentException";
    else
        exception_class = "java/lang/RuntimeException";
    process_priority_raise_exception(exception_class);
    process_priority_failure_diag(android_tid, target_tid, priority,
                                  error_number, exception_class);
}

static int64_t input_monotonic_millis(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return 0;
    return (int64_t)now.tv_sec * INT64_C(1000) + now.tv_nsec / INT64_C(1000000);
}

static int input_objects_ready_locked(void)
{
    if (!input_device_object_value) {
        input_device_object_value = new_instance("android/view/InputDevice");
        if (input_device_object_value) {
            input_device_object_value->input_kind = DFU_INPUT_DEVICE;
            input_device_object_value->input_device_id = 1;
            input_device_object_value->input_device_sources =
                (int)DFU_INPUT_SOURCE_GAMEPAD;
            input_device_object_value->input_device_vendor = 1118;
            input_device_object_value->input_device_product = 654;
            input_device_object_value->input_device_controller_number = 1;
        }
    }
    if (!input_touch_device_object_value) {
        input_touch_device_object_value =
            new_instance("android/view/InputDevice");
        if (input_touch_device_object_value) {
            input_touch_device_object_value->input_kind = DFU_INPUT_DEVICE;
            input_touch_device_object_value->input_device_id = 0;
            input_touch_device_object_value->input_device_sources =
                (int)DFU_INPUT_SOURCE_TOUCHSCREEN;
            input_touch_device_object_value->input_device_vendor = 0;
            input_touch_device_object_value->input_device_product = 0;
            input_touch_device_object_value->input_device_controller_number = 0;
        }
    }
    if (!input_manager_object_value) {
        input_manager_object_value =
            new_instance("android/hardware/input/InputManager");
        if (input_manager_object_value)
            input_manager_object_value->input_kind = DFU_INPUT_DEVICE_MANAGER;
    }
    if (!input_motion_range_list_value) {
        input_motion_range_list_value = new_instance("java/util/ArrayList");
        if (input_motion_range_list_value)
            input_motion_range_list_value->input_kind =
                DFU_INPUT_MOTION_RANGE_LIST;
        if (input_motion_range_list_value)
            input_motion_range_list_value->input_range_count =
                DFU_INPUT_MOTION_RANGE_COUNT;
    }
    if (!input_touch_motion_range_list_value) {
        input_touch_motion_range_list_value = new_instance("java/util/ArrayList");
        if (input_touch_motion_range_list_value) {
            input_touch_motion_range_list_value->input_kind =
                DFU_INPUT_MOTION_RANGE_LIST;
            input_touch_motion_range_list_value->input_range_count = 0;
        }
    }
    if (!input_motion_range_iterator_value) {
        input_motion_range_iterator_value = new_instance("java/util/Iterator");
        if (input_motion_range_iterator_value)
            input_motion_range_iterator_value->input_kind =
                DFU_INPUT_MOTION_RANGE_ITERATOR;
    }
    if (!input_touch_motion_range_iterator_value) {
        input_touch_motion_range_iterator_value =
            new_instance("java/util/Iterator");
        if (input_touch_motion_range_iterator_value)
            input_touch_motion_range_iterator_value->input_kind =
                DFU_INPUT_MOTION_RANGE_ITERATOR;
    }
    for (unsigned index = 0; index < DFU_INPUT_MOTION_RANGE_COUNT; ++index) {
        if (!input_motion_ranges[index]) {
            input_motion_ranges[index] =
                new_instance("android/view/InputDevice$MotionRange");
            if (input_motion_ranges[index]) {
                input_motion_ranges[index]->input_kind =
                    DFU_INPUT_MOTION_RANGE;
                input_motion_ranges[index]->input_axis_id =
                    input_motion_range_axes[index];
                input_motion_ranges[index]->input_range_source =
                    (int)DFU_INPUT_SOURCE_JOYSTICK;
                input_motion_ranges[index]->input_range_min =
                    (input_motion_range_axes[index] == 17 ||
                     input_motion_range_axes[index] == 18) ? 0.0f : -1.0f;
                input_motion_ranges[index]->input_range_max = 1.0f;
                input_motion_ranges[index]->input_range_flat =
                    (input_motion_range_axes[index] == 15 ||
                     input_motion_range_axes[index] == 16) ? 0.0f : 0.05f;
                input_motion_ranges[index]->input_range_fuzz = 0.0f;
                input_motion_ranges[index]->input_range_resolution =
                    1.0f / 32767.0f;
            }
        }
    }
    if (!input_device_object_value || !input_touch_device_object_value ||
        !input_manager_object_value ||
        !input_motion_range_list_value ||
        !input_touch_motion_range_list_value ||
        !input_motion_range_iterator_value ||
        !input_touch_motion_range_iterator_value)
        return 0;
    for (unsigned index = 0; index < DFU_INPUT_MOTION_RANGE_COUNT; ++index)
        if (!input_motion_ranges[index])
            return 0;
    return 1;
}

static dfu_object *input_device_for_id_locked(int id)
{
    if (id == 0)
        return input_touch_device_object_value;
    if (id == 1)
        return input_device_object_value;
    return NULL;
}

static dfu_object *input_next_slot(dfu_object **slots, unsigned count,
                                   unsigned *position, const char *class_name,
                                   unsigned input_kind)
{
    dfu_object *object;
    unsigned index;
    if (!slots || count == 0 || !position)
        return NULL;
    index = (*position)++ % count;
    object = slots[index];
    if (!object) {
        object = new_instance(class_name);
        if (!object)
            return NULL;
        object->input_kind = input_kind;
        slots[index] = object;
    }
    return object;
}

/* Unity 2022.3.62f3 copies injected MotionEvents into its private event
 * queue with MotionEvent.obtain(MotionEvent).  Keep those copies in a
 * separate ring: reusing the injection ring here could overwrite the source
 * event while Unity is still constructing its queue record. */
static dfu_object *input_motion_event_clone_locked(const dfu_object *source)
{
    dfu_object *clone;

    if (!source || source->input_kind != DFU_INPUT_MOTION_EVENT)
        return NULL;
    clone = input_next_slot(input_motion_event_clone_slots,
                            DFU_INPUT_MOTION_EVENT_CLONE_SLOTS,
                            &input_motion_event_clone_position,
                            "android/view/MotionEvent",
                            DFU_INPUT_MOTION_EVENT);
    if (!clone)
        return NULL;
    clone->input_action = source->input_action;
    clone->input_keycode = source->input_keycode;
    clone->input_source = source->input_source;
    clone->input_device_id = source->input_device_id;
    clone->input_tool_type = source->input_tool_type;
    clone->input_meta_state = source->input_meta_state;
    clone->input_button_state = source->input_button_state;
    clone->input_repeat = source->input_repeat;
    clone->input_scancode = source->input_scancode;
    clone->input_event_flags = source->input_event_flags;
    clone->input_unicode = source->input_unicode;
    clone->input_action_button = source->input_action_button;
    clone->input_axis_id = source->input_axis_id;
    clone->input_range_source = source->input_range_source;
    clone->input_range_count = source->input_range_count;
    clone->input_event_time = source->input_event_time;
    clone->input_down_time = source->input_down_time;
    clone->input_event_sequence = source->input_event_sequence;
    memcpy(clone->input_axis, source->input_axis, sizeof(clone->input_axis));
    return clone;
}

static void copy_path(char *destination, size_t destination_size,
                      const char *source, const char *fallback)
{
    if (!source || !*source)
        source = fallback;
    snprintf(destination, destination_size, "%s", source ? source : "");
}

static char *path_copy(const char *which)
{
    char *result = NULL;
    pthread_mutex_lock(&path_lock);
    if (strcmp(which, "native") == 0)
        result = strdup(native_library_dir);
    else if (strcmp(which, "files") == 0)
        result = strdup(files_dir);
    else if (strcmp(which, "cache") == 0)
        result = strdup(cache_dir);
    else
        result = strdup(package_name);
    pthread_mutex_unlock(&path_lock);
    return result;
}

/* Android ClassLoader.findLibrary receives the bare native library name and
 * returns the absolute path to the corresponding lib*.so.  Unity's exact
 * clean-family startup asks for only "il2cpp" here.  Keep this adapter
 * identity- and file-scoped: do not turn an unknown library request into an
 * arbitrary path or claim a library that is not present in the configured
 * native-library directory. */
static int class_loader_find_library_path(const char *library_name,
                                          char *destination,
                                          size_t destination_size)
{
    char *directory;
    struct stat identity;
    int written;

    if (!library_name || strcmp(library_name, "il2cpp") != 0 ||
        !destination || destination_size == 0)
        return -1;
    directory = path_copy("native");
    if (!directory)
        return -1;
    written = snprintf(destination, destination_size, "%s/libil2cpp.so",
                       directory);
    free(directory);
    if (written < 0 || (size_t)written >= destination_size)
        return -1;
    if (stat(destination, &identity) != 0 || !S_ISREG(identity.st_mode)) {
        destination[0] = '\0';
        return -1;
    }
    return 0;
}

/* Unity's Android Addressables provider asks the Java AssetManager for files
 * such as assets/aa/settings.json.  The launcher has already materialized the
 * APK assets at files/DaggerfallUnity/assets; keep the Java-facing contract
 * here rather than teaching the guest about the Linux installation path. */
static int asset_root_copy(char *destination, size_t destination_size)
{
    const char *override = getenv("DFU_ASSET_ROOT");
    int written;

    if (!destination || destination_size == 0)
        return -1;
    if (override && *override) {
        written = snprintf(destination, destination_size, "%s", override);
        return written >= 0 && (size_t)written < destination_size ? 0 : -1;
    }
    pthread_mutex_lock(&path_lock);
    written = snprintf(destination, destination_size, "%s/DaggerfallUnity/assets",
                       files_dir);
    pthread_mutex_unlock(&path_lock);
    return written >= 0 && (size_t)written < destination_size ? 0 : -1;
}

static int asset_relative_copy(char *destination, size_t destination_size,
                               const char *requested)
{
    const char *cursor = requested;
    size_t written = 0;

    if (!destination || destination_size == 0 || !requested)
        return -1;
    while (*cursor == '/')
        ++cursor;
    if (strncmp(cursor, "assets/", 7) == 0)
        cursor += 7;
    while (*cursor) {
        const char *component;
        size_t length;
        while (*cursor == '/')
            ++cursor;
        if (!*cursor)
            break;
        component = cursor;
        while (*cursor && *cursor != '/')
            ++cursor;
        length = (size_t)(cursor - component);
        if (length == 1 && component[0] == '.')
            continue;
        if (length == 2 && component[0] == '.' && component[1] == '.')
            return -1;
        if (written != 0) {
            if (written + 1 >= destination_size)
                return -1;
            destination[written++] = '/';
        }
        if (length > destination_size - written - 1)
            return -1;
        memcpy(destination + written, component, length);
        written += length;
    }
    if (written == 0)
        return -1;
    destination[written] = '\0';
    return 0;
}

static int asset_stream_path_for_root(const char *root, const char *relative,
                                      char *destination,
                                      size_t destination_size,
                                      struct stat *status, int *is_directory)
{
    char canonical_root[PATH_MAX];
    char candidate[PATH_MAX];
    char canonical_file[PATH_MAX];
    size_t root_length;
    int written;

    if (!root || !*root || !relative || !*relative ||
        !realpath(root, canonical_root))
        return -1;
    written = snprintf(candidate, sizeof(candidate), "%s/%s", root, relative);
    if (written < 0 || (size_t)written >= sizeof(candidate) ||
        stat(candidate, status) != 0)
        return -1;
    if (!S_ISREG(status->st_mode)) {
        /* Android separates "this is not an asset file" from "this asset is
         * absent": a directory request is an I/O failure, not a miss. */
        if (is_directory && S_ISDIR(status->st_mode))
            *is_directory = 1;
        return -1;
    }
    if (!realpath(candidate, canonical_file))
        return -1;
    root_length = strlen(canonical_root);
    if (strncmp(canonical_file, canonical_root, root_length) != 0 ||
        (canonical_file[root_length] != '\0' &&
         canonical_file[root_length] != '/'))
        return -1;
    written = snprintf(destination, destination_size, "%s", canonical_file);
    return written >= 0 && (size_t)written < destination_size ? 0 : -1;
}

static int asset_stream_path(const char *requested, char *destination,
                             size_t destination_size, struct stat *status,
                             int *is_directory)
{
    char primary_root[PATH_MAX];
    char payload_root[PATH_MAX];
    char relative[PATH_MAX];
    const char *override = getenv("DFU_ASSET_ROOT");
    int written;

    if (is_directory)
        *is_directory = 0;
    if (asset_relative_copy(relative, sizeof(relative), requested) != 0)
        return -1;
    if (asset_root_copy(primary_root, sizeof(primary_root)) == 0 &&
        asset_stream_path_for_root(primary_root, relative, destination,
                                   destination_size, status,
                                   is_directory) == 0)
        return 0;

    /* The installed port keeps the APK's ordinary assets under the
     * persistent files directory, while Unity's assets/bin/Data payload is
     * deliberately kept in the loader-owned runtime tree.  Oceanhorn and
     * Gunbrick present those two physical locations as one APK asset root;
     * preserve that semantic with a read-only fallback.  An explicit test
     * root remains isolated and never falls through to the payload. */
    if (override && *override)
        return -1;
    pthread_mutex_lock(&path_lock);
    written = snprintf(payload_root, sizeof(payload_root), "%s/assets",
                       native_library_dir);
    pthread_mutex_unlock(&path_lock);
    if (written < 0 || (size_t)written >= sizeof(payload_root))
        return -1;
    return asset_stream_path_for_root(payload_root, relative, destination,
                                      destination_size, status, is_directory);
}

static void asset_contract_note(volatile unsigned *counter,
                                const char *state, const char *detail)
{
    char text[512];
    if (!counter || !state || !dfu_diag_is_active() ||
        __sync_fetch_and_add(counter, 1) != 0)
        return;
    (void)snprintf(text, sizeof(text), "state=%s %s", state,
                   detail ? detail : "");
    dfu_diag_emit("android-asset-contract", text);
}

static dfu_object *asset_stream_open(const char *requested)
{
    char path[PATH_MAX];
    struct stat status;
    char detail[384];
    int is_directory = 0;
    dfu_object *stream;

    /* The owner's proven path opens "pram-shadow-files" and immediately tests
     * the pending exception as java/io/IOException, then hands the stream to
     * java/util/Scanner. Our adapter has no Scanner.nextLine, so a stream that
     * actually opens returns NULL to strlen later. Treat this optional asset as
     * absent unconditionally: the exception is the contract, not an accident of
     * whether a stray file happens to exist. */
    if (requested && strcmp(requested, DFU_SHADOW_FILES_ASSET) == 0) {
        (void)snprintf(detail, sizeof(detail), "requested=%s exception=%s",
                       requested, DFU_IO_EXCEPTION_CLASS);
        asset_contract_note(&asset_open_diag_count, "MISS", detail);
        raise_shadow_files_missing_exception();
        return NULL;
    }

    if (asset_stream_path(requested, path, sizeof(path), &status,
                          &is_directory) != 0) {
        /* Android's AssetManager.open never returns a silent NULL: an absent
         * asset raises java/io/FileNotFoundException and a request that names a
         * directory raises java/io/IOException.  Unity's managed streaming
         * layer distinguishes those cases, and a NULL without a pending
         * exception made the failure look like a zero-length asset. */
        const char *exception_class = DFU_FILE_NOT_FOUND_EXCEPTION_CLASS;
        if (requested && strcmp(requested, DFU_SHADOW_FILES_ASSET) == 0)
            exception_class = DFU_IO_EXCEPTION_CLASS;
        else if (is_directory)
            exception_class = DFU_IO_EXCEPTION_CLASS;
        (void)snprintf(detail, sizeof(detail), "requested=%s exception=%s",
                       requested ? requested : "", exception_class);
        asset_contract_note(&asset_open_diag_count, "MISS", detail);
        /* The exact owner Unity 2022 libunity path calls AssetManager.open(
         * "pram-shadow-files") and immediately tests the pending exception
         * as java/io/IOException before touching Scanner.nextLine().  Android
         * throws for this absent optional asset; returning NULL without that
         * exception makes the native Scanner/String wrapper continue with a
         * NULL result and reach strlen(NULL).  Keep this correction scoped to
         * the owner request: every other miss reports the FileNotFoundException
         * the platform contract requires. */
        if (requested && strcmp(requested, DFU_SHADOW_FILES_ASSET) == 0)
            raise_shadow_files_missing_exception();
        else if (is_directory)
            (void)raise_adapter_exception(&io_exception_object,
                                          DFU_IO_EXCEPTION_CLASS);
        else
            (void)raise_adapter_exception(&file_not_found_exception_object,
                                          exception_class);
        return NULL;
    }
    stream = new_transient_instance("java/io/InputStream");
    if (!stream)
        return NULL;
    stream->text = strdup(path);
    stream->number = 0;
    stream->length = (int64_t)status.st_size;
    if (!stream->text) {
        discard_unpublished_object(stream);
        return NULL;
    }
    (void)snprintf(detail, sizeof(detail), "requested=%s size=%" PRId64,
                   requested ? requested : "", stream->length);
    asset_contract_note(&asset_open_diag_count, "OPEN", detail);
    return stream;
}

/* AssetManager.openFd/openNonAssetFd return an AssetFileDescriptor wrapping a
 * real file descriptor plus offset/length.  The only faithful implementations
 * are a genuine descriptor or an explicit failure: a stand-in that answers
 * getStartOffset()/getLength() but cannot produce a readable descriptor is
 * fake success, and this adapter's streaming path deliberately resolves assets
 * to ordinary files.  Resolve the request exactly as open() does (so a present
 * asset is still validated for containment and reported in the receipt), then
 * report the unsupported descriptor form as java/io/IOException - the class
 * Android raises when an asset "can not be opened as a file descriptor". */
static dfu_object *asset_descriptor_open(const char *requested)
{
    char path[PATH_MAX];
    struct stat status = { 0 };
    char detail[384];
    int is_directory = 0;
    int found;

    found = asset_stream_path(requested, path, sizeof(path), &status,
                              &is_directory) == 0;
    (void)snprintf(detail, sizeof(detail),
                   "requested=%s found=%d directory=%d size=%" PRId64
                   " form=descriptor",
                   requested ? requested : "", found, is_directory,
                   found ? (int64_t)status.st_size : (int64_t)-1);
    asset_contract_note(&asset_open_diag_count, "FD-UNSUPPORTED", detail);
    (void)raise_adapter_exception(&io_exception_object, DFU_IO_EXCEPTION_CLASS);
    return NULL;
}

static int32_t asset_stream_available(const dfu_object *stream)
{
    int64_t remaining;
    if (!stream || !object_has_class(stream, "java/io/InputStream") ||
        (stream->flags & DFU_INPUT_STREAM_CLOSED) || stream->number < 0 ||
        stream->number >= stream->length)
        return 0;
    remaining = stream->length - stream->number;
    return remaining > INT32_MAX ? INT32_MAX : (int32_t)remaining;
}

static int32_t asset_stream_read(void *receiver, const dfu_jvalue *arguments,
                                 const char *signature)
{
    dfu_object *stream = managed_object(receiver);
    dfu_object *array = NULL;
    FILE *file;
    int32_t offset = 0;
    int32_t requested_length = 0;
    int64_t remaining;
    size_t count;
    size_t bytes_read;
    char detail[160];

    if (!stream || !object_has_class(stream, "java/io/InputStream"))
        return -1;
    /* A closed stream is an I/O error, not end of input.  Reporting EOF let a
     * caller that closed early read a silently truncated asset. */
    if (stream->flags & DFU_INPUT_STREAM_CLOSED) {
        (void)raise_adapter_exception(&io_exception_object,
                                      DFU_IO_EXCEPTION_CLASS);
        return -1;
    }
    if (!stream->text || stream->number < 0) {
        /* A broken stream must report IOException, not a clean EOF. */
        (void)raise_adapter_exception(&io_exception_object,
                                      DFU_IO_EXCEPTION_CLASS);
        return -1;
    }
    if (signature && strcmp(signature, "()I") == 0) {
        if (stream->number >= stream->length)
            return -1;
        file = fopen(stream->text, "rb");
        if (!file || fseeko(file, (off_t)stream->number, SEEK_SET) != 0) {
            if (file)
                fclose(file);
            (void)raise_adapter_exception(&io_exception_object,
                                          DFU_IO_EXCEPTION_CLASS);
            return -1;
        }
        int value = fgetc(file);
        int failed = ferror(file);
        fclose(file);
        if (value == EOF) {
            /* A read error is not end of input; reporting EOF hid a damaged
             * asset as a normal end of stream. */
            if (failed)
                (void)raise_adapter_exception(&io_exception_object,
                                              DFU_IO_EXCEPTION_CLASS);
            return -1;
        }
        ++stream->number;
        return value;
    }
    if (!arguments || !signature ||
        (strcmp(signature, "([B)I") != 0 &&
         strcmp(signature, "([BII)I") != 0))
        return -1;
    array = managed_object(arguments[0].l);
    if (!array || array->kind != DFU_OBJECT_BYTE_ARRAY)
        return -1;
    if (strcmp(signature, "([BII)I") == 0) {
        offset = arguments[1].i;
        requested_length = arguments[2].i;
    } else {
        requested_length = array->array_length > INT32_MAX
                                ? INT32_MAX
                                : (int32_t)array->array_length;
    }
    /* InputStream.read(byte[],int,int) reports a bad window as an
     * IndexOutOfBoundsException; returning EOF hid a caller-side defect as a
     * clean end of asset. */
    if (offset < 0 || requested_length < 0 ||
        (size_t)offset > array->array_length ||
        (size_t)requested_length > array->array_length - (size_t)offset) {
        (void)raise_adapter_exception(&index_out_of_bounds_exception_object,
                                      DFU_INDEX_OUT_OF_BOUNDS_EXCEPTION_CLASS);
        return -1;
    }
    if (requested_length == 0)
        return 0;
    if (!array->array_data) {
        (void)raise_adapter_exception(&io_exception_object,
                                      DFU_IO_EXCEPTION_CLASS);
        return -1;
    }
    remaining = stream->length - stream->number;
    if (remaining <= 0)
        return -1;
    count = (size_t)requested_length;
    if ((int64_t)count > remaining)
        count = (size_t)remaining;
    file = fopen(stream->text, "rb");
    if (!file || fseeko(file, (off_t)stream->number, SEEK_SET) != 0) {
        if (file)
            fclose(file);
        (void)raise_adapter_exception(&io_exception_object,
                                      DFU_IO_EXCEPTION_CLASS);
        return -1;
    }
    bytes_read = fread(array->array_data + offset, 1, count, file);
    {
        int failed = ferror(file);
        fclose(file);
        if (failed) {
            /* ferror used to be indistinguishable from EOF, so a damaged
             * asset looked like a clean end of stream. */
            (void)raise_adapter_exception(&io_exception_object,
                                          DFU_IO_EXCEPTION_CLASS);
            return -1;
        }
    }
    if (bytes_read == 0)
        return -1;
    stream->number += (int64_t)bytes_read;
    (void)snprintf(detail, sizeof(detail), "bytes=%zu offset=%" PRId64,
                   bytes_read, stream->number);
    asset_contract_note(&asset_read_diag_count, "READ", detail);
    return bytes_read > INT32_MAX ? INT32_MAX : (int32_t)bytes_read;
}

static void *new_path_string(const char *which)
{
    char *path = path_copy(which);
    void *result = dfu_jni_new_string(path);
    free(path);
    return result;
}

/* Unsupported classes and descriptors are synthesized on demand so the
 * payload's optional-API probes keep their Android no-op semantics.  That is
 * deliberate (a fail-closed FindClass breaks Unity's Throwable conversion and
 * every optional AndroidJavaClass probe), but it must not be silent: count and
 * report the first few so reachability is a receipt, not a guess. */
static unsigned int j_synthesis_hits;

static void report_synthesized_lookup(const char *kind, const char *first,
                                      const char *second)
{
    unsigned int hits =
        __atomic_add_fetch(&j_synthesis_hits, 1u, __ATOMIC_RELAXED);
    if (hits <= 8 || (hits & 0x3ffu) == 0u) {
        char detail[256];
        (void)snprintf(detail, sizeof(detail), "%s %s%s%s hits=%u", kind,
                       first ? first : "?", second ? " " : "",
                       second ? second : "", hits);
        dfu_diag_emit("jni-synthesis", detail);
    }
}

static dfu_object *find_class(const char *name)
{
    DFU_TRACE_SCOPE(jni_lookup_timing, DFU_TRACE_JNI_LOOKUP);
    dfu_object *candidate = NULL;
#ifdef DFU_CHOREOGRAPHER_TEST_HOOKS
    __atomic_fetch_add(&choreo_test_find_class_calls, 1,
                       __ATOMIC_RELAXED);
#endif
    for (;;) {
        dfu_object *result = NULL;
        pthread_mutex_lock(&object_lock);
        for (dfu_object *object = objects; object; object = object->next) {
#ifdef DFU_CHOREOGRAPHER_TEST_HOOKS
            __atomic_fetch_add(&choreo_test_class_scan_steps, 1,
                               __ATOMIC_RELAXED);
#endif
            if (object->kind == DFU_OBJECT_CLASS &&
                strcmp(object->class_name, name) == 0) {
                result = object;
                break;
            }
        }
        if (result || candidate) {
            if (!result) {
                candidate->next = objects;
                objects = candidate;
                result = candidate;
            }
            pthread_mutex_unlock(&object_lock);
            if (candidate && candidate != result)
                discard_unpublished_object(candidate);
            return result;
        }
        pthread_mutex_unlock(&object_lock);
        candidate = new_object(DFU_OBJECT_CLASS, 1);
        if (!candidate)
            return NULL;
        candidate->class_name = strdup(name ? name : "?");
        if (!candidate->class_name) {
            discard_unpublished_object(candidate);
            return NULL;
        }
        report_synthesized_lookup("class", candidate->class_name, NULL);
        /* Recheck identity after construction: another caller may have won.
         * Allocations and candidate destruction remain outside object_lock. */
    }
}

void *dfu_jni_find_class(const char *class_name)
{
    (void)dfu_jni_init();
    return find_class(class_name ? class_name : "java/lang/Object");
}

void *dfu_jni_new_object(const char *class_name)
{
    (void)dfu_jni_init();
    return new_instance(class_name);
}

static size_t encode_utf8_codepoint(uint32_t codepoint, char *output)
{
    if (codepoint <= 0x7fu) {
        output[0] = (char)codepoint;
        return 1;
    }
    if (codepoint <= 0x7ffu) {
        output[0] = (char)(0xc0u | (codepoint >> 6));
        output[1] = (char)(0x80u | (codepoint & 0x3fu));
        return 2;
    }
    if (codepoint <= 0xffffu) {
        output[0] = (char)(0xe0u | (codepoint >> 12));
        output[1] = (char)(0x80u | ((codepoint >> 6) & 0x3fu));
        output[2] = (char)(0x80u | (codepoint & 0x3fu));
        return 3;
    }
    output[0] = (char)(0xf0u | (codepoint >> 18));
    output[1] = (char)(0x80u | ((codepoint >> 12) & 0x3fu));
    output[2] = (char)(0x80u | ((codepoint >> 6) & 0x3fu));
    output[3] = (char)(0x80u | (codepoint & 0x3fu));
    return 4;
}

static size_t encode_modified_utf8_unit(uint16_t unit, char *output)
{
    if (unit != 0 && unit <= 0x7fu) {
        output[0] = (char)unit;
        return 1;
    }
    if (unit <= 0x7ffu) {
        output[0] = (char)(0xc0u | (unit >> 6));
        output[1] = (char)(0x80u | (unit & 0x3fu));
        return 2;
    }
    output[0] = (char)(0xe0u | (unit >> 12));
    output[1] = (char)(0x80u | ((unit >> 6) & 0x3fu));
    output[2] = (char)(0x80u | (unit & 0x3fu));
    return 3;
}

static dfu_object *new_string_object_from_utf16(const uint16_t *characters,
                                                size_t length)
{
    dfu_object *object;
    uint16_t *owned_characters;
    char *text;
    char *modified_utf8;
    size_t capacity;
    size_t text_length = 0;
    size_t modified_utf8_length = 0;

    if (length > DFU_JNI_STRING_MAX_UTF16_UNITS ||
        (length != 0 && !characters) || length > (SIZE_MAX - 1u) / 3u)
        return NULL;
    capacity = length * 3u + 1u;
    owned_characters = calloc(length + 1u, sizeof(*owned_characters));
    text = malloc(capacity);
    modified_utf8 = malloc(capacity);
    if (!owned_characters || !text || !modified_utf8) {
        free(owned_characters);
        free(text);
        free(modified_utf8);
        return NULL;
    }
    if (length != 0)
        memcpy(owned_characters, characters,
               length * sizeof(*owned_characters));

    for (size_t index = 0; index < length; ++index) {
        uint32_t codepoint = owned_characters[index];
        if (codepoint >= 0xd800u && codepoint <= 0xdbffu &&
            index + 1u < length &&
            owned_characters[index + 1u] >= 0xdc00u &&
            owned_characters[index + 1u] <= 0xdfffu) {
            codepoint = 0x10000u +
                        ((codepoint - 0xd800u) << 10) +
                        (owned_characters[index + 1u] - 0xdc00u);
            ++index;
        }
        text_length += encode_utf8_codepoint(codepoint, text + text_length);
    }
    text[text_length] = '\0';
    for (size_t index = 0; index < length; ++index)
        modified_utf8_length += encode_modified_utf8_unit(
            owned_characters[index], modified_utf8 + modified_utf8_length);
    modified_utf8[modified_utf8_length] = '\0';

    object = new_object(DFU_OBJECT_STRING, 0);
    if (!object) {
        free(owned_characters);
        free(text);
        free(modified_utf8);
        return NULL;
    }
    object->text = text;
    object->text_length = text_length;
    object->utf16_chars = owned_characters;
    object->utf16_length = length;
    object->modified_utf8 = modified_utf8;
    object->modified_utf8_length = modified_utf8_length;
    object->has_utf16 = 1;
    return object;
}

static int decode_utf8_to_utf16(const unsigned char *input, size_t input_length,
                                uint16_t *output, size_t *output_length)
{
    size_t input_index = 0;
    size_t output_index = 0;

    while (input_index < input_length) {
        uint32_t codepoint;
        unsigned char first = input[input_index++];
        if (first <= 0x7fu) {
            codepoint = first;
        } else if (first >= 0xc2u && first <= 0xdfu &&
                   input_index < input_length &&
                   (input[input_index] & 0xc0u) == 0x80u) {
            codepoint = ((uint32_t)(first & 0x1fu) << 6) |
                        (input[input_index++] & 0x3fu);
        } else if (first >= 0xe0u && first <= 0xefu &&
                   input_index + 1u < input_length &&
                   (input[input_index] & 0xc0u) == 0x80u &&
                   (input[input_index + 1u] & 0xc0u) == 0x80u) {
            codepoint = ((uint32_t)(first & 0x0fu) << 12) |
                        ((uint32_t)(input[input_index] & 0x3fu) << 6) |
                        (input[input_index + 1u] & 0x3fu);
            input_index += 2u;
            if (codepoint < 0x800u)
                return 0;
        } else if (first >= 0xf0u && first <= 0xf4u &&
                   input_index + 2u < input_length &&
                   (input[input_index] & 0xc0u) == 0x80u &&
                   (input[input_index + 1u] & 0xc0u) == 0x80u &&
                   (input[input_index + 2u] & 0xc0u) == 0x80u) {
            codepoint = ((uint32_t)(first & 0x07u) << 18) |
                        ((uint32_t)(input[input_index] & 0x3fu) << 12) |
                        ((uint32_t)(input[input_index + 1u] & 0x3fu) << 6) |
                        (input[input_index + 2u] & 0x3fu);
            input_index += 3u;
            if (codepoint < 0x10000u || codepoint > 0x10ffffu)
                return 0;
        } else {
            return 0;
        }

        if (output_index >= DFU_JNI_STRING_MAX_UTF16_UNITS)
            return -1;
        if (codepoint <= 0xffffu) {
            output[output_index++] = (uint16_t)codepoint;
        } else {
            if (output_index + 1u >= DFU_JNI_STRING_MAX_UTF16_UNITS)
                return -1;
            codepoint -= 0x10000u;
            output[output_index++] = (uint16_t)(0xd800u + (codepoint >> 10));
            output[output_index++] = (uint16_t)(0xdc00u + (codepoint & 0x3ffu));
        }
    }
    *output_length = output_index;
    return 1;
}

static int decode_modified_utf8_to_utf16(const char *input,
                                         uint16_t **characters,
                                         size_t *length)
{
    size_t bytes;
    size_t input_index = 0;
    size_t output_index = 0;
    uint16_t *output;

    if (!input || !characters || !length)
        return 0;
    bytes = strnlen(input, (size_t)DFU_JNI_STRING_MAX_UTF16_UNITS * 3u + 1u);
    if (bytes > (size_t)DFU_JNI_STRING_MAX_UTF16_UNITS * 3u)
        return 0;
    output = calloc(bytes + 1u, sizeof(*output));
    if (!output)
        return 0;

    while (input_index < bytes) {
        unsigned char first = (unsigned char)input[input_index++];
        uint16_t unit;
        if (first >= 1u && first <= 0x7fu) {
            unit = first;
        } else if (first >= 0xc0u && first <= 0xdfu &&
                   input_index < bytes &&
                   ((unsigned char)input[input_index] & 0xc0u) == 0x80u) {
            uint32_t value = ((uint32_t)(first & 0x1fu) << 6) |
                             ((unsigned char)input[input_index++] & 0x3fu);
            if ((value == 0 && first != 0xc0u) ||
                (value != 0 && value < 0x80u))
                goto invalid;
            unit = (uint16_t)value;
        } else if (first >= 0xe0u && first <= 0xefu &&
                   input_index + 1u < bytes &&
                   ((unsigned char)input[input_index] & 0xc0u) == 0x80u &&
                   ((unsigned char)input[input_index + 1u] & 0xc0u) == 0x80u) {
            uint32_t value = ((uint32_t)(first & 0x0fu) << 12) |
                             ((uint32_t)((unsigned char)input[input_index] &
                                         0x3fu) << 6) |
                             ((unsigned char)input[input_index + 1u] & 0x3fu);
            input_index += 2u;
            if (value < 0x800u)
                goto invalid;
            unit = (uint16_t)value;
        } else if (first >= 0xf0u && first <= 0xf4u &&
                   input_index + 2u < bytes &&
                   ((unsigned char)input[input_index] & 0xc0u) == 0x80u &&
                   ((unsigned char)input[input_index + 1u] & 0xc0u) == 0x80u &&
                   ((unsigned char)input[input_index + 2u] & 0xc0u) == 0x80u) {
            uint32_t value = ((uint32_t)(first & 0x07u) << 18) |
                             ((uint32_t)((unsigned char)input[input_index] &
                                         0x3fu) << 12) |
                             ((uint32_t)((unsigned char)input[input_index + 1u] &
                                         0x3fu) << 6) |
                             ((unsigned char)input[input_index + 2u] & 0x3fu);
            input_index += 3u;
            if (value < 0x10000u || value > 0x10ffffu ||
                output_index + 1u >= DFU_JNI_STRING_MAX_UTF16_UNITS)
                goto invalid;
            value -= 0x10000u;
            output[output_index++] = (uint16_t)(0xd800u + (value >> 10));
            output[output_index++] =
                (uint16_t)(0xdc00u + (value & 0x3ffu));
            continue;
        } else {
            goto invalid;
        }
        if (output_index >= DFU_JNI_STRING_MAX_UTF16_UNITS)
            goto invalid;
        output[output_index++] = unit;
    }
    *characters = output;
    *length = output_index;
    return 1;

invalid:
    free(output);
    return 0;
}

void *dfu_jni_new_string(const char *text)
{
    size_t bytes;
    size_t units = 0;
    uint16_t *characters;
    int decoded;
    dfu_object *object;

    (void)dfu_jni_init();
    if (!text)
        text = "";
    bytes = strnlen(text, (size_t)DFU_JNI_STRING_MAX_UTF16_UNITS * 4u + 1u);
    if (bytes > (size_t)DFU_JNI_STRING_MAX_UTF16_UNITS * 4u)
        return NULL;
    characters = calloc(bytes + 1u, sizeof(*characters));
    if (!characters)
        return NULL;
    decoded = decode_utf8_to_utf16((const unsigned char *)text, bytes,
                                   characters, &units);
    if (decoded == 1) {
        object = new_string_object_from_utf16(characters, units);
        free(characters);
        return object;
    }
    free(characters);
    if (decoded < 0)
        return NULL;

    /* Preserve the pre-existing opaque-byte behavior for internal callers
     * that supply non-UTF-8 data; JNI NewStringUTF uses the strict decoder.
     * The bytes stay authoritative for GetStringUTFChars, but GetStringChars
     * must still return a pointer whenever GetStringUTFLength reports a length.
     * A one-unit-per-byte Latin-1 view keeps both widths equal instead of
     * handing the guest NULL with a non-zero length. */
    object = new_object(DFU_OBJECT_STRING, 0);
    if (!object)
        return NULL;
    object->text = strdup(text);
    if (!object->text) {
        dfu_jni_ref_delete_local(object);
        return NULL;
    }
    object->text_length = bytes;
    object->utf16_chars = calloc(bytes + 1u, sizeof(*object->utf16_chars));
    if (!object->utf16_chars) {
        dfu_jni_ref_delete_local(object);
        return NULL;
    }
    for (size_t index = 0; index < bytes; ++index)
        object->utf16_chars[index] = (uint16_t)(unsigned char)text[index];
    object->utf16_length = bytes;
    object->has_utf16 = 1;
    return object;
}

void *dfu_jni_new_direct_buffer(void *address, size_t capacity)
{
    dfu_object *object;
    (void)dfu_jni_init();
    if (!address || capacity == 0 || capacity > INT64_MAX)
        return NULL;
    object = new_object(DFU_OBJECT_DIRECT_BUFFER, 0);
    if (!object)
        return NULL;
    object->class_name = strdup("java/nio/ByteBuffer");
    object->direct_data = address;
    object->direct_capacity = capacity;
    if (!object->class_name) {
        discard_unpublished_object(object);
        return NULL;
    }
    return object;
}

void *dfu_jni_input_key_event_source(int action, int keycode, int scancode,
                                     int source, int device_id)
{
    dfu_object *object;
    int64_t now;

    (void)dfu_jni_init();
    if (keycode < 0 || keycode >= (int)(sizeof(input_key_down_time) /
                                        sizeof(input_key_down_time[0])))
        keycode = 0;
    now = input_monotonic_millis();
    pthread_mutex_lock(&input_object_lock);
    object = input_next_slot(input_key_event_slots,
                             DFU_INPUT_KEY_EVENT_SLOTS,
                             &input_key_event_position,
                             "android/view/KeyEvent", DFU_INPUT_KEY_EVENT);
    if (object) {
        if (action == 0 || input_key_down_time[keycode] == 0)
            input_key_down_time[keycode] = now;
        object->input_action = action;
        object->input_keycode = keycode;
        object->input_source = source;
        object->input_device_id = device_id;
        object->input_tool_type = 0;
        object->input_meta_state = 0;
        object->input_repeat = 0;
        object->input_scancode = scancode;
        object->input_event_flags = 0;
        object->input_unicode = 0;
        object->input_action_button = 0;
        object->input_event_time = now;
        object->input_down_time = input_key_down_time[keycode];
        object->input_event_sequence = ++input_event_sequence;
        if (action == 1)
            input_key_down_time[keycode] = 0;
    }
    pthread_mutex_unlock(&input_object_lock);
    return object;
}

void *dfu_jni_input_key_event(int action, int keycode, int scancode)
{
    return dfu_jni_input_key_event_source(action, keycode, scancode,
                                           0x01000611, 1);
}

void *dfu_jni_input_motion_event(float left_x, float left_y, float right_x,
                                 float right_y, float left_trigger,
                                 float right_trigger, float hat_x,
                                 float hat_y)
{
    dfu_object *object;
    int64_t now;

    (void)hat_x;
    (void)dfu_jni_init();
    now = input_monotonic_millis();
    pthread_mutex_lock(&input_object_lock);
    object = input_next_slot(input_motion_event_slots,
                             DFU_INPUT_MOTION_EVENT_SLOTS,
                             &input_motion_event_position,
                             "android/view/MotionEvent",
                             DFU_INPUT_MOTION_EVENT);
    if (object) {
        object->input_action = 2; /* MotionEvent.ACTION_MOVE */
        object->input_source = (int)DFU_INPUT_SOURCE_JOYSTICK;
        object->input_device_id = 1;
        object->input_tool_type = 0;
        object->input_meta_state = 0;
        object->input_button_state = 0;
        object->input_event_flags = 0;
        object->input_action_button = 0;
        object->input_event_time = now;
        object->input_down_time = now;
        object->input_event_sequence = ++input_event_sequence;
        memset(object->input_axis, 0, sizeof(object->input_axis));
        object->input_axis[0] = left_x;
        object->input_axis[1] = left_y;
        /* Unity 2022's Android joystick bridge enumerates MotionRange
         * objects and compresses the published Android codes into legacy
         * slots: AXIS_Z(11)->Axis3, AXIS_RZ(14)->Axis4, and
         * AXIS_HAT_X(15)->Axis5.  Keep AXIS_Z present as a zero-valued
         * range so the later codes retain those owner slot identities.
         * DFU's ProjectSettings bind camera horizontal/vertical to Axis4/5;
         * therefore the physical right stick belongs at RZ/HAT_X.  D-pad
         * horizontal/vertical remain separately delivered as key events and
         * must not overwrite the camera's HAT_X value here. */
        object->input_axis[11] = 0.0f;
        object->input_axis[14] = right_x;
        object->input_axis[15] = right_y;
        object->input_axis[16] = hat_y;
        object->input_axis[17] = left_trigger;
        object->input_axis[18] = right_trigger;
    }
    pthread_mutex_unlock(&input_object_lock);
    return object;
}

void *dfu_jni_input_pointer_event(int action, float x, float y,
                                  int button_state)
{
    dfu_object *object;
    int64_t now;

    (void)dfu_jni_init();
    now = input_monotonic_millis();
    pthread_mutex_lock(&input_object_lock);
    object = input_next_slot(input_motion_event_slots,
                             DFU_INPUT_MOTION_EVENT_SLOTS,
                             &input_motion_event_position,
                             "android/view/MotionEvent",
                             DFU_INPUT_MOTION_EVENT);
    if (object) {
        if (action == 0 || input_pointer_down_time == 0)
            input_pointer_down_time = now;
        object->input_action = action;
        object->input_source = (int)DFU_INPUT_SOURCE_MOUSE;
        object->input_device_id = 0;
        object->input_tool_type = 3; /* MotionEvent.TOOL_TYPE_MOUSE */
        object->input_meta_state = 0;
        object->input_button_state = button_state;
        object->input_event_flags = 0;
        object->input_action_button = action == 0 || action == 1 ? 1 : 0;
        object->input_event_time = now;
        object->input_down_time = input_pointer_down_time;
        object->input_event_sequence = ++input_event_sequence;
        memset(object->input_axis, 0, sizeof(object->input_axis));
        object->input_axis[0] = x;
        object->input_axis[1] = y;
        if (action == 1)
            input_pointer_down_time = 0;
    }
    pthread_mutex_unlock(&input_object_lock);
    return object;
}

void dfu_jni_set_input_enabled(int enabled)
{
    __atomic_store_n(&input_device_enabled, enabled != 0, __ATOMIC_RELEASE);
}

void dfu_jni_set_input_event_device_enabled(int enabled)
{
    __atomic_store_n(&input_event_device_enabled, enabled != 0,
                     __ATOMIC_RELEASE);
}

uint64_t dfu_jni_input_event_sequence(const void *event)
{
    dfu_object *value = managed_object((void *)event);

    if (!value || (value->input_kind != DFU_INPUT_MOTION_EVENT &&
                   value->input_kind != DFU_INPUT_KEY_EVENT))
        return 0;
    return value->input_event_sequence;
}

int64_t dfu_jni_input_event_time(const void *event)
{
    dfu_object *value = managed_object((void *)event);

    if (!value || (value->input_kind != DFU_INPUT_MOTION_EVENT &&
                   value->input_kind != DFU_INPUT_KEY_EVENT))
        return 0;
    return value->input_event_time;
}

int64_t dfu_jni_input_down_time(const void *event)
{
    dfu_object *value = managed_object((void *)event);

    if (!value || (value->input_kind != DFU_INPUT_MOTION_EVENT &&
                   value->input_kind != DFU_INPUT_KEY_EVENT))
        return 0;
    return value->input_down_time;
}

void dfu_jni_set_paths(const char *native_dir, const char *guest_files_dir,
                       const char *guest_cache_dir,
                       const char *guest_package_name)
{
    pthread_mutex_lock(&path_lock);
    copy_path(native_library_dir, sizeof(native_library_dir), native_dir, ".");
    copy_path(files_dir, sizeof(files_dir), guest_files_dir, "/tmp/dfu-files");
    copy_path(cache_dir, sizeof(cache_dir), guest_cache_dir, "/tmp/dfu-cache");
    copy_path(package_name, sizeof(package_name), guest_package_name,
              "com.dfworkshop.daggerfallunity");
    pthread_mutex_unlock(&path_lock);
    pthread_mutex_lock(&import_source_lock);
    import_source_path[0] = '\0';
    memset(&import_source_identity, 0, sizeof(import_source_identity));
    import_source_recorded = 0;
    import_source_cleanup_done = 0;
    pthread_mutex_unlock(&import_source_lock);
}

static dfu_object *find_method(dfu_object *owner, const char *name,
                               const char *signature)
{
    DFU_TRACE_SCOPE(jni_lookup_timing, DFU_TRACE_JNI_LOOKUP);
    dfu_object *candidate = NULL;
#ifdef DFU_CHOREOGRAPHER_TEST_HOOKS
    __atomic_fetch_add(&choreo_test_find_method_calls, 1,
                       __ATOMIC_RELAXED);
#endif
    for (;;) {
        dfu_object *result = NULL;
        pthread_mutex_lock(&object_lock);
        for (dfu_object *object = objects; object; object = object->next) {
#ifdef DFU_CHOREOGRAPHER_TEST_HOOKS
            __atomic_fetch_add(&choreo_test_method_scan_steps, 1,
                               __ATOMIC_RELAXED);
#endif
            if (object->kind == DFU_OBJECT_METHOD && object->owner == owner &&
                strcmp(object->name, name) == 0 &&
                strcmp(object->signature, signature) == 0) {
                result = object;
                break;
            }
        }
        if (result || candidate) {
            if (!result) {
                candidate->next = objects;
                objects = candidate;
                result = candidate;
            }
            pthread_mutex_unlock(&object_lock);
            if (candidate && candidate != result)
                discard_unpublished_object(candidate);
            return result;
        }
        pthread_mutex_unlock(&object_lock);
        candidate = new_object(DFU_OBJECT_METHOD, 1);
        if (!candidate)
            return NULL;
        candidate->owner = owner;
        candidate->name = strdup(name ? name : "?");
        candidate->signature = strdup(signature ? signature : "?");
        if (!candidate->name || !candidate->signature) {
            discard_unpublished_object(candidate);
            return NULL;
        }
        report_synthesized_lookup("method", candidate->name,
                                  candidate->signature);
    }
}

/* Class/name/signature/staticness identify one process-lifetime field. Keep
 * fields in a separate list so warm class/method scan costs do not grow. */
static dfu_object *fields;
static dfu_object *find_field(dfu_object *owner, const char *name,
                              const char *signature, int is_static)
{
    dfu_object *candidate = NULL;
    if (!owner || owner->kind != DFU_OBJECT_CLASS || !name || !*name ||
        !signature || !*signature)
        return NULL;
    for (;;) {
        dfu_object *result = NULL;
        pthread_mutex_lock(&object_lock);
        for (dfu_object *field = fields; field; field = field->next) {
            if (field->owner == owner && field->flags == (unsigned)is_static &&
                strcmp(field->name, name) == 0 &&
                strcmp(field->signature, signature) == 0) {
                result = field;
                break;
            }
        }
        if (result || candidate) {
            if (!result) {
                candidate->next = fields;
                fields = candidate;
                result = candidate;
            }
            pthread_mutex_unlock(&object_lock);
            if (candidate && candidate != result)
                discard_unpublished_object(candidate);
            return result;
        }
        pthread_mutex_unlock(&object_lock);
        candidate = new_object(DFU_OBJECT_FIELD, 1);
        if (!candidate)
            return NULL;
        candidate->owner = owner;
        candidate->flags = (unsigned)is_static;
        candidate->name = strdup(name);
        candidate->signature = strdup(signature);
        if (!candidate->name || !candidate->signature) {
            discard_unpublished_object(candidate);
            return NULL;
        }
    }
}

static void field_lookup_note(dfu_object *, const char *, const char *, int,
                               dfu_object *, uintptr_t);

static dfu_object *new_object_array_internal(size_t count, int permanent)
{
    dfu_object *array = new_object(DFU_OBJECT_OBJECT_ARRAY, permanent);
    if (!array)
        return NULL;
    array->class_name = strdup("[Ljava/lang/Object;");
    array->object_count = count;
    array->object_elements = count ? calloc(count, sizeof(*array->object_elements))
                                   : NULL;
    if (!array->class_name || (count && !array->object_elements)) {
        discard_unpublished_object(array);
        return NULL;
    }
    return array;
}

static dfu_object *new_int_array_internal(size_t count, int permanent)
{
    dfu_object *array = new_object(DFU_OBJECT_INT_ARRAY, permanent);
    if (!array)
        return NULL;
    array->class_name = strdup("[I");
    array->array_length = count;
    array->int_array = count ? calloc(count, sizeof(*array->int_array)) : NULL;
    if (!array->class_name || (count && !array->int_array)) {
        discard_unpublished_object(array);
        return NULL;
    }
    return array;
}

static dfu_object *input_device_ids_object(void)
{
    int enabled = __atomic_load_n(&input_device_enabled, __ATOMIC_ACQUIRE);
    int ready = 0;
    dfu_object *ids;

    if (enabled) {
        pthread_mutex_lock(&input_object_lock);
        ready = input_objects_ready_locked();
        pthread_mutex_unlock(&input_object_lock);
    }
    ids = new_int_array_internal(enabled && ready ? 2u : 0u, 0);
    if (ids && enabled && ready) {
        ids->int_array[0] = 0;
        ids->int_array[1] = 1;
    }
    return ids;
}

static int object_array_set(dfu_object *array, size_t index,
                            dfu_object *value)
{
    if (!array || array->kind != DFU_OBJECT_OBJECT_ARRAY ||
        index >= array->object_count)
        return -1;
    if (value)
        dfu_jni_ref_retain(value);
    dfu_jni_ref_release(array->object_elements[index]);
    array->object_elements[index] = value;
    return 0;
}

static unsigned proxy_interface_flags(const dfu_object *interfaces)
{
    unsigned flags = 0;
    if (!interfaces)
        return 0;
    if (interfaces->kind != DFU_OBJECT_OBJECT_ARRAY) {
        if (interfaces->class_name &&
            strcmp(interfaces->class_name, "android/os/Handler$Callback") == 0)
            flags |= DFU_PROXY_HANDLER_CALLBACK;
        else if (interfaces->class_name &&
                 strcmp(interfaces->class_name,
                        "android/view/Choreographer$FrameCallback") == 0)
            flags |= DFU_PROXY_FRAME_CALLBACK;
        else if (interfaces->class_name &&
                 strcmp(interfaces->class_name, "java/lang/Runnable") == 0)
            flags |= DFU_PROXY_RUNNABLE;
        return flags;
    }
    for (size_t index = 0; index < interfaces->object_count; ++index) {
        const dfu_object *entry = interfaces->object_elements[index];
        if (!entry || !entry->class_name)
            continue;
        if (strcmp(entry->class_name, "android/os/Handler$Callback") == 0)
            flags |= DFU_PROXY_HANDLER_CALLBACK;
        else if (strcmp(entry->class_name,
                        "android/view/Choreographer$FrameCallback") == 0)
            flags |= DFU_PROXY_FRAME_CALLBACK;
        else if (strcmp(entry->class_name, "java/lang/Runnable") == 0)
            flags |= DFU_PROXY_RUNNABLE;
    }
    return flags;
}

static dfu_object *new_boxed_integer(int32_t value)
{
    dfu_object *object = new_object(DFU_OBJECT_INSTANCE, 0);
    if (!object)
        return NULL;
    object->class_name = strdup("java/lang/Integer");
    object->number = value;
    if (!object->class_name) {
        discard_unpublished_object(object);
        return NULL;
    }
    return object;
}

static int invoke_reflection_proxy_one(dfu_object *proxy,
                                       const char *method_name,
                                       dfu_object *argument)
{
    typedef void *(*native_proxy_invoke_fn)(void *, void *, int64_t, void *,
                                            void *);
    native_proxy_invoke_fn invoke;
    dfu_object *arguments;
    dfu_object *method;
    dfu_object *reflection_class;
    int scope;

    if (!proxy || !(proxy->flags & DFU_PROXY_REFLECTION) ||
        proxy->number == 0 || !method_name)
        return -1;
    invoke = (native_proxy_invoke_fn)dfu_jni_find_native_by_name(
        "nativeProxyInvoke");
    if (!invoke)
        return -1;

    scope = dfu_jni_ref_scope_begin();
    if (scope < 0)
        return -1;
    arguments = new_object_array_internal(1, 0);
    method = dfu_jni_new_string(method_name);
    reflection_class = find_class("com/unity3d/player/ReflectionHelper");
    if (!arguments || !method || !reflection_class ||
        (argument && object_array_set(arguments, 0, argument) != 0)) {
        /* The frame pop owns the array and the method string.  Releasing them
         * again after the pop decremented freed storage and could free an
         * unrelated object that reused the address. */
        dfu_jni_ref_scope_end(scope);
        return -1;
    }
    (void)((native_proxy_invoke_fn)invoke)(
        dfu_jni_env(), reflection_class, proxy->number, method, arguments);
    dfu_jni_ref_scope_end(scope);
    return 0;
}

static void import_inbox_emit(const char *state, size_t candidate_count)
{
    char detail[192];
    const char *directory = getenv("DFU_IMPORT_DIR");
    (void)snprintf(detail, sizeof(detail),
                   "state=%s candidates=%zu directory=%s",
                   state ? state : "UNKNOWN", candidate_count,
                   directory && *directory ? directory : "unset");
    dfu_diag_emit("import-inbox", detail);
}

static int has_zip_suffix(const char *name)
{
    size_t length;
    if (!name)
        return 0;
    length = strlen(name);
    return length >= 4 && strcasecmp(name + length - 4, ".zip") == 0;
}

static size_t find_import_candidate(char *candidate, size_t candidate_size)
{
    const char *directory = getenv("DFU_IMPORT_DIR");
    DIR *stream;
    struct dirent *entry;
    size_t count = 0;

    if (candidate && candidate_size > 0)
        candidate[0] = '\0';
    if (!directory || !*directory || !candidate || candidate_size == 0)
        return 0;
    stream = opendir(directory);
    if (!stream)
        return 0;
    while ((entry = readdir(stream)) != NULL) {
        struct stat status;
        int written;
        if (!has_zip_suffix(entry->d_name) || entry->d_name[0] == '.')
            continue;
        written = snprintf(candidate, candidate_size, "%s/%s", directory,
                           entry->d_name);
        if (written < 0 || (size_t)written >= candidate_size ||
            lstat(candidate, &status) != 0 || !S_ISREG(status.st_mode))
            continue;
        ++count;
        if (count == 1)
            continue;
        if (count > 1)
            break;
    }
    closedir(stream);
    if (count != 1)
        candidate[0] = '\0';
    return count;
}

static void import_source_record(const char *candidate)
{
    struct stat identity;
    if (!candidate || lstat(candidate, &identity) != 0 ||
        !S_ISREG(identity.st_mode))
        return;
    pthread_mutex_lock(&import_source_lock);
    (void)snprintf(import_source_path, sizeof(import_source_path), "%s",
                   candidate);
    import_source_identity = identity;
    import_source_recorded = 1;
    import_source_cleanup_done = 0;
    pthread_mutex_unlock(&import_source_lock);
}

static void dispatch_native_file_picker(const char *name,
                                        const dfu_jvalue *arguments)
{
    dfu_object *proxy;
    char candidate[PATH_MAX > 1024 ? PATH_MAX : 1024];
    size_t candidate_count;

    if (!name || !arguments)
        return;
    if (strcmp(name, "RequestPermission") == 0) {
        dfu_object *permission = new_boxed_integer(1);
        proxy = managed_object(arguments[1].l);
        if (invoke_reflection_proxy_one(proxy, "OnPermissionResult",
                                        permission) != 0)
            dfu_diag_emit("import-picker-callback",
                          "method=OnPermissionResult state=UNAVAILABLE");
        /* The handle still owns its local-frame node; releasing the registry
         * reference alone left that node pointing at freed storage, which the
         * frame pop then released a second time. */
        dfu_jni_ref_delete_local(permission);
        return;
    }
    if (strcmp(name, "PickFiles") != 0)
        return;
    proxy = managed_object(arguments[1].l);
    candidate_count = find_import_candidate(candidate, sizeof(candidate));
    if (candidate_count == 1) {
        dfu_object *path = dfu_jni_new_string(candidate);
        int callback_result = path
                                  ? invoke_reflection_proxy_one(
                                        proxy, "OnFilePicked", path)
                                  : -1;
        dfu_jni_ref_delete_local(path);
        if (callback_result == 0) {
            import_source_record(candidate);
            import_inbox_emit("ONE_CANDIDATE_DELIVERED", candidate_count);
            return;
        }
        import_inbox_emit("CALLBACK_UNAVAILABLE", candidate_count);
        return;
    }
    if (candidate_count > 1)
        import_inbox_emit("AMBIGUOUS", candidate_count);
    else
        import_inbox_emit("USER_DATA_REQUIRED", candidate_count);
    (void)invoke_reflection_proxy_one(proxy, "OnFilePicked", NULL);
}

int dfu_jni_import_cleanup_source(void)
{
    char source_path[PATH_MAX];
    char source_real[PATH_MAX];
    char import_directory[PATH_MAX];
    struct stat expected;
    struct stat current;
    const char *directory;
    char *slash;

    pthread_mutex_lock(&import_source_lock);
    if (!import_source_recorded || import_source_cleanup_done) {
        pthread_mutex_unlock(&import_source_lock);
        return 1;
    }
    (void)snprintf(source_path, sizeof(source_path), "%s", import_source_path);
    expected = import_source_identity;
    pthread_mutex_unlock(&import_source_lock);

    if (lstat(source_path, &current) != 0 || !S_ISREG(current.st_mode) ||
        current.st_dev != expected.st_dev || current.st_ino != expected.st_ino ||
        current.st_size != expected.st_size ||
        current.st_mtime != expected.st_mtime ||
        current.st_ctime != expected.st_ctime) {
        dfu_diag_emit("import-inbox-cleanup",
                      "state=SKIPPED source-changed-or-missing");
        return -1;
    }

    directory = getenv("DFU_IMPORT_DIR");
    if (!directory || !*directory ||
        !realpath(directory, import_directory) ||
        !realpath(source_path, source_real)) {
        dfu_diag_emit("import-inbox-cleanup",
                      "state=SKIPPED import-directory-unavailable");
        return -1;
    }
    slash = strrchr(source_real, '/');
    if (!slash || slash == source_real) {
        dfu_diag_emit("import-inbox-cleanup",
                      "state=SKIPPED source-parent-unavailable");
        return -1;
    }
    *slash = '\0';
    if (strcmp(source_real, import_directory) != 0) {
        dfu_diag_emit("import-inbox-cleanup",
                      "state=SKIPPED source-outside-inbox");
        return -1;
    }

    if (unlink(source_path) != 0) {
        dfu_diag_emit("import-inbox-cleanup",
                      "state=FAILED unlink-source");
        return -1;
    }
    pthread_mutex_lock(&import_source_lock);
    import_source_cleanup_done = 1;
    import_source_recorded = 0;
    pthread_mutex_unlock(&import_source_lock);
    dfu_diag_emit("import-inbox-cleanup",
                  "state=SUCCESS exact-source-after-managed-validation");
    return 0;
}

static int choreographer_objects_ready(void)
{
    if (atomic_load_explicit(&choreo_objects_initialized, memory_order_acquire))
        return 1;
    dfu_object *parts[6] = {
        new_instance("android/os/Looper"),
        new_instance("android/view/Choreographer"),
        new_instance("android/os/Message"),
        new_instance("java/lang/Long"),
        new_object_array_internal(1, 1), new_object_array_internal(1, 1)
    };
    int complete = 1;
    for (unsigned i = 0; i < 6; ++i) if (!parts[i]) complete = 0;
    if (complete) {
        (void)object_array_set(parts[4], 0, parts[3]);
        (void)object_array_set(parts[5], 0, parts[2]);
        pthread_mutex_lock(&choreo_initialization_lock);
        if (!atomic_load_explicit(&choreo_objects_initialized, memory_order_relaxed)) {
            choreo_looper = parts[0]; choreo_choreographer = parts[1];
            choreo_message = parts[2]; choreo_frame_box = parts[3];
            choreo_frame_args = parts[4]; choreo_message_args = parts[5];
            atomic_store_explicit(&choreo_objects_initialized, 1, memory_order_release);
            pthread_mutex_unlock(&choreo_initialization_lock);
            choreographer_note("Looper", &choreo_looper_count);
            return 1;
        }
        pthread_mutex_unlock(&choreo_initialization_lock);
    }
    /* No partial set is visible. Dispose arrays before their private elements. */
    for (int i = 5; i >= 0; --i) discard_unpublished_object(parts[i]);
    return complete;
}

static int64_t monotonic_nanos(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return 0;
    return (int64_t)now.tv_sec * INT64_C(1000000000) + now.tv_nsec;
}

/* These are adapter-owned permanent class/method handles.  The compatibility
 * layer's FindClass/GetMethodID results live for the process, matching the
 * Android contract needed by this process-lifetime Unity ClassLoader.  Keep
 * the cache separate from the callback proxy: a proxy may be replaced, while
 * the two callback contracts and their method IDs remain stable. */
static int choreographer_callback_methods_ready(void)
{
    if (atomic_load_explicit(&choreo_callback_methods_initialized, memory_order_acquire))
        return 1;
    dfu_object *handler = find_class("android/os/Handler$Callback");
    dfu_object *handler_method = handler ? find_method(handler, "handleMessage",
                                      "(Landroid/os/Message;)Z") : NULL;
    dfu_object *frame = find_class("android/view/Choreographer$FrameCallback");
    dfu_object *frame_method = frame ? find_method(frame, "doFrame", "(J)V") : NULL;
    if (!handler || !handler_method || !frame || !frame_method) return 0;
    pthread_mutex_lock(&choreo_initialization_lock);
    if (!atomic_load_explicit(&choreo_callback_methods_initialized, memory_order_relaxed)) {
        choreo_handler_class_cache = handler;
        choreo_handler_method_cache = handler_method;
        choreo_frame_class_cache = frame;
        choreo_frame_method_cache = frame_method;
        atomic_store_explicit(&choreo_callback_methods_initialized, 1, memory_order_release);
    }
    pthread_mutex_unlock(&choreo_initialization_lock);
    return 1;
}

static int choreographer_callback_method(
    const char *interface_name, const char *method_name,
    const char *signature, dfu_object **interface_class, dfu_object **method)
{
    if (!interface_class || !method ||
        !choreographer_callback_methods_ready())
        goto miss;
    if (strcmp(interface_name, "android/os/Handler$Callback") == 0 &&
        strcmp(method_name, "handleMessage") == 0 &&
        strcmp(signature, "(Landroid/os/Message;)Z") == 0) {
        *interface_class = choreo_handler_class_cache;
        *method = choreo_handler_method_cache;
    } else if (strcmp(interface_name,
                      "android/view/Choreographer$FrameCallback") == 0 &&
               strcmp(method_name, "doFrame") == 0 &&
               strcmp(signature, "(J)V") == 0) {
        *interface_class = choreo_frame_class_cache;
        *method = choreo_frame_method_cache;
    } else {
        goto miss;
    }
#ifdef DFU_CHOREOGRAPHER_TEST_HOOKS
    __atomic_fetch_add(&choreo_test_cache_hits, 1, __ATOMIC_RELAXED);
#endif
    return 0;

miss:
#ifdef DFU_CHOREOGRAPHER_TEST_HOOKS
    __atomic_fetch_add(&choreo_test_cache_misses, 1, __ATOMIC_RELAXED);
#endif
    return -1;
}

static dfu_object *choreographer_proxy_acquire(void)
{
    dfu_object *proxy;
    pthread_mutex_lock(&choreo_lock);
    proxy = choreo_proxy;
    pthread_mutex_unlock(&choreo_lock);
    return proxy;
}

static void choreographer_invoke(const char *interface_name,
                                 const char *method_name,
                                 const char *signature, dfu_object *arguments)
{
    DFU_TRACE_SCOPE(choreo_callback_timing, DFU_TRACE_CHOREO_CALLBACK);
    typedef void *(*invoke_fn)(void *, void *, int64_t, void *, void *, void *);
    dfu_object *proxy = choreographer_proxy_acquire();
    void *invoke = dfu_jni_find_native_by_name("invoke");
#ifdef DFU_CHOREOGRAPHER_TEST_HOOKS
    __atomic_fetch_add(&choreo_test_invoke_calls, 1, __ATOMIC_RELAXED);
#endif
    if (!proxy || !invoke || !(proxy->flags & DFU_PROXY_FRAME_CALLBACK))
        return;
    dfu_object *interface_class = NULL;
    dfu_object *method = NULL;
    if (choreographer_callback_method(interface_name, method_name, signature,
                                      &interface_class, &method) != 0)
        return;
    /* This is a native JNI entry boundary, just like the audio/reflection
     * callbacks. Retain globals, but release callback-created locals on return. */
    int scope = dfu_jni_ref_scope_begin();
    if (scope < 0)
        return;
    (void)((invoke_fn)invoke)(dfu_jni_env(), interface_class, proxy->number,
                              interface_class, method, arguments);
    dfu_jni_ref_scope_end(scope);
}

static void choreographer_deliver_message(void)
{
    dfu_object *message = choreo_message;
    if (!message)
        return;
    choreographer_note("handleMessage", &choreo_handle_message_count);
    choreographer_invoke("android/os/Handler$Callback", "handleMessage",
                         "(Landroid/os/Message;)Z", choreo_message_args);
}

static void choreographer_deliver_frame(int64_t frame_time)
{
    if (!choreo_frame_box)
        return;
#ifdef DFU_CHOREOGRAPHER_TEST_HOOKS
    __atomic_fetch_add(&choreo_test_frame_callbacks, 1, __ATOMIC_RELAXED);
#endif
#ifdef DFU_CHOREOGRAPHER_TEST_HOOKS
    pthread_mutex_lock(&choreo_lock);
    choreo_test_last_frame_time = frame_time;
    pthread_mutex_unlock(&choreo_lock);
#endif
    choreographer_note("doFrame", &choreo_do_frame_count);
    choreo_frame_box->number = frame_time;
    choreographer_invoke("android/view/Choreographer$FrameCallback", "doFrame",
                         "(J)V", choreo_frame_args);
}

static void *choreographer_thread_main(void *opaque)
{
    (void)opaque;
    dfu_jni_il2cpp_domain_get_fn domain_get;
    dfu_jni_il2cpp_thread_attach_fn thread_attach;
    const int64_t default_period = INT64_C(16666667);
    int64_t period = default_period;
    int frame_active = 0;
    int64_t next = 0;

    (void)pthread_setname_np(pthread_self(), "DFUChoreo");

    if (!choreographer_condition_ready())
        return NULL;

#ifdef DFU_CHOREOGRAPHER_TEST_HOOKS
    pthread_mutex_lock(&choreo_lock);
    if (choreo_test_period_ns > 0)
        period = choreo_test_period_ns;
    pthread_mutex_unlock(&choreo_lock);
#endif

    pthread_mutex_lock(&choreo_lock);
    domain_get = choreo_domain_get;
    thread_attach = choreo_thread_attach;
    pthread_mutex_unlock(&choreo_lock);
    if (domain_get && thread_attach) {
        void *domain = domain_get();
        if (!domain || !thread_attach(domain)) {
            /* An unattached host worker cannot safely enter IL2CPP. Keep its
             * join ownership until external shutdown; no callbacks admitted. */
            dfu_diag_emit("choreographer", "state=thread-attach-failed");
            return NULL;
        }
        choreographer_note("il2cpp_thread_attach",
                           &choreo_il2cpp_attach_count);
    }

    pthread_mutex_lock(&choreo_lock);
    // Android may register a frame callback before, or without, sending a
    // Handler message. Waiting only for a message left the worker asleep with
    // postFrameCallback counted and doFrame never delivered.
    while (!choreo_thread_stop && !choreo_message_pending && !choreo_proxy)
        (void)choreographer_condition_wait_locked();
    if (!choreo_thread_stop)
        choreo_message_pending = 0;
    int stopped = choreo_thread_stop;
    pthread_mutex_unlock(&choreo_lock);
    if (stopped)
        return NULL;
    choreographer_deliver_message();

    pthread_mutex_lock(&choreo_lock);
    next = monotonic_nanos() + period;
    for (;;) {
        int64_t now;

        while (!choreo_thread_stop) {
#ifdef DFU_CHOREOGRAPHER_TEST_HOOKS
            __atomic_fetch_add(&choreo_test_immediate_iterations, 1,
                               __ATOMIC_RELAXED);
#endif
            if (choreo_message_pending) {
                choreo_message_pending = 0;
                pthread_mutex_unlock(&choreo_lock);
                choreographer_deliver_message();
                pthread_mutex_lock(&choreo_lock);
                continue;
            }

            if (!choreo_proxy) {
                frame_active = 0;
                (void)choreographer_condition_wait_locked();
                continue;
            }

            now = monotonic_nanos();
            if (now <= 0) {
                (void)choreographer_condition_wait_locked();
                continue;
            }
            if (!frame_active) {
                next = now + period;
                frame_active = 1;
            }
            if (now >= next)
                break;

            struct timespec deadline;
            if (monotonic_deadline_timespec(next, &deadline) != 0) {
                (void)choreographer_condition_wait_locked();
                continue;
            }
            int wait_result = choreographer_condition_timedwait_locked(
                &deadline);
            if (wait_result != 0 && wait_result != ETIMEDOUT)
                (void)choreographer_condition_wait_locked();
        }

        if (choreo_thread_stop)
            break;

        if (choreo_message_pending)
            continue;

        now = monotonic_nanos();
        if (now <= 0 || now < next)
            continue;
        int64_t frame_time = next;
        next += period;
        if (next < now)
            next = now + period;
        pthread_mutex_unlock(&choreo_lock);
        choreographer_deliver_frame(frame_time);
        pthread_mutex_lock(&choreo_lock);
    }
    pthread_mutex_unlock(&choreo_lock);
    return NULL;
}

static void choreographer_capture_proxy(dfu_object *proxy)
{
    if (!proxy || !(proxy->flags & DFU_PROXY_FRAME_CALLBACK) ||
        !choreographer_condition_ready())
        return;
    pthread_mutex_lock(&choreo_lock);
    choreo_proxy = proxy;
#ifdef DFU_CHOREOGRAPHER_TEST_HOOKS
    __atomic_fetch_add(&choreo_test_proxy_replacements, 1,
                       __ATOMIC_RELAXED);
#endif
    if (choreo_thread_started)
        choreographer_condition_signal_locked();
    pthread_mutex_unlock(&choreo_lock);
}

static void choreographer_start_thread(void)
{
    if (!choreographer_condition_ready() || !choreographer_objects_ready())
        return;
    pthread_mutex_lock(&choreo_lock);
    if (choreo_thread_started) {
        pthread_mutex_unlock(&choreo_lock);
        return;
    }
    pthread_mutex_unlock(&choreo_lock);
    pthread_mutex_lock(&choreo_lifecycle_lock);
    pthread_mutex_lock(&choreo_lock);
    if (!choreo_thread_started) {
        choreographer_note("HandlerThread.start", &choreo_handler_thread_start_count);
        choreo_thread_stop = 0;
        choreo_message_pending = 0;
        int result = pthread_create(&choreo_thread, NULL,
                                    choreographer_thread_main, NULL);
        if (result == 0)
            choreo_thread_started = 1;
    }
    pthread_mutex_unlock(&choreo_lock);
    pthread_mutex_unlock(&choreo_lifecycle_lock);
}

static void choreographer_queue_message(int what)
{
    if (!choreographer_condition_ready())
        return;
    if (!choreographer_objects_ready()) return;
    pthread_mutex_lock(&choreo_lock);
    if (choreo_message)
        choreo_message->number = what;
    choreo_message_pending = 1;
    choreographer_note("Message.sendToTarget", &choreo_message_send_count);
    choreographer_condition_signal_locked();
    pthread_mutex_unlock(&choreo_lock);
}

static void choreographer_post_frame(dfu_object *proxy)
{
    if (!choreographer_objects_ready()) return;
    choreographer_note("postFrameCallback", &choreo_post_frame_count);
#ifdef DFU_CHOREOGRAPHER_TEST_HOOKS
    __atomic_fetch_add(&choreo_test_callback_registrations, 1,
                       __ATOMIC_RELAXED);
#endif
    choreographer_capture_proxy(proxy);
}

void dfu_jni_set_il2cpp_thread_hooks(
    dfu_jni_il2cpp_domain_get_fn domain_get,
    dfu_jni_il2cpp_thread_attach_fn thread_attach)
{
    pthread_mutex_lock(&choreo_lock);
    choreo_domain_get = domain_get;
    choreo_thread_attach = thread_attach;
    pthread_mutex_unlock(&choreo_lock);
}

void dfu_jni_choreographer_shutdown(void)
{
    pthread_t thread;
    if (!choreographer_condition_ready())
        return;
    pthread_mutex_lock(&choreo_lock);
    if (choreo_thread_started && pthread_equal(choreo_thread, pthread_self())) {
        /* Reentrant callback stop is a request, never a completed join. Keep
         * started/stop/proxy intact until an external owner joins this worker. */
        choreo_thread_stop = 1;
        choreographer_condition_signal_locked();
        pthread_mutex_unlock(&choreo_lock);
        return;
    }
    pthread_mutex_unlock(&choreo_lock);
    pthread_mutex_lock(&choreo_lifecycle_lock);
    pthread_mutex_lock(&choreo_lock);
    if (!choreo_thread_started) {
        pthread_mutex_unlock(&choreo_lock);
        choreographer_emit_summary();
        pthread_mutex_unlock(&choreo_lifecycle_lock);
        return;
    }
    choreo_thread_stop = 1;
    choreographer_condition_signal_locked();
    thread = choreo_thread;
    pthread_mutex_unlock(&choreo_lock);
    /* Bounded join: the worker enters guest doFrame every ~16 ms, and a guest
     * frame waiting on the render thread that has already stopped must not
     * wedge shutdown while the process still owns DRM/EGL.  The proven
     * teardown policy after guest entry is _exit(), so a timed-out worker is
     * abandoned rather than waited on indefinitely. */
    int result;
#if defined(DFU_CHOREOGRAPHER_TEST_HOOKS)
    /* The host harness deliberately pauses a callback to prove the join waits
     * for it; the production bound would turn that into a timeout. */
    result = pthread_join(thread, NULL);
#elif defined(__GLIBC__)
    struct timespec join_deadline;
    if (clock_gettime(CLOCK_REALTIME, &join_deadline) == 0) {
        join_deadline.tv_sec += 2;
        result = pthread_timedjoin_np(thread, NULL, &join_deadline);
    } else {
        result = pthread_join(thread, NULL);
    }
#else
    result = pthread_join(thread, NULL);
#endif
    if (result == 0) {
        pthread_mutex_lock(&choreo_lock);
        choreo_thread_started = 0;
        choreo_thread_stop = 0;
        choreo_message_pending = 0;
        choreo_proxy = NULL;
        pthread_mutex_unlock(&choreo_lock);
        choreographer_emit_summary();
    } else if (result == ETIMEDOUT) {
        /* Guest code is still executing on the worker; do not unmap or
         * destroy anything it can touch.  Report the abandoned join. */
        dfu_diag_emit("choreographer", "state=thread-join-timeout");
    } else {
        /* A failed join is not evidence of worker retirement. Retain stop and
         * ownership, allowing an external retry instead of unsafe restart. */
        dfu_diag_emit("choreographer", "state=thread-join-failed");
    }
    pthread_mutex_unlock(&choreo_lifecycle_lock);
}

#ifdef DFU_CHOREOGRAPHER_TEST_HOOKS
void dfu_jni_choreographer_test_reset_receipt(void)
{
    if (!choreographer_condition_ready())
        return;
    pthread_mutex_lock(&choreo_lock);
    choreo_test_frame_callbacks = 0;
    choreo_test_invoke_calls = 0;
    choreo_test_find_class_calls = 0;
    choreo_test_find_method_calls = 0;
    choreo_test_class_scan_steps = 0;
    choreo_test_method_scan_steps = 0;
    choreo_test_callback_registrations = 0;
    choreo_test_proxy_replacements = 0;
    choreo_test_wait_count = 0;
    choreo_test_timed_wait_count = 0;
    choreo_test_timeout_count = 0;
    choreo_test_signal_count = 0;
    choreo_test_immediate_iterations = 0;
    choreo_test_cache_hits = 0;
    choreo_test_cache_misses = 0;
    choreo_test_last_frame_time = 0;
    pthread_mutex_unlock(&choreo_lock);
}

int dfu_jni_choreographer_test_set_period_ns(int64_t period_ns)
{
    if (!choreographer_condition_ready() || period_ns <= 0)
        return -1;
    pthread_mutex_lock(&choreo_lock);
    if (choreo_thread_started) {
        pthread_mutex_unlock(&choreo_lock);
        return -1;
    }
    choreo_test_period_ns = period_ns;
    pthread_mutex_unlock(&choreo_lock);
    return 0;
}

void dfu_jni_choreographer_test_get_receipt(
    dfu_jni_choreographer_test_receipt *receipt)
{
    if (!receipt)
        return;
    memset(receipt, 0, sizeof(*receipt));
    if (!choreographer_condition_ready())
        return;
    receipt->frame_callbacks =
        __atomic_load_n(&choreo_test_frame_callbacks, __ATOMIC_RELAXED);
    receipt->invoke_calls =
        __atomic_load_n(&choreo_test_invoke_calls, __ATOMIC_RELAXED);
    receipt->find_class_calls =
        __atomic_load_n(&choreo_test_find_class_calls, __ATOMIC_RELAXED);
    receipt->find_method_calls =
        __atomic_load_n(&choreo_test_find_method_calls, __ATOMIC_RELAXED);
    receipt->class_scan_steps =
        __atomic_load_n(&choreo_test_class_scan_steps, __ATOMIC_RELAXED);
    receipt->method_scan_steps =
        __atomic_load_n(&choreo_test_method_scan_steps, __ATOMIC_RELAXED);
    receipt->callback_registrations =
        __atomic_load_n(&choreo_test_callback_registrations, __ATOMIC_RELAXED);
    receipt->proxy_replacements =
        __atomic_load_n(&choreo_test_proxy_replacements, __ATOMIC_RELAXED);
    receipt->wait_count =
        __atomic_load_n(&choreo_test_wait_count, __ATOMIC_RELAXED);
    receipt->timed_wait_count =
        __atomic_load_n(&choreo_test_timed_wait_count, __ATOMIC_RELAXED);
    receipt->timeout_count =
        __atomic_load_n(&choreo_test_timeout_count, __ATOMIC_RELAXED);
    receipt->signal_count =
        __atomic_load_n(&choreo_test_signal_count, __ATOMIC_RELAXED);
    receipt->immediate_iterations =
        __atomic_load_n(&choreo_test_immediate_iterations, __ATOMIC_RELAXED);
    receipt->cache_hits =
        __atomic_load_n(&choreo_test_cache_hits, __ATOMIC_RELAXED);
    receipt->cache_misses =
        __atomic_load_n(&choreo_test_cache_misses, __ATOMIC_RELAXED);
}

uint64_t dfu_jni_choreographer_test_wait_count(void)
{
    uint64_t result;
    if (!choreographer_condition_ready())
        return 0;
    pthread_mutex_lock(&choreo_lock);
    result = choreo_test_wait_count;
    pthread_mutex_unlock(&choreo_lock);
    return result;
}

uint64_t dfu_jni_choreographer_test_timed_wait_count(void)
{
    uint64_t result;
    if (!choreographer_condition_ready())
        return 0;
    pthread_mutex_lock(&choreo_lock);
    result = choreo_test_timed_wait_count;
    pthread_mutex_unlock(&choreo_lock);
    return result;
}

uint64_t dfu_jni_choreographer_test_timeout_count(void)
{
    uint64_t result;
    if (!choreographer_condition_ready())
        return 0;
    pthread_mutex_lock(&choreo_lock);
    result = choreo_test_timeout_count;
    pthread_mutex_unlock(&choreo_lock);
    return result;
}

uint64_t dfu_jni_choreographer_test_signal_count(void)
{
    uint64_t result;
    if (!choreographer_condition_ready())
        return 0;
    pthread_mutex_lock(&choreo_lock);
    result = choreo_test_signal_count;
    pthread_mutex_unlock(&choreo_lock);
    return result;
}

int64_t dfu_jni_choreographer_test_last_frame_time(void)
{
    int64_t result;
    if (!choreographer_condition_ready())
        return 0;
    pthread_mutex_lock(&choreo_lock);
    result = choreo_test_last_frame_time;
    pthread_mutex_unlock(&choreo_lock);
    return result;
}

void dfu_jni_choreographer_test_signal_spurious(void)
{
    if (!choreographer_condition_ready())
        return;
    pthread_mutex_lock(&choreo_lock);
    if (choreo_thread_started)
        choreographer_condition_signal_locked();
    pthread_mutex_unlock(&choreo_lock);
}
#endif

static int32_t j_get_version(void *env)
{
    (void)env;
    return DFU_JNI_VERSION;
}

static void *j_find_class(void *env, const char *name)
{
    (void)env;
    jni_diag_lookup("FindClass", name, NULL, NULL);
    return find_class(name ? name : "?");
}

static void *j_get_method_id(void *env, void *clazz, const char *name,
                             const char *signature)
{
    dfu_object *owner;
    (void)env;
    owner = managed_object(clazz);
    jni_diag_lookup("GetMethodID", owner ? owner->class_name : NULL, name,
                    signature);
    if (!owner || !name || !signature)
        return NULL;
    return find_method(owner, name, signature);
}

static void *j_new_string(void *env, const uint16_t *characters,
                          int32_t length)
{
    (void)env;
    dfu_diag_set_last_operation("JNI.NewString");
    if (length < 0 ||
        (uint32_t)length > DFU_JNI_STRING_MAX_UTF16_UNITS ||
        (length > 0 && !characters))
        return NULL;
    return new_string_object_from_utf16(characters, (size_t)length);
}

static int32_t j_get_string_length(void *env, void *string)
{
    dfu_object *object = managed_object(string);
    (void)env;
    if (!object || object->kind != DFU_OBJECT_STRING || !object->has_utf16 ||
        object->utf16_length > INT32_MAX)
        return 0;
    return (int32_t)object->utf16_length;
}

static const uint16_t *j_get_string_chars(void *env, void *string,
                                          unsigned char *is_copy)
{
    dfu_object *object = managed_object(string);
    (void)env;
    if (is_copy)
        *is_copy = 0;
    return object && object->kind == DFU_OBJECT_STRING && object->has_utf16
               ? object->utf16_chars
               : NULL;
}

static void j_release_string_chars(void *env, void *string,
                                   const uint16_t *characters)
{
    (void)env;
    (void)string;
    (void)characters;
}

static void *j_new_string_utf(void *env, const char *text)
{
    uint16_t *characters = NULL;
    size_t length = 0;
    dfu_object *object;
    (void)env;
    dfu_diag_set_last_operation("JNI.NewStringUTF");
    if (!decode_modified_utf8_to_utf16(text, &characters, &length))
        return NULL;
    object = new_string_object_from_utf16(characters, length);
    free(characters);
    return object;
}

static const char *j_get_string_utf_chars(void *env, void *string,
                                          unsigned char *is_copy)
{
    (void)env;
    dfu_object *object = managed_object(string);
    if (is_copy)
        *is_copy = 0;
    if (!object || object->kind != DFU_OBJECT_STRING)
        return NULL;
    /* An opaque-byte string has no modified-UTF-8 encoding; its raw bytes are
     * the UTF view, and the length reported by GetStringUTFLength counts the
     * very same bytes. */
    if (!object->has_utf16 || object->modified_utf8)
        return object->modified_utf8;
    return object->text;
}

static int32_t j_get_string_utf_length(void *env, void *string)
{
    dfu_object *object = managed_object(string);
    size_t length;
    (void)env;
    if (!object || object->kind != DFU_OBJECT_STRING)
        return 0;
    length = object->has_utf16 && object->modified_utf8
                 ? object->modified_utf8_length
                 : object->text_length;
    return length <= INT32_MAX ? (int32_t)length : 0;
}

static void j_release_string_utf_chars(void *env, void *string,
                                       const char *chars)
{
    (void)env;
    (void)string;
    (void)chars;
}

static int string_region_valid(dfu_object *object, int32_t start,
                               int32_t length)
{
    return object && object->kind == DFU_OBJECT_STRING && object->has_utf16 &&
           start >= 0 && length >= 0 &&
           (size_t)start <= object->utf16_length &&
           (size_t)length <= object->utf16_length - (size_t)start;
}

static void j_get_string_region(void *env, void *string, int32_t start,
                                int32_t length, uint16_t *buffer)
{
    dfu_object *object = managed_object(string);
    (void)env;
    if (!buffer || !string_region_valid(object, start, length)) {
        (void)raise_adapter_exception(&index_out_of_bounds_exception_object,
                                      DFU_INDEX_OUT_OF_BOUNDS_EXCEPTION_CLASS);
        return;
    }
    if (length > 0)
        memcpy(buffer, object->utf16_chars + start,
               (size_t)length * sizeof(uint16_t));
}

static void j_get_string_utf_region(void *env, void *string, int32_t start,
                                    int32_t length, char *buffer)
{
    dfu_object *object = managed_object(string);
    size_t index;
    (void)env;
    if (!buffer || !string_region_valid(object, start, length)) {
        (void)raise_adapter_exception(&index_out_of_bounds_exception_object,
                                      DFU_INDEX_OUT_OF_BOUNDS_EXCEPTION_CLASS);
        return;
    }
    /* JNI copies the region in modified UTF-8 with no NUL terminator; U+0000
     * becomes C0 80 instead of ending the buffer. */
    for (index = 0; index < (size_t)length; ++index)
        buffer += encode_modified_utf8_unit(object->utf16_chars[start + index],
                                            buffer);
}

static void *j_get_primitive_array_critical(void *env, void *array,
                                             unsigned char *is_copy)
{
    dfu_object *value = managed_object(array);
    (void)env;
    if (is_copy)
        *is_copy = 0;
    if (!value)
        return NULL;
    if (value->kind == DFU_OBJECT_BYTE_ARRAY)
        return value->array_data;
    if (value->kind == DFU_OBJECT_INT_ARRAY)
        return value->int_array;
    return NULL;
}

static void j_release_primitive_array_critical(void *env, void *array,
                                               void *critical)
{
    (void)env;
    (void)array;
    (void)critical;
}

static const uint16_t *j_get_string_critical(void *env, void *string,
                                             unsigned char *is_copy)
{
    return j_get_string_chars(env, string, is_copy);
}

static void j_release_string_critical(void *env, void *string,
                                      const uint16_t *chars)
{
    (void)env;
    (void)string;
    (void)chars;
}

static void *j_new_global_ref(void *env, void *object)
{
    (void)env;
    return dfu_jni_ref_new_global(object);
}

static void j_delete_global_ref(void *env, void *object)
{
    (void)env;
    dfu_jni_ref_delete_global(object);
}

static void j_delete_local_ref(void *env, void *object)
{
    (void)env;
    dfu_jni_ref_delete_local(object);
}

static void *j_new_local_ref(void *env, void *object)
{
    (void)env;
    return dfu_jni_ref_new_local(object);
}

static int32_t j_push_local_frame(void *env, int32_t capacity)
{
    (void)env;
    return dfu_jni_ref_push_local_frame(capacity) == 0 ? 0 : -1;
}

static void *j_pop_local_frame(void *env, void *result)
{
    (void)env;
    return dfu_jni_ref_pop_local_frame(result);
}

static void *j_get_object_class(void *env, void *object)
{
    (void)env;
    dfu_object *value = managed_object(object);
    if (!value)
        return NULL;
    if (value->kind == DFU_OBJECT_CLASS)
        return value;
    if (value->kind == DFU_OBJECT_METHOD)
        return find_class("java/lang/reflect/Method");
    return find_class(value->class_name ? value->class_name : "java/lang/Object");
}

static unsigned char j_is_same_object(void *env, void *left, void *right)
{
    (void)env;
    return left == right;
}

static unsigned char j_exception_check(void *env)
{
    (void)env;
    return pending_exception != NULL ? 1 : 0;
}

static void *j_exception_occurred(void *env)
{
    (void)env;
    return pending_exception_ref ? pending_exception_ref : pending_exception;
}

static void j_exception_clear(void *env)
{
    (void)env;
    if (pending_exception_ref) {
        dfu_jni_ref_delete_global(pending_exception_ref);
        pending_exception_ref = NULL;
    }
    pending_exception = NULL;
}

static int known_adapter_throwable(const dfu_object *value)
{
    return value && value->kind == DFU_OBJECT_INSTANCE && value->class_name &&
           (strcmp(value->class_name, DFU_IO_EXCEPTION_CLASS) == 0 ||
            strcmp(value->class_name,
                   DFU_FILE_NOT_FOUND_EXCEPTION_CLASS) == 0 ||
            strcmp(value->class_name,
                   DFU_INDEX_OUT_OF_BOUNDS_EXCEPTION_CLASS) == 0 ||
            strcmp(value->class_name, "java/lang/IllegalArgumentException") == 0 ||
            strcmp(value->class_name, "java/lang/SecurityException") == 0 ||
            strcmp(value->class_name, "java/lang/RuntimeException") == 0);
}

static int32_t j_throw(void *env, void *exception)
{
    dfu_object *value = managed_object(exception);
    void *reference;
    (void)env;
    /* JNI accepts any Throwable instance.  The adapter cannot verify the class
     * hierarchy, so it holds any instance the guest passes; rejecting
     * guest-created throwables left the guest's exception silently dropped. */
    if (!value || value->kind != DFU_OBJECT_INSTANCE)
        return -1;
    reference = dfu_jni_ref_new_global(value);
    if (!reference)
        return -1;
    if (pending_exception_ref)
        dfu_jni_ref_delete_global(pending_exception_ref);
    pending_exception_ref = reference;
    pending_exception = value;
    return 0;
}

static dfu_object *method_object(void *method)
{
    /* Published method/field descriptors are process-lifetime objects. A call
     * wrapper can reuse this checked descriptor until dispatch returns; do
     * not cache arbitrary handle validity across separate JNI invocations. */
    dfu_object *value = managed_object(method);
    return value && (value->kind == DFU_OBJECT_METHOD ||
                     value->kind == DFU_OBJECT_FIELD)
               ? value
               : NULL;
}

static void *new_path_object(const char *which)
{
    char *path = path_copy(which);
    /* A java.io.File is a per-call value object, not process identity. */
    dfu_object *object = new_transient_instance("java/io/File");
    if (object)
        object->text = path;
    else
        free(path);
    return object;
}

static void *new_named_object(const char *class_name)
{
    return new_instance(class_name);
}

/* Value objects the guest rebuilds per call (Locale, Display).  They carry no
 * identity: every request returns fresh platform state. */
static void *new_transient_named_object(const char *class_name)
{
    return new_transient_instance(class_name);
}

static dfu_object *application_info_object(void)
{
    return singleton_instance(&application_info_object_value,
                              "android/content/pm/ApplicationInfo");
}
static dfu_object *package_manager_object(void)
{
    return singleton_instance(&package_manager_object_value,
                              "android/content/pm/PackageManager");
}
static dfu_object *package_info_object(void)
{
    return singleton_instance(&package_info_object_value,
                              "android/content/pm/PackageInfo");
}

static int object_has_class(const dfu_object *object, const char *class_name)
{
    return object && object->class_name && class_name &&
           strcmp(object->class_name, class_name) == 0;
}

/* Unity 2022.3.62f3's initial input scan resolves the Android API's static
 * InputDevice.getDevice(int) through GetStaticMethodID and
 * CallStaticObjectMethodV.  Keep the exact owner/signature guard here; the
 * ordinary dispatcher remains covered for other Unity paths without allowing
 * an unrelated getDevice method to receive this adapter. */
static int is_input_device_get_device_method(const dfu_object *method)
{
    const dfu_object *owner = method ? method->owner : NULL;
    return owner && object_has_class(owner, "android/view/InputDevice") &&
           method->name && strcmp(method->name, "getDevice") == 0 &&
           method->signature &&
           strcmp(method->signature,
                  "(I)Landroid/view/InputDevice;") == 0;
}

static int is_motion_event_obtain_method(const dfu_object *method)
{
    const dfu_object *owner = method ? method->owner : NULL;

    return owner && object_has_class(owner, "android/view/MotionEvent") &&
           method->name && strcmp(method->name, "obtain") == 0 &&
           method->signature &&
           strcmp(method->signature,
                  "(Landroid/view/MotionEvent;)Landroid/view/MotionEvent;") ==
               0;
}

/* A JNI static method ID is resolved against a particular jclass.  The
 * Android/Unity call must pass that same class handle back to the static-call
 * entry point; accepting a method owned by MotionEvent with an unrelated
 * clazz would manufacture a plausible-looking object from an invalid JNI
 * receiver contract.  Keep this fail-closed check local to the typed static
 * adapters instead of weakening the generic dispatcher. */
static int static_method_owner_matches(void *clazz, const dfu_object *method)
{
    dfu_object *class_object = managed_object(clazz);

    return class_object && class_object->kind == DFU_OBJECT_CLASS && method &&
           method->owner == class_object;
}

static dfu_object *input_device_lookup_for_id(int id, int *ready_out)
{
    int ready = 0;
    dfu_object *device = NULL;

    if (__atomic_load_n(&input_device_enabled, __ATOMIC_ACQUIRE) &&
        (id == 0 || id == 1)) {
        pthread_mutex_lock(&input_object_lock);
        ready = input_objects_ready_locked();
        if (ready)
            device = input_device_for_id_locked(id);
        pthread_mutex_unlock(&input_object_lock);
    }
    if (ready_out)
        *ready_out = ready;
    return device;
}

static void input_device_lookup_diag(const char *dispatch_family, int id,
                                     dfu_object *device, int ready)
{
    char detail[192];
    (void)snprintf(detail, sizeof(detail),
                   "path=InputDevice.getDevice dispatch=%s requested_id=%d result_id=%d valid=%d",
                   dispatch_family ? dispatch_family : "unknown", id,
                   device ? device->input_device_id : -1,
                   device != NULL && ready);
    input_contract_diag("input-device-static", detail);
}

static void input_device_call_diag(const char *family, void *clazz,
                                   dfu_object *method, int id, void *result)
{
    dfu_object *class_value = managed_object(clazz);
    dfu_object *result_value = managed_object(result);
    char detail[320];

    if (!method || !is_input_device_get_device_method(method))
        return;
    (void)snprintf(
        detail, sizeof(detail),
        "family=%s class=%s method=%s signature=%s id=%d result_valid=%d result_kind=%u result_id=%d",
        family ? family : "unknown",
        class_value && class_value->class_name ? class_value->class_name : "?",
        method->name ? method->name : "?",
        method->signature ? method->signature : "?", id,
        result_value != NULL, result_value ? (unsigned)result_value->input_kind
                                           : 0u,
        result_value ? result_value->input_device_id : -1);
    input_contract_diag("input-device-call", detail);
}

static void *dispatch_object_call_values(void *receiver, dfu_object *method,
                                         const dfu_jvalue *arguments)
{
    const char *name = method ? method->name : NULL;
    dfu_object *value = managed_object(receiver);
    if (!name)
        return NULL;

    /* Some generic Unity paths may invoke this API through CallObjectMethod
     * after resolving it with GetMethodID.  Dispatch by the exact method
     * owner/signature, as the proven reference adapters do, rather than
     * requiring the receiver to be an InputDevice instance.  The active
     * owner trace uses the static CallStaticObjectMethodV path above. */
    if (is_input_device_get_device_method(method)) {
        int id = arguments ? arguments[0].i : -1;
        int ready = 0;
        dfu_object *device = input_device_lookup_for_id(id, &ready);
        input_device_lookup_diag("object", id, device, ready);
        return device;
    }

    if (value && value->input_kind == DFU_INPUT_DEVICE_MANAGER) {
        if (strcmp(name, "getInputDeviceIds") == 0) {
            dfu_object *ids = input_device_ids_object();
            char detail[128];
            (void)snprintf(detail, sizeof(detail),
                           "path=InputManager.getInputDeviceIds enabled=%d count=%d ids=%s",
                           __atomic_load_n(&input_device_enabled,
                                           __ATOMIC_ACQUIRE),
                           ids ? (int)ids->array_length : 0,
                           ids && ids->array_length == 2 ? "0,1" : "none");
            input_contract_diag("input-device-manager", detail);
            return ids;
        }
        if (strcmp(name, "getInputDevice") == 0) {
            int id = arguments ? arguments[0].i : -1;
            int ready = 0;
            dfu_object *device = NULL;
            if (__atomic_load_n(&input_device_enabled, __ATOMIC_ACQUIRE) &&
                (id == 0 || id == 1)) {
                pthread_mutex_lock(&input_object_lock);
                ready = input_objects_ready_locked();
                if (ready)
                    device = input_device_for_id_locked(id);
                pthread_mutex_unlock(&input_object_lock);
            }
            {
                char detail[160];
                (void)snprintf(detail, sizeof(detail),
                               "path=InputManager.getInputDevice requested_id=%d result_id=%d valid=%d",
                               id, device ? device->input_device_id : -1,
                               device != NULL && ready);
                input_contract_diag("input-device-manager", detail);
            }
            return device;
        }
    }

    if (value && (value->input_kind == DFU_INPUT_MOTION_EVENT ||
                  value->input_kind == DFU_INPUT_KEY_EVENT) &&
        strcmp(name, "getDevice") == 0) {
        dfu_object *device;
        int published = __atomic_load_n(&input_device_enabled,
                                        __ATOMIC_ACQUIRE);
        int event_device = __atomic_load_n(&input_event_device_enabled,
                                           __ATOMIC_ACQUIRE);
        int gamepad_event =
            value->input_device_id == 1 &&
            ((unsigned)value->input_source == DFU_INPUT_SOURCE_GAMEPAD ||
             (unsigned)value->input_source == DFU_INPUT_SOURCE_JOYSTICK);
        int touch_event =
            value->input_device_id == 0 &&
            (unsigned)value->input_source == DFU_INPUT_SOURCE_TOUCHSCREEN;
        if (!(gamepad_event && (published || event_device)) &&
            !(touch_event && published)) {
            char detail[256];
            (void)snprintf(detail, sizeof(detail),
                           "path=InputEvent.getDevice event_id=%d source=0x%x action=%d seq=%" PRIu64 " result_id=-1 valid=0",
                           value->input_device_id, (unsigned)value->input_source,
                           value->input_action, value->input_event_sequence);
            input_contract_diag("input-device-event", detail);
            return NULL;
        }
        pthread_mutex_lock(&input_object_lock);
        if (!input_objects_ready_locked())
            device = NULL;
        else
            device = gamepad_event ? input_device_object_value
                                    : input_touch_device_object_value;
        pthread_mutex_unlock(&input_object_lock);
        {
            char detail[256];
            (void)snprintf(detail, sizeof(detail),
                           "path=InputEvent.getDevice event_id=%d source=0x%x action=%d seq=%" PRIu64 " result_id=%d valid=%d",
                           value->input_device_id, (unsigned)value->input_source,
                           value->input_action, value->input_event_sequence,
                           device ? device->input_device_id : -1,
                           device != NULL);
            input_contract_diag("input-device-event", detail);
        }
        return device;
    }
    if (value && value->input_kind == DFU_INPUT_DEVICE) {
        if (strcmp(name, "getName") == 0)
            return dfu_jni_new_string(value->input_device_id == 0
                                          ? "NextOS Touchscreen"
                                          : "Microsoft X-Box 360 pad");
        if (strcmp(name, "getDescriptor") == 0)
            return dfu_jni_new_string(value->input_device_id == 0
                                          ? "nxcompat:touch:0"
                                          : "xbox360pad-virtual");
        if (strcmp(name, "getMotionRange") == 0) {
            int axis = arguments ? arguments[0].i : -1;
            int source = arguments ? arguments[1].i : 0;
            dfu_object *range = NULL;
            if (value->input_device_id != 1 ||
                (source != 0 &&
                 (value->input_device_sources & source) != source))
                range = NULL;
            else {
                for (unsigned index = 0;
                     index < DFU_INPUT_MOTION_RANGE_COUNT; ++index) {
                    if (input_motion_range_axes[index] == axis) {
                        pthread_mutex_lock(&input_object_lock);
                        range = input_objects_ready_locked()
                                    ? input_motion_ranges[index]
                                    : NULL;
                        pthread_mutex_unlock(&input_object_lock);
                        break;
                    }
                }
            }
            {
                char detail[256];
                (void)snprintf(detail, sizeof(detail),
                               "path=InputDevice.getMotionRange device=%d axis=%d source=0x%x result=%s",
                               value->input_device_id, axis, (unsigned)source,
                               range ? "non-null" : "null");
                input_range_diag(detail);
            }
            return range;
        }
        if (strcmp(name, "getVibrator") == 0 ||
            strcmp(name, "getKeyCharacterMap") == 0)
            return NULL;
    }
    if (value && value->input_kind == DFU_INPUT_DEVICE &&
        strcmp(name, "getMotionRanges") == 0) {
        dfu_object *ranges;
        pthread_mutex_lock(&input_object_lock);
        int ready = input_objects_ready_locked();
        ranges = ready
                     ? (value->input_device_id == 0
                            ? input_touch_motion_range_list_value
                            : input_motion_range_list_value)
                     : NULL;
        pthread_mutex_unlock(&input_object_lock);
        {
            char detail[192];
            (void)snprintf(detail, sizeof(detail),
                           "path=InputDevice.getMotionRanges device=%d count=%u result=%s",
                           value->input_device_id,
                           ranges ? ranges->input_range_count : 0u,
                           ranges ? "non-null" : "null");
            input_range_diag(detail);
        }
        return ranges;
    }
    if (value && value->input_kind == DFU_INPUT_MOTION_RANGE_LIST &&
        strcmp(name, "iterator") == 0) {
        pthread_mutex_lock(&input_object_lock);
        int ready = input_objects_ready_locked();
        dfu_object *iterator = NULL;
        if (ready) {
            iterator = value == input_touch_motion_range_list_value
                           ? input_touch_motion_range_iterator_value
                           : input_motion_range_iterator_value;
            iterator->input_iterator_list = value;
            iterator->input_iterator_position = 0;
        }
        pthread_mutex_unlock(&input_object_lock);
        {
            char detail[192];
            (void)snprintf(detail, sizeof(detail),
                           "path=MotionRangeList.iterator count=%u result=%s",
                           value->input_range_count,
                           iterator ? "non-null" : "null");
            input_range_diag(detail);
        }
        return iterator;
    }
    if (value && value->input_kind == DFU_INPUT_MOTION_RANGE_LIST &&
        strcmp(name, "get") == 0) {
        int index = arguments ? arguments[0].i : -1;
        dfu_object *range;
        if (index < 0 || (unsigned)index >= value->input_range_count)
            return NULL;
        pthread_mutex_lock(&input_object_lock);
        range = value == input_motion_range_list_value &&
                        input_objects_ready_locked()
                    ? input_motion_ranges[index]
                    : NULL;
        pthread_mutex_unlock(&input_object_lock);
        {
            char detail[192];
            (void)snprintf(detail, sizeof(detail),
                           "path=MotionRangeList.get index=%d count=%u result=%s",
                           index, value->input_range_count,
                           range ? "non-null" : "null");
            input_range_diag(detail);
        }
        return range;
    }
    if (value && value->input_kind == DFU_INPUT_MOTION_RANGE_ITERATOR &&
        strcmp(name, "next") == 0) {
        dfu_object *range = NULL;
        pthread_mutex_lock(&input_object_lock);
        if (value->input_iterator_list == input_motion_range_list_value &&
            value->input_iterator_position < DFU_INPUT_MOTION_RANGE_COUNT)
            range = input_motion_ranges[value->input_iterator_position++];
        pthread_mutex_unlock(&input_object_lock);
        {
            char detail[192];
            (void)snprintf(detail, sizeof(detail),
                           "path=MotionRangeIterator.next position=%u result=%s",
                           value->input_iterator_position,
                           range ? "non-null" : "null");
            input_range_diag(detail);
        }
        return range;
    }

    if (value && value->kind == DFU_OBJECT_METHOD &&
        strcmp(name, "getName") == 0)
        return dfu_jni_new_string(value->name ? value->name : "");

    if (object_has_class(value, "android/os/HandlerThread") &&
        strcmp(name, "getLooper") == 0) {
        if (!choreographer_objects_ready()) return NULL;
        return choreo_looper;
    }
    if (object_has_class(value, "android/os/Handler") &&
        strcmp(name, "obtainMessage") == 0) {
        if (!choreographer_objects_ready()) return NULL;
        choreographer_note("Message.obtain", &choreo_message_obtain_count);
        if (choreo_message && arguments)
            choreo_message->number = arguments[0].i;
        return choreo_message;
    }
    if (object_has_class(value, "android/view/Choreographer") &&
        strcmp(name, "postFrameCallback") == 0) {
        if (arguments)
            choreographer_post_frame(managed_object(arguments[0].l));
        return NULL;
    }
    if (object_has_class(value, "android/content/res/AssetManager") &&
        (strcmp(name, "open") == 0 || strcmp(name, "openNonAsset") == 0 ||
         strcmp(name, "openFd") == 0 ||
         strcmp(name, "openNonAssetFd") == 0)) {
        int descriptor = strcmp(name, "openFd") == 0 ||
                         strcmp(name, "openNonAssetFd") == 0;
        size_t path_index = (strcmp(name, "openNonAsset") == 0 ||
                             strcmp(name, "openNonAssetFd") == 0)
                                ? 1u
                                : 0u;
        dfu_object *path = arguments ? managed_object(arguments[path_index].l)
                                     : NULL;
        if (path && path->kind == DFU_OBJECT_STRING)
            return descriptor ? asset_descriptor_open(path->text)
                              : asset_stream_open(path->text);
        /* Android raises NullPointerException for a null or non-string path;
         * returning NULL without an exception made the failure invisible. */
        (void)raise_adapter_exception(&null_pointer_exception_object,
                                      "java/lang/NullPointerException");
        return NULL;
    }

    /* Exact family-61 Unity formats a caught thread-priority exception via
     * Object.toString, then GetStringUTFChars (libunity+0xd6c7d8..0xd6c850).
     * These emulated exceptions have no detail message: Throwable.toString
     * returns their dotted class name. Preserve the real exception/error;
     * this is neither generic NULL-to-empty conversion nor error suppression. */
    if (strcmp(name, "toString") == 0 && known_adapter_throwable(value) && method->signature &&
        strcmp(method->signature, "()Ljava/lang/String;") == 0 &&
        method->owner && value->class_name && !value->text &&
        (object_has_class(method->owner, "java/lang/Object") ||
         object_has_class(method->owner, "java/lang/Throwable") ||
         object_has_class(method->owner, value->class_name))) {
        char description[64];
        size_t length = strlen(value->class_name);
        if (length >= sizeof(description))
            return NULL;
        for (size_t i = 0; i <= length; ++i)
            description[i] = value->class_name[i] == '/' ? '.' : value->class_name[i];
        return dfu_jni_new_string(description);
    }

    /* Unity's IL2CPP startup asks Java for the process locale before it
     * constructs its managed culture state.  Bionic returns a real
     * java.util.Locale object here; returning NULL makes the generated
     * std::string assignment call strlen(NULL) in the guest.  Keep this
     * narrow and typed rather than making every unknown JNI object a string. */
    if (value && value->class_name &&
        strcmp(value->class_name, "java/util/Locale") == 0) {
        if (value->kind == DFU_OBJECT_CLASS &&
            strcmp(name, "getDefault") == 0)
            return new_transient_named_object("java/util/Locale");
        if (strcmp(name, "getLanguage") == 0)
            return dfu_jni_new_string("en");
        if (strcmp(name, "getCountry") == 0)
            return dfu_jni_new_string("US");
        if (strcmp(name, "toLanguageTag") == 0)
            return dfu_jni_new_string("en-US");
        if (strcmp(name, "toString") == 0)
            return dfu_jni_new_string("en_US");
    }
    if (value && object_has_class(value, "java/lang/ClassLoader") &&
        method && method->owner &&
        object_has_class(method->owner, "java/lang/ClassLoader") &&
        strcmp(name, "findLibrary") == 0 && method->signature &&
        strcmp(method->signature,
               "(Ljava/lang/String;)Ljava/lang/String;") == 0) {
        dfu_object *library_name =
            arguments ? managed_object(arguments[0].l) : NULL;
        char library_path[PATH_MAX];
        if (library_name && library_name->kind == DFU_OBJECT_STRING &&
            class_loader_find_library_path(library_name->text, library_path,
                                            sizeof(library_path)) == 0)
            return dfu_jni_new_string(library_path);
        return NULL;
    }
    if (strcmp(name, "getApplicationContext") == 0)
        return value;
    if (strcmp(name, "getPackageName") == 0)
        return new_path_string("package");
    if (strcmp(name, "getFilesDir") == 0)
        return new_path_object("files");
    if (strcmp(name, "getCacheDir") == 0)
        return new_path_object("cache");
    if (strcmp(name, "getExternalFilesDir") == 0)
        return new_path_object("files");
    if (strcmp(name, "getPackageManager") == 0)
        return package_manager_object();
    if (strcmp(name, "getPackageInfo") == 0)
        return package_info_object();
    if (strcmp(name, "getApplicationInfo") == 0)
        return application_info_object();
    if (strcmp(name, "getClassLoader") == 0)
        return new_named_object("java/lang/ClassLoader");
    if (strcmp(name, "getResources") == 0)
        return new_named_object("android/content/res/Resources");
    if (strcmp(name, "getAssets") == 0)
        return new_named_object("android/content/res/AssetManager");
    if (strcmp(name, "getWindow") == 0)
        return new_named_object("android/view/Window");
    if (strcmp(name, "getSurface") == 0)
        return new_named_object("android/view/Surface");
    if (strcmp(name, "getSurfaceHolder") == 0)
        return new_named_object("android/view/SurfaceHolder");
    if (strcmp(name, "getMainLooper") == 0 ||
        strcmp(name, "myLooper") == 0) {
        if (value && object_has_class(value, "android/os/Looper")) {
            if (!choreographer_objects_ready()) return NULL;
            return choreo_looper;
        }
        return new_named_object("android/os/Looper");
    }
    if (strcmp(name, "getSystemService") == 0) {
        dfu_object *service = arguments ? managed_object(arguments[0].l) : NULL;
        if (service && service->kind == DFU_OBJECT_STRING && service->text &&
            strcmp(service->text, "window") == 0)
            return new_named_object("android/view/WindowManager");
        if (service && service->kind == DFU_OBJECT_STRING && service->text &&
            strcmp(service->text, "input") == 0) {
            pthread_mutex_lock(&input_object_lock);
            int ready = input_objects_ready_locked();
            dfu_object *manager = ready ? input_manager_object_value : NULL;
            pthread_mutex_unlock(&input_object_lock);
            input_contract_diag("input-device-manager",
                                "path=Context.getSystemService service=input result=InputManager");
            return manager;
        }
        return NULL;
    }
    if (strcmp(name, "getDefaultDisplay") == 0 &&
        object_has_class(value, "android/view/WindowManager"))
        return new_transient_named_object("android/view/Display");
    if (strcmp(name, "getName") == 0 && value && value->class_name)
        return dfu_jni_new_string(value->class_name);
    if ((strcmp(name, "getAbsolutePath") == 0 ||
         strcmp(name, "getPath") == 0 || strcmp(name, "toString") == 0) &&
        value && value->text)
        return dfu_jni_new_string(value->text);
    if (strcmp(name, "getPackageCodePath") == 0 ||
        strcmp(name, "getCodePath") == 0)
        return new_path_string("native");
    if (strcmp(name, "getClass") == 0)
        return value ? find_class(value->kind == DFU_OBJECT_METHOD
                                      ? "java/lang/reflect/Method"
                                      : value->class_name
                                            ? value->class_name
                                            : "java/lang/Object")
                     : NULL;
    return NULL;
}

static void *dispatch_object_call(void *receiver, dfu_object *method,
                                  va_list *arguments)
{
    dfu_jvalue values[3] = { 0 };
    const char *name = method ? method->name : NULL;
    dfu_object *value = managed_object(receiver);
    if (name && value && object_has_class(value, "android/os/Handler") &&
        strcmp(name, "obtainMessage") == 0 && arguments)
        values[0].i = va_arg(*arguments, int);
    else if (name && value && object_has_class(
                               value, "android/view/Choreographer") &&
             strcmp(name, "postFrameCallback") == 0 && arguments)
        values[0].l = va_arg(*arguments, void *);
    else if (name && value &&
             object_has_class(value, "android/content/res/AssetManager") &&
             (strcmp(name, "open") == 0 ||
              strcmp(name, "openNonAsset") == 0 ||
              strcmp(name, "openFd") == 0 ||
              strcmp(name, "openNonAssetFd") == 0) && arguments) {
        if (strcmp(name, "openNonAsset") == 0 ||
            strcmp(name, "openNonAssetFd") == 0) {
            (void)va_arg(*arguments, int);
            values[1].l = va_arg(*arguments, void *);
        } else {
            values[0].l = va_arg(*arguments, void *);
        }
    } else if (name && strcmp(name, "getSystemService") == 0 && arguments) {
        values[0].l = va_arg(*arguments, void *);
    } else if (name && value &&
               object_has_class(value, "java/lang/ClassLoader") &&
               strcmp(name, "findLibrary") == 0 && arguments) {
        values[0].l = va_arg(*arguments, void *);
    } else if (is_input_device_get_device_method(method) && arguments) {
        values[0].i = va_arg(*arguments, int);
    } else if (name && value &&
               value->input_kind == DFU_INPUT_DEVICE_MANAGER &&
               strcmp(name, "getInputDevice") == 0 && arguments && method &&
               method->signature &&
               strcmp(method->signature,
                      "(I)Landroid/view/InputDevice;") == 0) {
        values[0].i = va_arg(*arguments, int);
    } else if (name && value &&
               (value->input_kind == DFU_INPUT_DEVICE ||
                value->input_kind == DFU_INPUT_MOTION_RANGE_LIST) &&
               (strcmp(name, "getMotionRange") == 0 ||
                strcmp(name, "get") == 0) && arguments) {
        values[0].i = va_arg(*arguments, int);
        if (value->input_kind == DFU_INPUT_DEVICE &&
            strcmp(name, "getMotionRange") == 0 && method->signature &&
            strcmp(method->signature, "(II)Landroid/view/InputDevice$MotionRange;") == 0)
            values[1].i = va_arg(*arguments, int);
    }
    return dispatch_object_call_values(receiver, method, values);
}

static dfu_object *new_interface_proxy(int64_t handle,
                                        dfu_object *interfaces)
{
    choreographer_note("newInterfaceProxy", &choreo_new_proxy_count);
    dfu_object *proxy = new_instance("bitter/jnibridge/Proxy");
    if (!proxy)
        return NULL;
    proxy->number = handle;
    proxy->flags = proxy_interface_flags(interfaces);
    if ((proxy->flags & (DFU_PROXY_HANDLER_CALLBACK |
                         DFU_PROXY_FRAME_CALLBACK)) ==
        (DFU_PROXY_HANDLER_CALLBACK | DFU_PROXY_FRAME_CALLBACK))
        choreographer_capture_proxy(proxy);
    else if (proxy->flags & DFU_PROXY_FRAME_CALLBACK)
        choreographer_capture_proxy(proxy);
    return proxy;
}

static dfu_object *reflection_method_from_values(const dfu_jvalue *arguments,
                                                 int constructor)
{
    dfu_object *class_object;
    dfu_object *name_object;
    dfu_object *signature_object;
    if (!arguments)
        return NULL;
    class_object = managed_object(arguments[0].l);
    if (constructor) {
        signature_object = managed_object(arguments[1].l);
        if (!class_object || class_object->kind != DFU_OBJECT_CLASS ||
            !signature_object || signature_object->kind != DFU_OBJECT_STRING)
            return NULL;
        return find_method(class_object, "<init>", signature_object->text);
    }
    name_object = managed_object(arguments[1].l);
    signature_object = managed_object(arguments[2].l);
    if (!class_object || class_object->kind != DFU_OBJECT_CLASS ||
        !name_object || name_object->kind != DFU_OBJECT_STRING ||
        !signature_object || signature_object->kind != DFU_OBJECT_STRING)
        return NULL;
    return find_method(class_object, constructor ? "<init>" : name_object->text,
                       signature_object->text);
}

static void *dispatch_static_object_call_values(void *clazz, dfu_object *method,
                                                 const dfu_jvalue *arguments)
{
    const char *name = method ? method->name : NULL;
    dfu_object *class_object = managed_object(clazz);
    if (!name)
        return NULL;
    if (is_motion_event_obtain_method(method)) {
        if (!static_method_owner_matches(clazz, method))
            return NULL;
        dfu_object *source = arguments ? managed_object(arguments[0].l) : NULL;
        dfu_object *clone = NULL;
        if (source && source->input_kind == DFU_INPUT_MOTION_EVENT) {
            pthread_mutex_lock(&input_object_lock);
            clone = input_motion_event_clone_locked(source);
            pthread_mutex_unlock(&input_object_lock);
        }
        if (source) {
            char detail[256];
            (void)snprintf(detail, sizeof(detail),
                           "path=MotionEvent.obtain source_seq=%" PRIu64
                           " source=0x%x clone_valid=%d clone_seq=%" PRIu64,
                           source->input_event_sequence,
                           (unsigned)source->input_source, clone != NULL,
                           clone ? clone->input_event_sequence : 0);
            input_contract_diag("input-motion-obtain", detail);
        }
        return clone;
    }
    if (is_input_device_get_device_method(method)) {
        if (!static_method_owner_matches(clazz, method))
            return NULL;
        int id = arguments ? arguments[0].i : -1;
        int ready = 0;
        dfu_object *device = input_device_lookup_for_id(id, &ready);
        input_device_lookup_diag("static", id, device, ready);
        return device;
    }
    if (class_object && class_object->class_name &&
        strcmp(class_object->class_name, "android/view/InputDevice") == 0) {
        if (strcmp(name, "getDeviceIds") == 0) {
            dfu_object *ids = input_device_ids_object();
            char detail[128];
            (void)snprintf(detail, sizeof(detail),
                           "path=InputDevice.getDeviceIds enabled=%d count=%d ids=%s",
                           __atomic_load_n(&input_device_enabled,
                                           __ATOMIC_ACQUIRE),
                           ids ? (int)ids->array_length : 0,
                           ids && ids->array_length == 2 ? "0,1" : "none");
            input_contract_diag("input-device-static", detail);
            return ids;
        }
    }
    if (class_object && class_object->class_name &&
        strcmp(class_object->class_name, "java/util/Locale") == 0 &&
        strcmp(name, "getDefault") == 0)
        return new_transient_named_object("java/util/Locale");
    if (class_object && class_object->class_name &&
        strcmp(class_object->class_name, "android/os/Looper") == 0 &&
        (strcmp(name, "getMainLooper") == 0 || strcmp(name, "myLooper") == 0)) {
        if (!choreographer_objects_ready()) return NULL;
        return choreo_looper;
    }
    if (class_object && class_object->class_name &&
        strcmp(class_object->class_name,
               "android/view/Choreographer") == 0 &&
        strcmp(name, "getInstance") == 0) {
        if (!choreographer_objects_ready()) return NULL;
        return choreo_choreographer;
    }
    if (class_object && class_object->class_name &&
        strcmp(class_object->class_name, "bitter/jnibridge/JNIBridge") == 0 &&
        strcmp(name, "newInterfaceProxy") == 0 && arguments)
        return new_interface_proxy(arguments[0].j,
                                    managed_object(arguments[1].l));
    if (class_object && class_object->class_name &&
        strcmp(class_object->class_name,
               "com/unity3d/player/ReflectionHelper") == 0) {
        if (strcmp(name, "newProxyInstance") == 0 && arguments) {
            dfu_object *proxy = new_instance("java/lang/reflect/Proxy");
            dfu_object *interface_class = managed_object(arguments[2].l);
            if (proxy) {
                proxy->number = arguments[1].j;
                proxy->flags = DFU_PROXY_REFLECTION;
                if (interface_class && interface_class->class_name)
                    proxy->text = strdup(interface_class->class_name);
            }
            return proxy;
        }
        if (strcmp(name, "getMethodID") == 0)
            return reflection_method_from_values(arguments, 0);
        if (strcmp(name, "getConstructorID") == 0)
            return reflection_method_from_values(arguments, 1);
        if (strcmp(name, "getFieldID") == 0 && arguments) {
            dfu_object *owner = managed_object(arguments[0].l);
            dfu_object *field_name = managed_object(arguments[1].l);
            dfu_object *field_signature = managed_object(arguments[2].l);
            if (owner && field_name && field_signature &&
                owner->kind == DFU_OBJECT_CLASS &&
                field_name->kind == DFU_OBJECT_STRING &&
                field_signature->kind == DFU_OBJECT_STRING) {
                dfu_object *result = find_field(owner, field_name->text,
                                  field_signature->text,
                                  (arguments[3].i & 0xff) != 0);
                field_lookup_note(owner, field_name->text, field_signature->text,
                                   (arguments[3].i & 0xff) != 0, result,
                                   (uintptr_t)__builtin_return_address(0));
                return result;
            }
        }
    }
    return dispatch_object_call_values(clazz, method, arguments);
}

static unsigned char dispatch_boolean_call_values(void *receiver,
                                                  dfu_object *method,
                                                  const dfu_jvalue *arguments)
{
    const char *name = method ? method->name : NULL;
    dfu_object *value = managed_object(receiver);
    if (!name)
        return 0;
    if (value && object_has_class(value, "org/fmod/FMODAudioDevice") &&
        strcmp(name, "isRunning") == 0)
        return dfu_audio_is_requested() ? 1 : 0;
    if (value && value->input_kind == DFU_INPUT_DEVICE &&
        strcmp(name, "supportsSource") == 0)
        return arguments &&
               ((value->input_device_sources & arguments[0].i) ==
                arguments[0].i);
    if (value && (value->input_kind == DFU_INPUT_MOTION_EVENT ||
                  value->input_kind == DFU_INPUT_KEY_EVENT) &&
        strcmp(name, "isFromSource") == 0) {
        int result = arguments ? ((value->input_source & arguments[0].i) ==
                                  arguments[0].i) : 0;
        if (value->input_kind == DFU_INPUT_KEY_EVENT)
            input_key_diag(value, name, result);
        return result;
    }
    if (value && value->input_kind == DFU_INPUT_KEY_EVENT &&
        strcmp(name, "isSystem") == 0) {
        input_key_diag(value, name, 0);
        return 0;
    }
    if (value && value->input_kind == DFU_INPUT_MOTION_RANGE_ITERATOR &&
        strcmp(name, "hasNext") == 0) {
        unsigned available = 0;
        pthread_mutex_lock(&input_object_lock);
        if (value->input_iterator_list)
            available = value->input_iterator_position <
                        value->input_iterator_list->input_range_count;
        pthread_mutex_unlock(&input_object_lock);
        return available != 0;
    }
    if (strcmp(name, "isHardwareAccelerated") == 0)
        return 1;
    if (strcmp(name, "isEnabled") == 0)
        return 1;
    if (strcmp(name, "postFrameCallback") == 0 ||
        strcmp(name, "postFrameCallbackDelayed") == 0) {
        if (arguments)
            choreographer_post_frame(managed_object(arguments[0].l));
        return receiver ? 1 : 0;
    }
    return 0;
}

static unsigned char dispatch_boolean_call(void *receiver, dfu_object *method,
                                           va_list *arguments)
{
    dfu_jvalue values[1] = { 0 };
    const char *name = method ? method->name : NULL;
    if (name && (strcmp(name, "postFrameCallback") == 0 ||
        strcmp(name, "postFrameCallbackDelayed") == 0) &&
        arguments)
        values[0].l = va_arg(*arguments, void *);
    else if (name &&
             (strcmp(name, "supportsSource") == 0 ||
              strcmp(name, "isFromSource") == 0) &&
             arguments)
        values[0].i = va_arg(*arguments, int);
    return dispatch_boolean_call_values(receiver, method, values);
}

static void dispatch_void_call(void *receiver, dfu_object *method,
                               const dfu_jvalue *arguments)
{
    const char *name = method ? method->name : NULL;
    dfu_object *value = managed_object(receiver);
    if (!name)
        return;
    if (object_has_class(value, "org/fmod/FMODAudioDevice")) {
        if (strcmp(name, "start") == 0) {
            (void)dfu_audio_start(receiver);
            return;
        }
        if (strcmp(name, "stop") == 0 || strcmp(name, "close") == 0) {
            dfu_audio_stop();
            return;
        }
    }
    if (value && value->input_kind == DFU_INPUT_DEVICE_MANAGER &&
        (strcmp(name, "registerInputDeviceListener") == 0 ||
         strcmp(name, "unregisterInputDeviceListener") == 0)) {
        /* The R36S pad is a stable startup device.  Unity 2022 still exposes
         * the Android hotplug listener methods, but the proven NextOS ports
         * satisfy legacy input through initial enumeration rather than by
         * fabricating asynchronous Java callbacks.  Accept the lifecycle
         * calls with the correct void contract and leave callback delivery
         * fail-closed until a real hotplug consumer is demonstrated. */
        char detail[192];
        (void)snprintf(detail, sizeof(detail),
                       "path=InputManager.%s accepted=1 callback_delivery=static-device-only",
                       name);
        input_contract_diag("input-device-manager", detail);
        return;
    }
    if (strcmp(name, "start") == 0 &&
        object_has_class(value, "android/os/HandlerThread") && value->text &&
        strcmp(value->text, "UnityChoreographer") == 0) {
        choreographer_start_thread();
        return;
    }
    if (strcmp(name, "sendToTarget") == 0 &&
        object_has_class(value, "android/os/Message")) {
        choreographer_queue_message(value ? (int)value->number : 0);
        return;
    }
    if ((strcmp(name, "postFrameCallback") == 0 ||
         strcmp(name, "postFrameCallbackDelayed") == 0) &&
        object_has_class(value, "android/view/Choreographer") && arguments) {
        choreographer_post_frame(managed_object(arguments[0].l));
        return;
    }
    if (strcmp(name, "close") == 0 &&
        object_has_class(value, "java/io/InputStream")) {
        value->flags |= DFU_INPUT_STREAM_CLOSED;
        return;
    }
}

static int32_t dispatch_int_call(dfu_object *method)
{
    const char *name = method ? method->name : NULL;
    if (name && strcmp(name, "getSdkInt") == 0)
        return 33;
    return 0;
}

static int32_t dispatch_int_instance_values(void *receiver, dfu_object *method,
                                            const dfu_jvalue *arguments)
{
    dfu_object *value = managed_object(receiver);
    if (value && object_has_class(value, "org/fmod/FMODAudioDevice") &&
        method && method->name && strcmp(method->name, "isRunning") == 0)
        return dfu_audio_is_requested() ? 1 : 0;
    if (value && method && method->name &&
        value->input_kind == DFU_INPUT_KEY_EVENT) {
        const char *name = method->name;
        int recognized = 1;
        int32_t result = 0;

        if (strcmp(name, "getAction") == 0 ||
            strcmp(name, "getActionMasked") == 0)
            result = value->input_action;
        else if (strcmp(name, "getKeyCode") == 0)
            result = value->input_keycode;
        else if (strcmp(name, "getSource") == 0)
            result = value->input_source;
        else if (strcmp(name, "getDeviceId") == 0)
            result = value->input_device_id;
        else if (strcmp(name, "getMetaState") == 0)
            result = value->input_meta_state;
        else if (strcmp(name, "getRepeatCount") == 0)
            result = value->input_repeat;
        else if (strcmp(name, "getScanCode") == 0)
            result = value->input_scancode;
        else if (strcmp(name, "getFlags") == 0)
            result = value->input_event_flags;
        else if (strcmp(name, "getUnicodeChar") == 0)
            result = value->input_unicode;
        else
            recognized = 0;
        if (recognized) {
            input_key_diag(value, name, result);
            return result;
        }
    }
    if (value && method && method->name &&
        value->input_kind == DFU_INPUT_MOTION_EVENT) {
        const char *name = method->name;
        if (strcmp(name, "getAction") == 0 ||
            strcmp(name, "getActionMasked") == 0)
            return value->input_action;
        if (strcmp(name, "getActionIndex") == 0 ||
            strcmp(name, "getEdgeFlags") == 0 ||
            strcmp(name, "getPointerId") == 0 ||
            strcmp(name, "getHistorySize") == 0)
            return 0;
        if (strcmp(name, "getPointerCount") == 0)
            return 1;
        if (strcmp(name, "getSource") == 0)
            return value->input_source;
        if (strcmp(name, "getDeviceId") == 0)
            return value->input_device_id;
        if (strcmp(name, "getMetaState") == 0)
            return value->input_meta_state;
        if (strcmp(name, "getButtonState") == 0)
            return value->input_button_state;
        if (strcmp(name, "getActionButton") == 0)
            return value->input_action_button;
        if (strcmp(name, "getFlags") == 0)
            return value->input_event_flags;
        if (strcmp(name, "getDisplayId") == 0 ||
            strcmp(name, "getClassification") == 0)
            return 0;
        if (strcmp(name, "getToolType") == 0)
            return value->input_tool_type;
    }
    if (value && value->input_kind == DFU_INPUT_DEVICE && method &&
        method->name) {
        const char *name = method->name;
        if (strcmp(name, "getVendorId") == 0)
            return value->input_device_vendor;
        if (strcmp(name, "getProductId") == 0)
            return value->input_device_product;
        if (strcmp(name, "getSources") == 0)
            return value->input_device_sources;
        if (strcmp(name, "getId") == 0)
            return value->input_device_id;
        if (strcmp(name, "getControllerNumber") == 0)
            return value->input_device_controller_number;
        if (strcmp(name, "getKeyboardType") == 0)
            return 0;
    }
    if (value && value->input_kind == DFU_INPUT_MOTION_RANGE && method &&
        method->name) {
        if (strcmp(method->name, "getAxis") == 0 ||
            strcmp(method->name, "getSource") == 0) {
            int result = strcmp(method->name, "getAxis") == 0
                             ? value->input_axis_id
                             : value->input_range_source;
            char detail[192];
            (void)snprintf(detail, sizeof(detail),
                           "path=MotionRange.%s axis=%d source=0x%x value=%d",
                           method->name, value->input_axis_id,
                           (unsigned)value->input_range_source, result);
            input_range_diag(detail);
            return result;
        }
    }
    if (value && value->input_kind == DFU_INPUT_MOTION_RANGE_LIST && method &&
        method->name && strcmp(method->name, "size") == 0)
        return (int32_t)value->input_range_count;
    if (value && value->input_kind == DFU_INPUT_MOTION_RANGE_ITERATOR &&
        method && method->name && strcmp(method->name, "hasNext") == 0) {
        int result = 0;
        pthread_mutex_lock(&input_object_lock);
        if (value->input_iterator_list)
            result = value->input_iterator_position <
                     value->input_iterator_list->input_range_count;
        pthread_mutex_unlock(&input_object_lock);
        return result;
    }
    if (value && object_has_class(value, "java/io/InputStream") && method &&
        method->name) {
        if (strcmp(method->name, "available") == 0)
            return asset_stream_available(value);
        if (strcmp(method->name, "read") == 0)
            return asset_stream_read(receiver, arguments, method->signature);
    }
    if (value && object_has_class(value, "java/lang/Integer") && method &&
        method->name && strcmp(method->name, "intValue") == 0)
        return (int32_t)value->number;
    if (value && object_has_class(value, "android/view/Display") && method &&
        method->name) {
        int width = 640;
        int height = 480;
        dfu_android_display_get_size(&width, &height);
        if (strcmp(method->name, "getWidth") == 0 ||
            strcmp(method->name, "getRawWidth") == 0)
            return width;
        if (strcmp(method->name, "getHeight") == 0 ||
            strcmp(method->name, "getRawHeight") == 0)
            return height;
        if (strcmp(method->name, "getRotation") == 0 ||
            strcmp(method->name, "getDisplayId") == 0)
            return 0;
    }
    return dispatch_int_call(method);
}

static float dispatch_float_instance_values(void *receiver, dfu_object *method,
                                            const dfu_jvalue *arguments)
{
    dfu_object *value = managed_object(receiver);
    if (value && object_has_class(value, "android/view/Display") && method &&
        method->name && strcmp(method->name, "getRefreshRate") == 0)
        return 60.0f;
    if (value && value->input_kind == DFU_INPUT_MOTION_RANGE && method &&
        method->name) {
        float result;
        int recognized = 1;
        if (strcmp(method->name, "getRange") == 0)
            result = value->input_range_max - value->input_range_min;
        else if (strcmp(method->name, "getMin") == 0)
            result = value->input_range_min;
        else if (strcmp(method->name, "getMax") == 0)
            result = value->input_range_max;
        else if (strcmp(method->name, "getFlat") == 0)
            result = value->input_range_flat;
        else if (strcmp(method->name, "getFuzz") == 0)
            result = value->input_range_fuzz;
        else if (strcmp(method->name, "getResolution") == 0)
            result = value->input_range_resolution;
        else
            recognized = 0;
        if (recognized) {
            char detail[224];
            (void)snprintf(detail, sizeof(detail),
                           "path=MotionRange.%s axis=%d source=0x%x value=%.7g",
                           method->name, value->input_axis_id,
                           (unsigned)value->input_range_source,
                           (double)result);
            input_range_diag(detail);
            return result;
        }
    }
    if (value && value->input_kind == DFU_INPUT_MOTION_EVENT && method &&
        method->name) {
        int axis = arguments ? arguments[0].i : 0;
        int history_or_pointer = arguments ? arguments[1].i : 0;
        int history = arguments ? arguments[2].i : 0;
        float result;
        int recognized = 1;
        if (axis < 0 || axis >= (int)(sizeof(value->input_axis) /
                                      sizeof(value->input_axis[0])))
            result = 0.0f;
        else if (strcmp(method->name, "getAxisValue") == 0 ||
                 strcmp(method->name, "getHistoricalAxisValue") == 0)
            result = value->input_axis[axis];
        else if (strcmp(method->name, "getX") == 0 ||
                 strcmp(method->name, "getHistoricalX") == 0)
            result = value->input_axis[0];
        else if (strcmp(method->name, "getY") == 0 ||
                 strcmp(method->name, "getHistoricalY") == 0)
            result = value->input_axis[1];
        else if (strcmp(method->name, "getPressure") == 0)
            result = 1.0f;
        else if (strcmp(method->name, "getSize") == 0)
            result = 1.0f;
        else
            recognized = 0;
        if (!recognized)
            return 0.0f;
        if (dfu_diag_is_active() && input_contract_diag_enabled() &&
            (strcmp(method->name, "getAxisValue") == 0 ||
             strcmp(method->name, "getHistoricalAxisValue") == 0 ||
             strcmp(method->name, "getX") == 0 ||
             strcmp(method->name, "getHistoricalX") == 0 ||
             strcmp(method->name, "getY") == 0 ||
             strcmp(method->name, "getHistoricalY") == 0)) {
            char detail[320];
            (void)snprintf(detail, sizeof(detail),
                           "path=MotionEvent.%s seq=%" PRIu64
                           " action=%d source=0x%x device=%d axis=%d arg1=%d arg2=%d value=%.7g",
                           method->name, value->input_event_sequence,
                           value->input_action, (unsigned)value->input_source,
                           value->input_device_id, axis, history_or_pointer,
                           history, (double)result);
            input_event_diag(detail);
        }
        return result;
    }
    return 0.0f;
}

static float dispatch_float_instance(void *receiver, dfu_object *method)
{
    return dispatch_float_instance_values(receiver, method, NULL);
}

static int64_t dispatch_long_call(dfu_object *method)
{
    const char *name = method ? method->name : NULL;
    if (name && (strcmp(name, "nanoTime") == 0 ||
                 strcmp(name, "currentTimeMillis") == 0)) {
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        return (int64_t)now.tv_sec * INT64_C(1000000000) + now.tv_nsec;
    }
    return 0;
}

static int64_t statvfs_space_bytes(const char *path, int available)
{
    struct statvfs space;
    uint64_t block_size;
    uint64_t block_count;

    if (!path || !path[0] || statvfs(path, &space) != 0)
        return 0;
    block_size = (uint64_t)(space.f_frsize ? space.f_frsize : space.f_bsize);
    block_count = (uint64_t)(available ? space.f_bavail : space.f_blocks);
    if (block_size == 0 || block_count > (uint64_t)INT64_MAX / block_size)
        return 0;
    return (int64_t)(block_count * block_size);
}

static int64_t dispatch_long_instance(void *receiver, dfu_object *method)
{
    dfu_object *value = managed_object(receiver);
    if (value && method && method->name &&
        (value->input_kind == DFU_INPUT_KEY_EVENT ||
         value->input_kind == DFU_INPUT_MOTION_EVENT)) {
        if (strcmp(method->name, "getEventTime") == 0) {
            if (value->input_kind == DFU_INPUT_KEY_EVENT)
                input_key_diag(value, method->name, value->input_event_time);
            return value->input_event_time;
        }
        if (strcmp(method->name, "getDownTime") == 0) {
            if (value->input_kind == DFU_INPUT_KEY_EVENT)
                input_key_diag(value, method->name, value->input_down_time);
            return value->input_down_time;
        }
        if (strcmp(method->name, "getHistoricalEventTime") == 0)
            return value->input_event_time;
    }
    if (value && object_has_class(value, "java/lang/Long") && method &&
        method->name && strcmp(method->name, "longValue") == 0)
        return value->number;
    if (value && object_has_class(value, "android/os/StatFs") && method &&
        method->owner &&
        object_has_class(method->owner, "android/os/StatFs") &&
        method->signature && strcmp(method->signature, "()J") == 0) {
        if (method->name && strcmp(method->name, "getAvailableBytes") == 0)
            return statvfs_space_bytes(value->text, 1);
        if (method->name && strcmp(method->name, "getTotalBytes") == 0)
            return statvfs_space_bytes(value->text, 0);
    }
    return dispatch_long_call(method);
}

static dfu_object *new_instance_from_values(dfu_object *class_object,
                                            dfu_object *method,
                                            const dfu_jvalue *arguments)
{
    dfu_object *object;
    if (!class_object || !class_object->class_name)
        return NULL;
    object = new_instance(class_object->class_name);
    if (!object)
        return NULL;
    if (!method || !method->name || strcmp(method->name, "<init>") != 0)
        return object;
    if (object_has_class(object, "android/os/HandlerThread") && arguments &&
        method->signature &&
        strncmp(method->signature, "(Ljava/lang/String;", 19) == 0) {
        dfu_object *name = managed_object(arguments[0].l);
        if (name && name->kind == DFU_OBJECT_STRING) {
            object->text = strdup(name->text ? name->text : "");
            if (!object->text) {
                discard_unpublished_object(object);
                return NULL;
            }
        }
    } else if (object_has_class(object, "java/lang/Long") && arguments &&
               method->signature && strcmp(method->signature, "(J)V") == 0) {
        object->number = arguments[0].j;
    } else if (object_has_class(object, "android/os/StatFs") && arguments &&
               method->signature &&
               strcmp(method->signature, "(Ljava/lang/String;)V") == 0) {
        dfu_object *path = managed_object(arguments[0].l);
        if (path && path->kind == DFU_OBJECT_STRING && path->text &&
            path->text_length == strlen(path->text) &&
            strnlen(path->text, PATH_MAX) < PATH_MAX) {
            object->text = strdup(path->text);
            if (!object->text) {
                discard_unpublished_object(object);
                return NULL;
            }
        }
    }
    return object;
}

static void *j_new_object(void *env, void *clazz, void *method, ...)
{
    va_list arguments;
    dfu_object *class_object = managed_object(clazz);
    dfu_object *method_object_value = method_object(method);
    dfu_jvalue values[1] = { 0 };
    (void)env;
    va_start(arguments, method);
    if (method_object_value && method_object_value->signature &&
        strstr(method_object_value->signature, "Ljava/lang/String;"))
        values[0].l = va_arg(arguments, void *);
    else if (method_object_value && method_object_value->signature &&
             strcmp(method_object_value->signature, "(J)V") == 0)
        values[0].j = va_arg(arguments, int64_t);
    va_end(arguments);
    return new_instance_from_values(class_object, method_object_value, values);
}

static void *j_new_object_v(void *env, void *clazz, void *method,
                            va_list arguments)
{
    dfu_object *class_object = managed_object(clazz);
    dfu_object *method_object_value = method_object(method);
    dfu_jvalue values[1] = { 0 };
    if (method_object_value && method_object_value->signature &&
        strstr(method_object_value->signature, "Ljava/lang/String;"))
        values[0].l = va_arg(arguments, void *);
    else if (method_object_value && method_object_value->signature &&
             strcmp(method_object_value->signature, "(J)V") == 0)
        values[0].j = va_arg(arguments, int64_t);
    (void)env;
    return new_instance_from_values(class_object, method_object_value, values);
}

static void *j_new_object_a(void *env, void *clazz, void *method,
                            const void *arguments)
{
    (void)env;
    return new_instance_from_values(managed_object(clazz), method_object(method),
                                    (const dfu_jvalue *)arguments);
}

static void *j_alloc_object(void *env, void *clazz)
{
    return j_new_object(env, clazz, NULL);
}

static void *j_call_object_method(void *env, void *receiver, void *method, ...)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    va_list arguments;
    dfu_object *method_value = method_object(method);
    dfu_object *receiver_value = managed_object(receiver);
    void *result;
    (void)env;
    jni_diag_method_call("CallObjectMethod", method_value);
    va_start(arguments, method);
    result = dispatch_object_call(receiver, method_value, &arguments);
    va_end(arguments);
    jni_diag_display_contract(
        "CallObjectMethod", receiver_value ? receiver_value->class_name : NULL,
        method_value ? method_value->name : NULL,
        method_value ? method_value->signature : NULL,
        managed_object(result) ? managed_object(result)->class_name : NULL, 0, 0);
    return result;
}

static void *j_call_object_method_v(void *env, void *receiver, void *method,
                                     va_list arguments)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    va_list copy;
    dfu_object *method_value = method_object(method);
    dfu_object *receiver_value = managed_object(receiver);
    void *result;
    (void)env;
    va_copy(copy, arguments);
    result = dispatch_object_call(receiver, method_value, &copy);
    va_end(copy);
    jni_diag_display_contract(
        "CallObjectMethodV", receiver_value ? receiver_value->class_name : NULL,
        method_value ? method_value->name : NULL,
        method_value ? method_value->signature : NULL,
        managed_object(result) ? managed_object(result)->class_name : NULL, 0, 0);
    return result;
}

static void *j_call_object_method_a(void *env, void *receiver, void *method,
                                    const void *arguments)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    dfu_object *method_value = method_object(method);
    dfu_object *receiver_value = managed_object(receiver);
    void *result;
    (void)env;
    result = dispatch_object_call_values(receiver, method_value,
                                         (const dfu_jvalue *)arguments);
    jni_diag_display_contract(
        "CallObjectMethodA", receiver_value ? receiver_value->class_name : NULL,
        method_value ? method_value->name : NULL,
        method_value ? method_value->signature : NULL,
        managed_object(result) ? managed_object(result)->class_name : NULL, 0, 0);
    return result;
}

static unsigned char j_call_boolean_method(void *env, void *receiver,
                                           void *method, ...)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    dfu_object *method_value = method_object(method);
    va_list arguments;
    (void)env;
    jni_diag_method_call("CallBooleanMethod", method_value);
    va_start(arguments, method);
    unsigned char result = dispatch_boolean_call(receiver, method_value,
                                                 &arguments);
    va_end(arguments);
    return result;
}

static unsigned char j_call_boolean_method_v(void *env, void *receiver,
                                              void *method, va_list arguments)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    va_list copy;
    (void)env;
    va_copy(copy, arguments);
    unsigned char result = dispatch_boolean_call(receiver, method_object(method),
                                                 &copy);
    va_end(copy);
    return result;
}

static unsigned char j_call_boolean_method_a(void *env, void *receiver,
                                              void *method,
                                              const void *arguments)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    (void)env;
    return dispatch_boolean_call_values(receiver, method_object(method),
                                        (const dfu_jvalue *)arguments);
}

static void capture_int_method_values(dfu_object *receiver, dfu_object *method,
                                      va_list *arguments,
                                      dfu_jvalue values[3])
{
    if (!receiver || !object_has_class(receiver, "java/io/InputStream") ||
        !method || !method->name || strcmp(method->name, "read") != 0 ||
        !method->signature || !arguments)
        return;
    if (strcmp(method->signature, "([BII)I") == 0) {
        values[0].l = va_arg(*arguments, void *);
        values[1].i = va_arg(*arguments, int);
        values[2].i = va_arg(*arguments, int);
    } else if (strcmp(method->signature, "([B)I") == 0) {
        values[0].l = va_arg(*arguments, void *);
    }
}

static int32_t j_call_int_method(void *env, void *receiver, void *method, ...)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    va_list arguments;
    dfu_jvalue values[3] = { 0 };
    dfu_object *method_value = method_object(method);
    dfu_object *receiver_value = managed_object(receiver);
    int32_t result;
    (void)env;
    jni_diag_method_call("CallIntMethod", method_value);
    va_start(arguments, method);
    capture_int_method_values(receiver_value, method_value, &arguments, values);
    va_end(arguments);
    result = dispatch_int_instance_values(receiver, method_value, values);
    jni_diag_display_contract(
        "CallIntMethod", receiver_value ? receiver_value->class_name : NULL,
        method_value ? method_value->name : NULL,
        method_value ? method_value->signature : NULL, NULL, 1, result);
    return result;
}

static int32_t j_call_int_method_v(void *env, void *receiver, void *method,
                                   va_list arguments)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    va_list copy;
    dfu_jvalue values[3] = { 0 };
    dfu_object *method_value = method_object(method);
    dfu_object *receiver_value = managed_object(receiver);
    int32_t result;
    (void)env;
    jni_diag_method_call("CallIntMethodV", method_value);
    va_copy(copy, arguments);
    capture_int_method_values(receiver_value, method_value, &copy, values);
    va_end(copy);
    result = dispatch_int_instance_values(receiver, method_value, values);
    jni_diag_display_contract(
        "CallIntMethodV", receiver_value ? receiver_value->class_name : NULL,
        method_value ? method_value->name : NULL,
        method_value ? method_value->signature : NULL, NULL, 1, result);
    return result;
}

static int32_t j_call_int_method_a(void *env, void *receiver, void *method,
                                   const void *arguments)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    dfu_object *method_value = method_object(method);
    dfu_object *receiver_value = managed_object(receiver);
    int32_t result;
    (void)env;
    jni_diag_method_call("CallIntMethodA", method_value);
    result = dispatch_int_instance_values(
        receiver, method_value, (const dfu_jvalue *)arguments);
    jni_diag_display_contract(
        "CallIntMethodA", receiver_value ? receiver_value->class_name : NULL,
        method_value ? method_value->name : NULL,
        method_value ? method_value->signature : NULL, NULL, 1, result);
    return result;
}

static int64_t j_call_long_method(void *env, void *receiver, void *method, ...)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    dfu_object *method_value = method_object(method);
    (void)env;
    jni_diag_method_call("CallLongMethod", method_value);
    return dispatch_long_instance(receiver, method_value);
}

static int64_t j_call_long_method_v(void *env, void *receiver, void *method,
                                    va_list arguments)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    (void)arguments;
    return j_call_long_method(env, receiver, method);
}

static int64_t j_call_long_method_a(void *env, void *receiver, void *method,
                                    const void *arguments)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    (void)env;
    (void)arguments;
    return dispatch_long_instance(receiver, method_object(method));
}

static float j_call_float_method(void *env, void *receiver, void *method, ...)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    va_list arguments;
    dfu_jvalue values[3] = { 0 };
    dfu_object *method_value = method_object(method);
    (void)env;
    va_start(arguments, method);
    if (method_value && method_value->signature &&
        (strcmp(method_value->signature, "(I)F") == 0 ||
         strcmp(method_value->signature, "(II)F") == 0 ||
         strcmp(method_value->signature, "(III)F") == 0)) {
        values[0].i = va_arg(arguments, int);
        if (strcmp(method_value->signature, "(II)F") == 0)
            values[1].i = va_arg(arguments, int);
        else if (strcmp(method_value->signature, "(III)F") == 0) {
            values[1].i = va_arg(arguments, int);
            values[2].i = va_arg(arguments, int);
        }
    }
    va_end(arguments);
    return dispatch_float_instance_values(receiver, method_value, values);
}

static float j_call_float_method_v(void *env, void *receiver, void *method,
                                   va_list arguments)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    dfu_jvalue values[3] = { 0 };
    dfu_object *method_value = method_object(method);
    (void)env;
    if (method_value && method_value->signature &&
        (strcmp(method_value->signature, "(I)F") == 0 ||
         strcmp(method_value->signature, "(II)F") == 0 ||
         strcmp(method_value->signature, "(III)F") == 0)) {
        values[0].i = va_arg(arguments, int);
        if (strcmp(method_value->signature, "(II)F") == 0)
            values[1].i = va_arg(arguments, int);
        else if (strcmp(method_value->signature, "(III)F") == 0) {
            values[1].i = va_arg(arguments, int);
            values[2].i = va_arg(arguments, int);
        }
    }
    return dispatch_float_instance_values(receiver, method_value, values);
}

static float j_call_float_method_a(void *env, void *receiver, void *method,
                                   const void *arguments)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    (void)env;
    return dispatch_float_instance_values(receiver, method_object(method),
                                           (const dfu_jvalue *)arguments);
}

static void j_call_void_method(void *env, void *receiver, void *method, ...)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    dfu_object *method_value = method_object(method);
    va_list arguments;
    dfu_jvalue values[1] = { 0 };
    (void)env;
    jni_diag_method_call("CallVoidMethod", method_value);
    {
        dfu_object *receiver_value = managed_object(receiver);
        jni_diag_display_contract(
            "CallVoidMethod", receiver_value ? receiver_value->class_name : NULL,
            method_value ? method_value->name : NULL,
            method_value ? method_value->signature : NULL, NULL, 0, 0);
    }
    va_start(arguments, method);
    const char *name = method_value ? method_value->name : NULL;
    if (name && (strcmp(name, "postFrameCallback") == 0 ||
                 strcmp(name, "postFrameCallbackDelayed") == 0))
        values[0].l = va_arg(arguments, void *);
    va_end(arguments);
    dispatch_void_call(receiver, method_value, values);
}

static void j_call_void_method_v(void *env, void *receiver, void *method,
                                 va_list arguments)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    dfu_object *method_value = method_object(method);
    va_list copy;
    dfu_jvalue values[1] = { 0 };
    (void)env;
    {
        dfu_object *receiver_value = managed_object(receiver);
        jni_diag_display_contract(
            "CallVoidMethodV", receiver_value ? receiver_value->class_name : NULL,
            method_value ? method_value->name : NULL,
            method_value ? method_value->signature : NULL, NULL, 0, 0);
    }
    const char *name = method_value ? method_value->name : NULL;
    va_copy(copy, arguments);
    if (name && (strcmp(name, "postFrameCallback") == 0 ||
                 strcmp(name, "postFrameCallbackDelayed") == 0))
        values[0].l = va_arg(copy, void *);
    va_end(copy);
    dispatch_void_call(receiver, method_value, values);
}

static void j_call_void_method_a(void *env, void *receiver, void *method,
                                 const void *arguments)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    dfu_object *method_value = method_object(method);
    (void)env;
    {
        dfu_object *receiver_value = managed_object(receiver);
        jni_diag_display_contract(
            "CallVoidMethodA", receiver_value ? receiver_value->class_name : NULL,
            method_value ? method_value->name : NULL,
            method_value ? method_value->signature : NULL, NULL, 0, 0);
    }
    dispatch_void_call(receiver, method_value,
                       (const dfu_jvalue *)arguments);
}

/* Dedicated receipts are opt-in. Retain bounded field identity/caller metadata,
 * never owner values. A truncation marker forbids inferring complete coverage. */
static unsigned field_lookup_diag_count;
static void field_lookup_note(dfu_object *owner, const char *name,
                               const char *signature, int is_static,
                               dfu_object *result, uintptr_t caller)
{
    if (!dfu_diag_is_active()) return;
    unsigned sequence = __atomic_fetch_add(&field_lookup_diag_count, 1, __ATOMIC_RELAXED);
    if (sequence > 512) return;
    if (sequence == 512) { dfu_diag_emit("jni-field-lookup", "truncated=1"); return; }
    char module[32] = "unknown", detail[384];
    uintptr_t offset = 0;
    (void)dfu_diag_classify_pc(caller, module, sizeof(module), &offset);
    (void)snprintf(detail, sizeof(detail),
        "seq=%u tid=%ld caller=%s+0x%" PRIxPTR " class=%s field=%s signature=%s static=%d id=%p",
        sequence, (long)syscall(SYS_gettid), module, offset,
        owner && owner->class_name ? owner->class_name : "?",
        name ? name : "?", signature ? signature : "?", is_static, (void *)result);
    dfu_diag_emit("jni-field-lookup", detail);
}

static void *j_get_field_id(void *env, void *clazz, const char *name,
                            const char *signature)
{
    dfu_object *owner;
    (void)env;
    owner = managed_object(clazz);
    jni_diag_lookup("GetFieldID", owner ? owner->class_name : NULL, name,
                    signature);
    if (!owner || !name || !signature)
        return NULL;
    dfu_object *result = find_field(owner, name, signature, 0);
    field_lookup_note(owner, name, signature, 0, result,
                       (uintptr_t)__builtin_return_address(0));
    return result;
}

static void *j_get_object_field(void *env, void *object, void *field)
{
    (void)env;
    dfu_object *value = managed_object(object);
    dfu_object *field_object = method_object(field);
    if (!value || !field_object || !field_object->name)
        return NULL;
    if (value->class_name &&
        (strcmp(value->class_name, "android/content/pm/ApplicationInfo") == 0 ||
         strcmp(value->class_name, "android/content/pm/PackageInfo") == 0) &&
        strcmp(field_object->name, "versionName") == 0) {
        const char *override = getenv("DFU_ANDROID_VERSION_NAME");
        return dfu_jni_new_string(override && *override ? override : "1.0");
    }
    if (strcmp(field_object->name, "nativeLibraryDir") == 0)
        return new_path_string("native");
    if (strcmp(field_object->name, "sourceDir") == 0)
        return new_path_string("native");
    if (strcmp(field_object->name, "dataDir") == 0)
        return new_path_string("files");
    if (strcmp(field_object->name, "packageName") == 0)
        return new_path_string("package");
    if (strcmp(field_object->name, "mContext") == 0)
        return value;
    return NULL;
}

/* Unity's Android device-workaround probe reads Build.* through the static
 * JNI field API and then passes the returned UTF-8 pointer to libc string
 * functions.  A NULL field is not a safe representation of an unavailable
 * Android property at this boundary: Unity 2022 calls strcasecmp on
 * MANUFACTURER before rendering.  Keep these values adapter-owned and stable,
 * with optional environment overrides for target-specific integration tests.
 * The defaults intentionally identify the Linux port rather than a real
 * handset vendor, so Unity does not select a vendor-specific workaround. */
static const char *dfu_build_string(const char *class_name, const char *name)
{
    const char *environment_name = NULL;
    const char *value = NULL;

    if (!class_name || !name ||
        (strcmp(class_name, "android/os/Build") != 0 &&
         strcmp(class_name, "android/os/Build$VERSION") != 0))
        return NULL;

    if (strcmp(name, "MANUFACTURER") == 0) {
        environment_name = "DFU_ANDROID_MANUFACTURER";
        value = "DFU";
    } else if (strcmp(name, "BRAND") == 0) {
        value = "DFU";
    } else if (strcmp(name, "MODEL") == 0) {
        environment_name = "DFU_ANDROID_MODEL";
        value = "DFU Linux Port";
    } else if (strcmp(name, "PRODUCT") == 0) {
        value = "dfu-linux";
    } else if (strcmp(name, "DEVICE") == 0) {
        value = "linux-aarch64";
    } else if (strcmp(name, "BOARD") == 0 ||
               strcmp(name, "HARDWARE") == 0) {
        value = "linux-aarch64";
    } else if (strcmp(name, "ID") == 0) {
        value = "DFU";
    } else if (strcmp(name, "TYPE") == 0) {
        value = "user";
    } else if (strcmp(name, "TAGS") == 0) {
        value = "release-keys";
    } else if (strcmp(name, "FINGERPRINT") == 0) {
        value = "dfu/linux-aarch64:13/DFU/1:user/release-keys";
    } else if (strcmp(name, "RELEASE") == 0) {
        value = "13";
    } else if (strcmp(name, "CODENAME") == 0) {
        value = "REL";
    } else if (strcmp(name, "INCREMENTAL") == 0) {
        value = "1";
    } else if (strcmp(name, "SERIAL") == 0) {
        value = "unknown";
    } else if (strcmp(name, "HOST") == 0) {
        value = "dfu";
    } else if (strcmp(name, "USER") == 0) {
        value = "dfu";
    } else if (strcmp(name, "DISPLAY") == 0) {
        value = "DFU";
    } else if (strcmp(name, "BOOTLOADER") == 0) {
        value = "unknown";
    }

    if (environment_name) {
        const char *override = getenv(environment_name);
        if (override && *override)
            value = override;
    }
    return value;
}

static void *j_get_static_build_field(dfu_object *class_object,
                                       dfu_object *field_object)
{
    const char *value;
    if (!class_object || class_object->kind != DFU_OBJECT_CLASS ||
        !field_object || !field_object->name)
        return NULL;
    value = dfu_build_string(class_object->class_name, field_object->name);
    return value ? dfu_jni_new_string(value) : NULL;
}

static int32_t j_get_int_field(void *env, void *object, void *field)
{
    int32_t result = 0;
    dfu_object *value;
    dfu_object *field_object;
    (void)env;
    field_object = method_object(field);
    if (field_object && field_object->name &&
        strcmp(field_object->name, "SDK_INT") == 0)
        result = 33;
    value = managed_object(object);
    if (value && value->class_name &&
        strcmp(value->class_name, "android/content/pm/ApplicationInfo") == 0 &&
        field_object && field_object->name &&
        strcmp(field_object->name, "versionCode") == 0)
        result = 1;
    if (value && object_has_class(value, "android/util/DisplayMetrics") &&
        field_object && field_object->name) {
        int width = 640;
        int height = 480;
        dfu_android_display_get_size(&width, &height);
        if (strcmp(field_object->name, "widthPixels") == 0)
            result = width;
        else if (strcmp(field_object->name, "heightPixels") == 0)
            result = height;
        else if (strcmp(field_object->name, "densityDpi") == 0)
            result = 160;
    }
    jni_diag_display_contract(
        "GetIntField", value ? value->class_name : NULL,
        field_object ? field_object->name : NULL,
        field_object ? field_object->signature : NULL, NULL, 1, result);
    return result;
}

static float j_get_float_field(void *env, void *object, void *field)
{
    dfu_object *value;
    dfu_object *field_object;
    float result = 0.0f;
    (void)env;
    field_object = method_object(field);
    value = managed_object(object);
    if (value && object_has_class(value, "android/util/DisplayMetrics") &&
        field_object && field_object->name) {
        if (strcmp(field_object->name, "density") == 0 ||
            strcmp(field_object->name, "scaledDensity") == 0)
            result = 1.0f;
        else if (strcmp(field_object->name, "xdpi") == 0 ||
                 strcmp(field_object->name, "ydpi") == 0)
            result = 160.0f;
    }
    jni_diag_display_contract(
        "GetFloatField", value ? value->class_name : NULL,
        field_object ? field_object->name : NULL,
        field_object ? field_object->signature : NULL, NULL, 1,
        (int64_t)result);
    return result;
}

static unsigned char j_get_boolean_field(void *env, void *object,
                                         void *field)
{
    (void)env;
    (void)object;
    (void)field;
    return 0;
}

static int32_t j_set_int_field(void *env, void *object, void *field,
                               int32_t value)
{
    (void)env;
    (void)object;
    (void)field;
    (void)value;
    return 0;
}

static int32_t j_get_array_length(void *env, void *array)
{
    (void)env;
    dfu_object *value = managed_object(array);
    if (!value)
        return 0;
    if (value->kind == DFU_OBJECT_OBJECT_ARRAY)
        return value->object_count > INT32_MAX ? INT32_MAX
                                               : (int32_t)value->object_count;
    if (value->kind == DFU_OBJECT_BYTE_ARRAY ||
        value->kind == DFU_OBJECT_INT_ARRAY)
        return value->array_length > INT32_MAX ? INT32_MAX
                                               : (int32_t)value->array_length;
    return 0;
}

static void *j_new_object_array(void *env, int32_t length, void *element_class,
                                void *initial_element)
{
    (void)env;
    (void)element_class;
    if (length < 0)
        return NULL;
    dfu_object *array = new_object_array_internal((size_t)length, 0);
    if (!array)
        return NULL;
    dfu_object *initial = managed_object(initial_element);
    for (int32_t index = 0; index < length; ++index)
        (void)object_array_set(array, (size_t)index, initial);
    return array;
}

static void *j_get_object_array_element(void *env, void *array, int32_t index)
{
    (void)env;
    dfu_object *value = managed_object(array);
    if (!value || value->kind != DFU_OBJECT_OBJECT_ARRAY || index < 0 ||
        (size_t)index >= value->object_count)
        return NULL;
    return dfu_jni_ref_new_local(value->object_elements[index]);
}

static void j_set_object_array_element(void *env, void *array, int32_t index,
                                       void *element)
{
    (void)env;
    if (index >= 0)
        (void)object_array_set(managed_object(array), (size_t)index,
                               managed_object(element));
}

static void *j_new_byte_array(void *env, int32_t length)
{
    (void)env;
    if (length < 0)
        return NULL;

    dfu_object *array = new_object(DFU_OBJECT_BYTE_ARRAY, 0);
    if (!array)
        return NULL;
    array->class_name = strdup("[B");
    array->array_length = (size_t)length;
    array->array_data = calloc(array->array_length ? array->array_length : 1,
                               sizeof(*array->array_data));
    if (!array->class_name || !array->array_data) {
        discard_unpublished_object(array);
        return NULL;
    }
    return array;
}

static void *j_new_direct_byte_buffer(void *env, void *address,
                                      int64_t capacity)
{
    (void)env;
    if (capacity <= 0 || (uint64_t)capacity > SIZE_MAX)
        return NULL;
    return dfu_jni_new_direct_buffer(address, (size_t)capacity);
}

static void *j_get_direct_buffer_address(void *env, void *buffer)
{
    dfu_object *value = managed_object(buffer);
    (void)env;
    return value && value->kind == DFU_OBJECT_DIRECT_BUFFER
               ? value->direct_data : NULL;
}

static int64_t j_get_direct_buffer_capacity(void *env, void *buffer)
{
    dfu_object *value = managed_object(buffer);
    (void)env;
    if (!value || value->kind != DFU_OBJECT_DIRECT_BUFFER ||
        value->direct_capacity > INT64_MAX)
        return -1;
    return (int64_t)value->direct_capacity;
}

static void *j_get_byte_array_elements(void *env, void *array,
                                       unsigned char *is_copy)
{
    (void)env;
    dfu_object *value = managed_object(array);
    if (is_copy)
        *is_copy = 0;
    if (!value || value->kind != DFU_OBJECT_BYTE_ARRAY)
        return NULL;
    return value->array_data;
}

static void j_release_byte_array_elements(void *env, void *array,
                                          void *elements, int32_t mode)
{
    (void)env;
    (void)array;
    (void)elements;
    (void)mode;
}

static void j_get_byte_array_region(void *env, void *array, int32_t start,
                                    int32_t length, void *buffer)
{
    (void)env;
    dfu_object *value = managed_object(array);
    if (!value || value->kind != DFU_OBJECT_BYTE_ARRAY || !buffer ||
        start < 0 || length < 0 ||
        (size_t)start > value->array_length ||
        (size_t)length > value->array_length - (size_t)start) {
        (void)raise_adapter_exception(&index_out_of_bounds_exception_object,
                                      DFU_INDEX_OUT_OF_BOUNDS_EXCEPTION_CLASS);
        return;
    }
    memcpy(buffer, value->array_data + start, (size_t)length);
}

static void j_set_byte_array_region(void *env, void *array, int32_t start,
                                    int32_t length, const void *buffer)
{
    (void)env;
    dfu_object *value = managed_object(array);
    if (!value || value->kind != DFU_OBJECT_BYTE_ARRAY || !buffer ||
        start < 0 || length < 0 ||
        (size_t)start > value->array_length ||
        (size_t)length > value->array_length - (size_t)start) {
        (void)raise_adapter_exception(&index_out_of_bounds_exception_object,
                                      DFU_INDEX_OUT_OF_BOUNDS_EXCEPTION_CLASS);
        return;
    }
    memcpy(value->array_data + start, buffer, (size_t)length);
}

static void *j_new_int_array(void *env, int32_t length)
{
    (void)env;
    if (length < 0)
        return NULL;
    return new_int_array_internal((size_t)length, 0);
}

static int32_t *j_get_int_array_elements(void *env, void *array,
                                         unsigned char *is_copy)
{
    dfu_object *value;
    char detail[192];
    (void)env;
    if (is_copy)
        *is_copy = 0;
    value = managed_object(array);
    if (!value || value->kind != DFU_OBJECT_INT_ARRAY) {
        input_contract_diag("input-device-array",
                            "op=GetIntArrayElements kind=int valid=0 result=NULL");
        return NULL;
    }
    (void)snprintf(detail, sizeof(detail),
                   "op=GetIntArrayElements kind=int length=%zu valid=1 result=non-null",
                   value->array_length);
    input_contract_diag("input-device-array", detail);
    return value->int_array;
}

static void j_release_int_array_elements(void *env, void *array,
                                         int32_t *elements, int32_t mode)
{
    (void)env;
    (void)array;
    (void)elements;
    (void)mode;
}

static void j_get_int_array_region(void *env, void *array, int32_t start,
                                   int32_t length, int32_t *buffer)
{
    dfu_object *value;
    (void)env;
    value = managed_object(array);
    if (!value || value->kind != DFU_OBJECT_INT_ARRAY || !buffer ||
        start < 0 || length < 0 ||
        (size_t)start > value->array_length ||
        (size_t)length > value->array_length - (size_t)start) {
        (void)raise_adapter_exception(&index_out_of_bounds_exception_object,
                                      DFU_INDEX_OUT_OF_BOUNDS_EXCEPTION_CLASS);
        return;
    }
    memcpy(buffer, value->int_array + start,
           (size_t)length * sizeof(*value->int_array));
}

static void j_set_int_array_region(void *env, void *array, int32_t start,
                                   int32_t length, const int32_t *buffer)
{
    dfu_object *value;
    (void)env;
    value = managed_object(array);
    if (!value || value->kind != DFU_OBJECT_INT_ARRAY || !buffer ||
        start < 0 || length < 0 ||
        (size_t)start > value->array_length ||
        (size_t)length > value->array_length - (size_t)start) {
        (void)raise_adapter_exception(&index_out_of_bounds_exception_object,
                                      DFU_INDEX_OUT_OF_BOUNDS_EXCEPTION_CLASS);
        return;
    }
    memcpy(value->int_array + start, buffer,
           (size_t)length * sizeof(*value->int_array));
}

static unsigned char j_is_instance_of(void *env, void *object, void *clazz)
{
    (void)env;
    dfu_object *value = managed_object(object);
    dfu_object *class_object = managed_object(clazz);
    if (!value || !class_object || !class_object->class_name)
        return 0;
    if (value->input_kind == DFU_INPUT_KEY_EVENT ||
        value->input_kind == DFU_INPUT_MOTION_EVENT) {
        if (strcmp(class_object->class_name, "android/view/InputEvent") == 0)
            return 1;
    }
    if (value->input_kind == DFU_INPUT_DEVICE &&
        strcmp(class_object->class_name, "android/view/InputDevice") == 0)
        return 1;
    if (value->input_kind == DFU_INPUT_MOTION_RANGE &&
        strcmp(class_object->class_name,
               "android/view/InputDevice$MotionRange") == 0)
        return 1;
    if (value->input_kind == DFU_INPUT_MOTION_RANGE_LIST &&
        strcmp(class_object->class_name, "java/util/List") == 0)
        return 1;
    if (value->input_kind == DFU_INPUT_MOTION_RANGE_ITERATOR &&
        strcmp(class_object->class_name, "java/util/Iterator") == 0)
        return 1;
    /* FileNotFoundException extends IOException on Android.  The audited owner
     * path classifies an AssetManager.open failure by the IOException type, so
     * reporting the distinct class alone would escape that check.  This states
     * the real hierarchy for the one adapter class with a distinct platform
     * type. */
    if (value->class_name &&
        strcmp(value->class_name, DFU_FILE_NOT_FOUND_EXCEPTION_CLASS) == 0 &&
        strcmp(class_object->class_name, DFU_IO_EXCEPTION_CLASS) == 0)
        return 1;
    if (value->class_name && class_object->class_name) {
        /* Minimal type hierarchy for the adapter's own throwables. Without it
         * IsInstanceOf(x, Object/Throwable/Exception) answered 0 for every
         * adapter exception and a guest classifying a throwable by its base
         * type drew the wrong conclusion. */
        if (strcmp(class_object->class_name, "java/lang/Object") == 0)
            return 1;
        if (strcmp(class_object->class_name, "java/lang/Throwable") == 0 ||
            strcmp(class_object->class_name, "java/lang/Exception") == 0) {
            size_t length = strlen(value->class_name);
            if (length >= 9 &&
                (strcmp(value->class_name + length - 9, "Exception") == 0 ||
                 (length >= 5 &&
                  strcmp(value->class_name + length - 5, "Error") == 0)))
                return 1;
        }
    }
    return value->class_name &&
                   strcmp(value->class_name, class_object->class_name) == 0
               ? 1
               : 0;
}

static void *j_get_superclass(void *env, void *clazz)
{
    dfu_object *class_object = managed_object(clazz);
    (void)env;
    if (class_object && class_object->class_name) {
        /* java/lang/Object has no superclass, and walking a Throwable chain
         * must land on the real parent rather than Object at every step. */
        if (strcmp(class_object->class_name, "java/lang/Object") == 0)
            return NULL;
        if (strcmp(class_object->class_name, DFU_FILE_NOT_FOUND_EXCEPTION_CLASS) == 0)
            return find_class(DFU_IO_EXCEPTION_CLASS);
        if (strcmp(class_object->class_name, DFU_IO_EXCEPTION_CLASS) == 0)
            return find_class("java/lang/Exception");
        if (strcmp(class_object->class_name, "java/lang/Exception") == 0)
            return find_class("java/lang/Throwable");
        if (strcmp(class_object->class_name, "java/lang/Throwable") == 0)
            return find_class("java/lang/Object");
    }
    return find_class("java/lang/Object");
}

static int32_t j_ensure_local_capacity(void *env, int32_t capacity)
{
    (void)env;
    return capacity >= 0 ? 0 : -1;
}

static void *j_from_reflected_method(void *env, void *method)
{
    (void)env;
    return method_object(method);
}

static unsigned int j_absent_slot_hits;
static unsigned int j_absent_slot_reports;

size_t dfu_jni_absent_slot_hits(void)
{
    return __atomic_load_n(&j_absent_slot_hits, __ATOMIC_RELAXED);
}

/* An absent slot used to be an unobservable zero: an unsupported Android API
 * looked like a working method.  Count every hit and report the first few call
 * sites.  The stub ABI carries no slot index, so the receipt gives the guest
 * caller; the vtable load at that address identifies the slot. */
__attribute__((noinline)) static uintptr_t j_unimplemented(void)
{
    void *caller = __builtin_return_address(0);
    unsigned int hits =
        __atomic_add_fetch(&j_absent_slot_hits, 1u, __ATOMIC_RELAXED);
    if (hits == 1 || (hits & 0x3ffu) == 0u) {
        char detail[128];
        __atomic_add_fetch(&j_absent_slot_reports, 1u, __ATOMIC_RELAXED);
        (void)snprintf(detail, sizeof(detail), "caller=%p hits=%u", caller,
                       hits);
        dfu_diag_emit("jni-absent-slot", detail);
    }
    return 0;
}

/* Double-returning slots are called through a function pointer typed
 * double(*)(...).  A stub returning uintptr_t leaves d0 undefined, so the guest
 * reads whatever the previous call left there. */
static double j_unimplemented_double(void)
{
    (void)j_unimplemented();
    return 0.0;
}

static void *j_get_static_method_id(void *env, void *clazz, const char *name,
                                    const char *signature)
{
    dfu_object *object = managed_object(clazz);
    jni_diag_lookup("GetStaticMethodID", object ? object->class_name : NULL,
                    name, signature);
    return j_get_method_id(env, clazz, name, signature);
}

static void *j_get_static_field_id(void *env, void *clazz, const char *name,
                                   const char *signature)
{
    (void)env;
    dfu_object *owner = managed_object(clazz);
    jni_diag_lookup("GetStaticFieldID", owner ? owner->class_name : NULL,
                    name, signature);
    dfu_object *result = find_field(owner, name, signature, 1);
    field_lookup_note(owner, name, signature, 1, result,
                       (uintptr_t)__builtin_return_address(0));
    return result;
}

static void *j_call_static_object_method(void *env, void *clazz, void *method,
                                         ...)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    va_list arguments;
    va_start(arguments, method);
    dfu_jvalue values[4] = { 0 };
    dfu_object *method_value = method_object(method);
    const char *name = method_value ? method_value->name : NULL;
    if (name && strcmp(name, "newInterfaceProxy") == 0) {
        values[0].j = va_arg(arguments, int64_t);
        values[1].l = va_arg(arguments, void *);
    } else if (name && strcmp(name, "getConstructorID") == 0) {
        values[0].l = va_arg(arguments, void *);
        values[1].l = va_arg(arguments, void *);
    } else if (name && (strcmp(name, "getMethodID") == 0 ||
                        strcmp(name, "getFieldID") == 0)) {
        values[0].l = va_arg(arguments, void *);
        values[1].l = va_arg(arguments, void *);
        values[2].l = va_arg(arguments, void *);
        values[3].i = va_arg(arguments, int);
    } else if (name && strcmp(name, "newProxyInstance") == 0) {
        values[0].l = va_arg(arguments, void *);
        values[1].j = va_arg(arguments, int64_t);
        values[2].l = va_arg(arguments, void *);
    } else if (is_motion_event_obtain_method(method_value)) {
        values[0].l = va_arg(arguments, void *);
    } else if (is_input_device_get_device_method(method_value)) {
        values[0].i = va_arg(arguments, int);
    }
    (void)env;
    jni_diag_method_call("CallStaticObjectMethod", method_value);
    void *result = dispatch_static_object_call_values(
        clazz, method_value, values);
    input_device_call_diag("CallStaticObjectMethod", clazz, method_value,
                           is_input_device_get_device_method(method_value)
                               ? values[0].i
                               : -1,
                           result);
    va_end(arguments);
    return result;
}

static void *j_call_static_object_method_v(void *env, void *clazz,
                                           void *method, va_list arguments)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    va_list copy;
    va_copy(copy, arguments);
    dfu_jvalue values[4] = { 0 };
    dfu_object *method_value = method_object(method);
    const char *name = method_value ? method_value->name : NULL;
    if (name && strcmp(name, "newInterfaceProxy") == 0) {
        values[0].j = va_arg(copy, int64_t);
        values[1].l = va_arg(copy, void *);
    } else if (name && strcmp(name, "getConstructorID") == 0) {
        values[0].l = va_arg(copy, void *);
        values[1].l = va_arg(copy, void *);
    } else if (name && (strcmp(name, "getMethodID") == 0 ||
                        strcmp(name, "getFieldID") == 0)) {
        values[0].l = va_arg(copy, void *);
        values[1].l = va_arg(copy, void *);
        values[2].l = va_arg(copy, void *);
        values[3].i = va_arg(copy, int);
    } else if (name && strcmp(name, "newProxyInstance") == 0) {
        values[0].l = va_arg(copy, void *);
        values[1].j = va_arg(copy, int64_t);
        values[2].l = va_arg(copy, void *);
    } else if (is_motion_event_obtain_method(method_value)) {
        values[0].l = va_arg(copy, void *);
    } else if (is_input_device_get_device_method(method_value)) {
        values[0].i = va_arg(copy, int);
    }
    va_end(copy);
    (void)env;
    jni_diag_method_call("CallStaticObjectMethodV", method_value);
    void *result = dispatch_static_object_call_values(clazz, method_value,
                                                       values);
    input_device_call_diag("CallStaticObjectMethodV", clazz, method_value,
                           is_input_device_get_device_method(method_value)
                               ? values[0].i
                               : -1,
                           result);
    return result;
}

static void *j_call_static_object_method_a(void *env, void *clazz,
                                           void *method,
                                           const void *arguments)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    (void)env;
    dfu_object *method_value = method_object(method);
    const dfu_jvalue *values = (const dfu_jvalue *)arguments;
    jni_diag_method_call("CallStaticObjectMethodA", method_value);
    void *result = dispatch_static_object_call_values(clazz, method_value,
                                                       values);
    input_device_call_diag("CallStaticObjectMethodA", clazz, method_value,
                           is_input_device_get_device_method(method_value) &&
                                   values
                               ? values[0].i
                               : -1,
                           result);
    return result;
}

static unsigned char j_call_static_boolean_method(void *env, void *clazz,
                                                  void *method, ...)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    (void)env;
    (void)clazz;
    return dispatch_boolean_call_values(clazz, method_object(method), NULL);
}

static unsigned char j_call_static_boolean_method_v(void *env, void *clazz,
                                                    void *method,
                                                    va_list arguments)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    (void)env;
    (void)arguments;
    return dispatch_boolean_call_values(clazz, method_object(method), NULL);
}

static unsigned char j_call_static_boolean_method_a(void *env, void *clazz,
                                                    void *method,
                                                    const void *arguments)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    (void)env;
    (void)arguments;
    return dispatch_boolean_call_values(clazz, method_object(method), NULL);
}

static int32_t j_call_static_int_method(void *env, void *clazz, void *method,
                                        ...)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    (void)env;
    (void)clazz;
    return dispatch_int_call(method_object(method));
}

static int32_t j_call_static_int_method_v(void *env, void *clazz, void *method,
                                          va_list arguments)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    (void)arguments;
    return j_call_static_int_method(env, clazz, method);
}

static int32_t j_call_static_int_method_a(void *env, void *clazz, void *method,
                                          const void *arguments)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    (void)arguments;
    return j_call_static_int_method(env, clazz, method);
}

static int64_t j_call_static_long_method(void *env, void *clazz, void *method,
                                         ...)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    (void)env;
    (void)clazz;
    return dispatch_long_call(method_object(method));
}

static int64_t j_call_static_long_method_v(void *env, void *clazz,
                                           void *method, va_list arguments)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    (void)arguments;
    return j_call_static_long_method(env, clazz, method);
}

static int64_t j_call_static_long_method_a(void *env, void *clazz,
                                           void *method,
                                           const void *arguments)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    (void)arguments;
    return j_call_static_long_method(env, clazz, method);
}

static float j_call_static_float_method(void *env, void *clazz, void *method,
                                        ...)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    (void)env;
    return dispatch_float_instance(clazz, method_object(method));
}

static float j_call_static_float_method_v(void *env, void *clazz, void *method,
                                          va_list arguments)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    (void)arguments;
    return j_call_static_float_method(env, clazz, method);
}

static float j_call_static_float_method_a(void *env, void *clazz, void *method,
                                          const void *arguments)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    (void)arguments;
    return j_call_static_float_method(env, clazz, method);
}

static void dispatch_static_void_call_values(void *clazz, dfu_object *method,
                                             const dfu_jvalue *arguments)
{
    dfu_object *class_object = managed_object(clazz);
    const char *name = method ? method->name : NULL;
    if (!class_object || !class_object->class_name || !name)
        return;
    if (strcmp(class_object->class_name, "android/os/Process") == 0) {
        if (process_priority_method(method))
            dispatch_android_process_set_thread_priority(arguments);
        return;
    }
    if (strcmp(class_object->class_name,
               "com/yasirkula/unity/NativeFilePicker") != 0)
        return;
    if (strcmp(name, "RequestPermission") == 0 ||
        strcmp(name, "PickFiles") == 0)
        dispatch_native_file_picker(name, arguments);
}

static void j_call_static_void_method(void *env, void *clazz, void *method,
                                      ...)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    dfu_object *method_value = method_object(method);
    va_list arguments;
    dfu_jvalue values[6] = { 0 };
    const char *name = method_value ? method_value->name : NULL;
    (void)env;
    va_start(arguments, method);
    if (process_priority_method(method_value)) {
        values[0].i = va_arg(arguments, int);
        values[1].i = va_arg(arguments, int);
    } else if (name && strcmp(name, "RequestPermission") == 0) {
        values[0].l = va_arg(arguments, void *);
        values[1].l = va_arg(arguments, void *);
        values[2].i = va_arg(arguments, int);
    } else if (name && strcmp(name, "PickFiles") == 0) {
        values[0].l = va_arg(arguments, void *);
        values[1].l = va_arg(arguments, void *);
        values[2].i = va_arg(arguments, int);
        values[3].l = va_arg(arguments, void *);
        values[4].l = va_arg(arguments, void *);
        values[5].l = va_arg(arguments, void *);
    }
    va_end(arguments);
    dispatch_static_void_call_values(clazz, method_value, values);
}

static void j_call_static_void_method_v(void *env, void *clazz, void *method,
                                        va_list arguments)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    dfu_object *method_value = method_object(method);
    dfu_jvalue values[6] = { 0 };
    const char *name = method_value ? method_value->name : NULL;
    (void)env;
    if (process_priority_method(method_value)) {
        values[0].i = va_arg(arguments, int);
        values[1].i = va_arg(arguments, int);
    } else if (name && strcmp(name, "RequestPermission") == 0) {
        values[0].l = va_arg(arguments, void *);
        values[1].l = va_arg(arguments, void *);
        values[2].i = va_arg(arguments, int);
    } else if (name && strcmp(name, "PickFiles") == 0) {
        values[0].l = va_arg(arguments, void *);
        values[1].l = va_arg(arguments, void *);
        values[2].i = va_arg(arguments, int);
        values[3].l = va_arg(arguments, void *);
        values[4].l = va_arg(arguments, void *);
        values[5].l = va_arg(arguments, void *);
    }
    dispatch_static_void_call_values(clazz, method_value, values);
}

static void j_call_static_void_method_a(void *env, void *clazz, void *method,
                                        const void *arguments)
{
    DFU_TRACE_SCOPE(jni_call_timing, DFU_TRACE_JNI_CALL);
    (void)env;
    dispatch_static_void_call_values(clazz, method_object(method),
                                     (const dfu_jvalue *)arguments);
}

static void *j_get_static_object_field(void *env, void *clazz, void *field)
{
    dfu_object *class_object = managed_object(clazz);
    dfu_object *field_object = method_object(field);
    void *build_value = j_get_static_build_field(class_object, field_object);
    if (build_value)
        return build_value;
    return j_get_object_field(env, clazz, field);
}

static int32_t j_get_static_int_field(void *env, void *clazz, void *field)
{
    return j_get_int_field(env, clazz, field);
}

static unsigned char j_get_static_boolean_field(void *env, void *clazz,
                                                void *field)
{
    return j_get_boolean_field(env, clazz, field);
}

static void j_set_static_int_field(void *env, void *clazz, void *field,
                                   int32_t value)
{
    (void)j_set_int_field(env, clazz, field, value);
}

static int32_t j_register_natives(void *env, void *clazz,
                                  const dfu_jni_native_method *methods,
                                  int32_t count)
{
    (void)env;
    clazz = managed_object(clazz);
    dfu_diag_set_last_operation("JNI.RegisterNatives");
    if (!clazz || !methods || count < 0 ||
        (size_t)count > DFU_JNI_NATIVE_MAX)
        return -1;
    pthread_mutex_lock(&native_lock);
    for (int32_t index = 0; index < count; ++index) {
        if (!methods[index].name || !methods[index].signature ||
            !methods[index].function || native_count >= DFU_JNI_NATIVE_MAX) {
            pthread_mutex_unlock(&native_lock);
            return -1;
        }
        dfu_native_entry *entry = &natives[native_count++];
        entry->owner = clazz;
        entry->name = strdup(methods[index].name);
        entry->signature = strdup(methods[index].signature);
        entry->function = methods[index].function;
        if (!entry->name || !entry->signature) {
            free(entry->name);
            free(entry->signature);
            memset(entry, 0, sizeof(*entry));
            native_count--;
            pthread_mutex_unlock(&native_lock);
            return -1;
        }
    }
    pthread_mutex_unlock(&native_lock);
    return 0;
}

static int32_t j_unregister_natives(void *env, void *clazz)
{
    (void)env;
    clazz = managed_object(clazz);
    pthread_mutex_lock(&native_lock);
    for (size_t index = 0; index < native_count;) {
        if (natives[index].owner != clazz) {
            ++index;
            continue;
        }
        free(natives[index].name);
        free(natives[index].signature);
        natives[index] = natives[--native_count];
    }
    pthread_mutex_unlock(&native_lock);
    return 0;
}

static int32_t j_get_java_vm(void *env, void **out_vm)
{
    (void)env;
    if (!out_vm)
        return -1;
    *out_vm = &vm_table_pointer;
    return 0;
}

static int32_t vm_get_env(void *vm, void **out_env, int32_t version)
{
    (void)vm;
    if (!out_env)
        return -1;
    if (version != DFU_JNI_VERSION && version != 0x00010004 &&
        version != 0x00010002 && version != 0x00010001) {
        *out_env = NULL;
        return -3;
    }
    *out_env = dfu_jni_env();
    return 0;
}

static int32_t vm_attach_current_thread(void *vm, void **out_env, void *args)
{
    (void)vm;
    (void)args;
    if (!out_env)
        return -1;
    *out_env = dfu_jni_env();
    return 0;
}

/* dfu_jni_refs.c: release every local reference the calling thread still owns. */
void dfu_jni_ref_detach_thread(void);

/* Android discards a detached thread's local references with the thread.  A
 * no-op here kept the base frame alive, so a later attach on the same thread
 * resumed a stale chain and objects created on that thread were never freed. */
static int32_t vm_detach_current_thread(void *vm)
{
    (void)vm;
    /* The throwable's global reference outlives a detach unless it is deleted
     * here; the object pointer alone was dropped and the registry entry leaked
     * for the life of the process. */
    if (pending_exception_ref) {
        dfu_jni_ref_delete_global(pending_exception_ref);
        pending_exception_ref = NULL;
    }
    pending_exception = NULL;
    dfu_jni_ref_detach_thread();
    return 0;
}

static void install_slots(void)
{
    for (size_t index = 0; index < DFU_JNI_VTABLE_COUNT; ++index)
        env_table[index] = (void *)j_unimplemented;
    env_table[JNI_GetVersion] = (void *)j_get_version;
    env_table[JNI_Throw] = (void *)j_throw;
    env_table[JNI_FindClass] = (void *)j_find_class;
    env_table[JNI_FromReflectedMethod] = (void *)j_from_reflected_method;
    env_table[JNI_GetMethodID] = (void *)j_get_method_id;
    env_table[JNI_GetStaticMethodID] = (void *)j_get_static_method_id;
    env_table[JNI_GetFieldID] = (void *)j_get_field_id;
    env_table[JNI_GetStaticFieldID] = (void *)j_get_static_field_id;
    env_table[JNI_GetSuperclass] = (void *)j_get_superclass;
    env_table[JNI_IsInstanceOf] = (void *)j_is_instance_of;
    env_table[JNI_EnsureLocalCapacity] = (void *)j_ensure_local_capacity;
    env_table[JNI_AllocObject] = (void *)j_alloc_object;
    env_table[JNI_NewObject] = (void *)j_new_object;
    env_table[JNI_NewObjectV] = (void *)j_new_object_v;
    env_table[JNI_NewObjectA] = (void *)j_new_object_a;
    env_table[JNI_GetObjectClass] = (void *)j_get_object_class;
    env_table[JNI_NewGlobalRef] = (void *)j_new_global_ref;
    env_table[JNI_DeleteGlobalRef] = (void *)j_delete_global_ref;
    env_table[JNI_DeleteLocalRef] = (void *)j_delete_local_ref;
    env_table[JNI_NewLocalRef] = (void *)j_new_local_ref;
    env_table[JNI_IsSameObject] = (void *)j_is_same_object;
    env_table[JNI_PushLocalFrame] = (void *)j_push_local_frame;
    env_table[JNI_PopLocalFrame] = (void *)j_pop_local_frame;
    env_table[JNI_NewString] = (void *)j_new_string;
    env_table[JNI_GetStringLength] = (void *)j_get_string_length;
    env_table[JNI_GetStringChars] = (void *)j_get_string_chars;
    env_table[JNI_GetStringCritical] = (void *)j_get_string_critical;
    env_table[JNI_ReleaseStringCritical] = (void *)j_release_string_critical;
    env_table[JNI_GetPrimitiveArrayCritical] =
        (void *)j_get_primitive_array_critical;
    env_table[JNI_ReleasePrimitiveArrayCritical] =
        (void *)j_release_primitive_array_critical;
    env_table[JNI_NewWeakGlobalRef] = (void *)j_new_global_ref;
    env_table[JNI_DeleteWeakGlobalRef] = (void *)j_delete_global_ref;
    env_table[JNI_ReleaseStringChars] = (void *)j_release_string_chars;
    env_table[JNI_NewStringUTF] = (void *)j_new_string_utf;
    env_table[JNI_GetStringUTFLength] = (void *)j_get_string_utf_length;
    env_table[JNI_GetStringUTFChars] = (void *)j_get_string_utf_chars;
    env_table[JNI_ReleaseStringUTFChars] = (void *)j_release_string_utf_chars;
    env_table[JNI_GetStringRegion] = (void *)j_get_string_region;
    env_table[JNI_GetStringUTFRegion] = (void *)j_get_string_utf_region;
    env_table[JNI_GetArrayLength] = (void *)j_get_array_length;
    env_table[JNI_NewObjectArray] = (void *)j_new_object_array;
    env_table[JNI_GetObjectArrayElement] = (void *)j_get_object_array_element;
    env_table[JNI_SetObjectArrayElement] = (void *)j_set_object_array_element;
    /* Unity's Android string/asset bridge uses the byte-array slots directly
     * (NewByteArray=176, GetByteArrayElements=184, and the matching release
     * and region slots).  Keep this narrow: other primitive array types remain
     * on the safe fallback until an audited caller requires them. */
    env_table[JNI_NewBooleanArray + 1] = (void *)j_new_byte_array;
    env_table[JNI_GetBooleanArrayElements + 1] =
        (void *)j_get_byte_array_elements;
    env_table[JNI_ReleaseBooleanArrayElements + 1] =
        (void *)j_release_byte_array_elements;
    env_table[JNI_GetBooleanArrayRegion + 1] =
        (void *)j_get_byte_array_region;
    env_table[JNI_SetBooleanArrayRegion + 1] =
        (void *)j_set_byte_array_region;
    /* InputDevice.getDeviceIds() returns a small int[] containing the stable
     * virtual controller id.  The JNI primitive-array groups are ordered
     * Boolean, Byte, Char, Short, Int, Long, Float, Double; int is +4. */
    env_table[JNI_NewBooleanArray + 4] = (void *)j_new_int_array;
    env_table[JNI_GetBooleanArrayElements + 4] =
        (void *)j_get_int_array_elements;
    env_table[JNI_ReleaseBooleanArrayElements + 4] =
        (void *)j_release_int_array_elements;
    env_table[JNI_GetBooleanArrayRegion + 4] =
        (void *)j_get_int_array_region;
    env_table[JNI_SetBooleanArrayRegion + 4] =
        (void *)j_set_int_array_region;
    env_table[JNI_RegisterNatives] = (void *)j_register_natives;
    env_table[JNI_UnregisterNatives] = (void *)j_unregister_natives;
    env_table[JNI_GetJavaVM] = (void *)j_get_java_vm;
    env_table[JNI_ExceptionOccurred] = (void *)j_exception_occurred;
    env_table[JNI_ExceptionCheck] = (void *)j_exception_check;
    env_table[JNI_ExceptionClear] = (void *)j_exception_clear;
    env_table[JNI_NewDirectByteBuffer] = (void *)j_new_direct_byte_buffer;
    env_table[JNI_GetDirectBufferAddress] =
        (void *)j_get_direct_buffer_address;
    env_table[JNI_GetDirectBufferCapacity] =
        (void *)j_get_direct_buffer_capacity;

    /* Call<T>Method groups are object, boolean, byte, char, short, int,
     * long, float, double and void, each with plain/V/A forms.  The display
     * contract needs the float group for Display.getRefreshRate(). */
    for (size_t base = JNI_CallObjectMethod; base < JNI_GetFieldID;
         base += 3) {
        size_t group = (base - JNI_CallObjectMethod) / 3;
        void *plain = (void *)j_unimplemented;
        void *variadic = (void *)j_unimplemented;
        void *array = (void *)j_unimplemented;
        if (group == 0) {
            plain = (void *)j_call_object_method;
            variadic = (void *)j_call_object_method_v;
            array = (void *)j_call_object_method_a;
        } else if (group == 1) {
            plain = (void *)j_call_boolean_method;
            variadic = (void *)j_call_boolean_method_v;
            array = (void *)j_call_boolean_method_a;
        } else if (group == 5) {
            plain = (void *)j_call_int_method;
            variadic = (void *)j_call_int_method_v;
            array = (void *)j_call_int_method_a;
        } else if (group == 6) {
            plain = (void *)j_call_long_method;
            variadic = (void *)j_call_long_method_v;
            array = (void *)j_call_long_method_a;
        } else if (group == 7) {
            plain = (void *)j_call_float_method;
            variadic = (void *)j_call_float_method_v;
            array = (void *)j_call_float_method_a;
        } else if (group == 9) {
            plain = (void *)j_call_void_method;
            variadic = (void *)j_call_void_method_v;
            array = (void *)j_call_void_method_a;
        } else if (group == 8) {
            plain = (void *)j_unimplemented_double;
            variadic = (void *)j_unimplemented_double;
            array = (void *)j_unimplemented_double;
        }
        env_table[base] = plain;
        env_table[base + 1] = variadic;
        env_table[base + 2] = array;
    }
    for (size_t base = JNI_CallNonvirtualObjectMethod; base < JNI_GetFieldID;
         base += 3) {
        size_t group = (base - JNI_CallNonvirtualObjectMethod) / 3;
        if (group == 0) {
            env_table[base] = (void *)j_call_object_method;
            env_table[base + 1] = (void *)j_call_object_method_v;
            env_table[base + 2] = (void *)j_call_object_method_a;
        } else if (group == 1) {
            env_table[base] = (void *)j_call_boolean_method;
            env_table[base + 1] = (void *)j_call_boolean_method_v;
            env_table[base + 2] = (void *)j_call_boolean_method_a;
        } else if (group == 5) {
            env_table[base] = (void *)j_call_int_method;
            env_table[base + 1] = (void *)j_call_int_method_v;
            env_table[base + 2] = (void *)j_call_int_method_a;
        } else if (group == 6) {
            env_table[base] = (void *)j_call_long_method;
            env_table[base + 1] = (void *)j_call_long_method_v;
            env_table[base + 2] = (void *)j_call_long_method_a;
        } else if (group == 7) {
            env_table[base] = (void *)j_call_float_method;
            env_table[base + 1] = (void *)j_call_float_method_v;
            env_table[base + 2] = (void *)j_call_float_method_a;
        } else if (group == 9) {
            env_table[base] = (void *)j_call_void_method;
            env_table[base + 1] = (void *)j_call_void_method_v;
            env_table[base + 2] = (void *)j_call_void_method_a;
        } else if (group == 8) {
            env_table[base] = (void *)j_unimplemented_double;
            env_table[base + 1] = (void *)j_unimplemented_double;
            env_table[base + 2] = (void *)j_unimplemented_double;
        }
    }
    for (size_t base = JNI_CallStaticObjectMethod; base < JNI_GetStaticFieldID;
         base += 3) {
        size_t group = (base - JNI_CallStaticObjectMethod) / 3;
        if (group == 0) {
            env_table[base] = (void *)j_call_static_object_method;
            env_table[base + 1] = (void *)j_call_static_object_method_v;
            env_table[base + 2] = (void *)j_call_static_object_method_a;
        } else if (group == 1) {
            env_table[base] = (void *)j_call_static_boolean_method;
            env_table[base + 1] = (void *)j_call_static_boolean_method_v;
            env_table[base + 2] = (void *)j_call_static_boolean_method_a;
        } else if (group == 5) {
            env_table[base] = (void *)j_call_static_int_method;
            env_table[base + 1] = (void *)j_call_static_int_method_v;
            env_table[base + 2] = (void *)j_call_static_int_method_a;
        } else if (group == 6) {
            env_table[base] = (void *)j_call_static_long_method;
            env_table[base + 1] = (void *)j_call_static_long_method_v;
            env_table[base + 2] = (void *)j_call_static_long_method_a;
        } else if (group == 7) {
            env_table[base] = (void *)j_call_static_float_method;
            env_table[base + 1] = (void *)j_call_static_float_method_v;
            env_table[base + 2] = (void *)j_call_static_float_method_a;
        } else if (group == 9) {
            env_table[base] = (void *)j_call_static_void_method;
            env_table[base + 1] = (void *)j_call_static_void_method_v;
            env_table[base + 2] = (void *)j_call_static_void_method_a;
        } else if (group == 8) {
            env_table[base] = (void *)j_unimplemented_double;
            env_table[base + 1] = (void *)j_unimplemented_double;
            env_table[base + 2] = (void *)j_unimplemented_double;
        }
    }
    for (size_t offset = 0; offset < 9; ++offset) {
        env_table[JNI_GetObjectField + offset] =
            offset == 0 ? (void *)j_get_object_field
                        : offset == 1 ? (void *)j_get_boolean_field
                                      : offset == 8
                                            ? (void *)j_unimplemented_double
                                      : offset == 5 ? (void *)j_get_int_field
                                                    : offset == 7
                                                          ? (void *)j_get_float_field
                                                    : (void *)j_unimplemented;
        env_table[JNI_SetObjectField + offset] =
            offset == 5 ? (void *)j_set_int_field : (void *)j_unimplemented;
        env_table[JNI_GetStaticObjectField + offset] =
            offset == 0 ? (void *)j_get_static_object_field
                        : offset == 1 ? (void *)j_get_static_boolean_field
                                      : offset == 8
                                            ? (void *)j_unimplemented_double
                                      : offset == 5
                                            ? (void *)j_get_static_int_field
                                            : (void *)j_unimplemented;
        env_table[JNI_SetStaticObjectField + offset] =
            offset == 5 ? (void *)j_set_static_int_field
                        : (void *)j_unimplemented;
    }

    memset(vm_table, 0, sizeof(vm_table));
    vm_table[3] = (void *)vm_detach_current_thread; /* DestroyJavaVM fallback */
    vm_table[4] = (void *)vm_attach_current_thread;
    vm_table[5] = (void *)vm_detach_current_thread;
    vm_table[6] = (void *)vm_get_env;
    vm_table[7] = (void *)vm_attach_current_thread;
    vm_table_pointer = vm_table;
}

int dfu_jni_init(void)
{
    _Static_assert(JNI_NewStringUTF * sizeof(void *) == 1336,
                   "JNI NewStringUTF slot drift");
    int result = pthread_once(&jni_table_once, install_slots);
    if (result == 0)
        env_table_pointer = env_table;
    return result;
}

void *dfu_jni_env(void)
{
    if (dfu_jni_init() != 0)
        return NULL;
    return &env_table_pointer;
}

void *dfu_jni_vm(void)
{
    return dfu_jni_init() == 0 ? &vm_table_pointer : NULL;
}

void *dfu_jni_find_native(const char *name, const char *signature)
{
    void *result = NULL;
    if (!name || !signature)
        return NULL;
    pthread_mutex_lock(&native_lock);
    for (size_t index = 0; index < native_count; ++index) {
        if (strcmp(natives[index].name, name) == 0 &&
            strcmp(natives[index].signature, signature) == 0) {
            result = natives[index].function;
            break;
        }
    }
    pthread_mutex_unlock(&native_lock);
    return result;
}

void *dfu_jni_find_native_by_name(const char *name)
{
    void *result = NULL;
    if (!name)
        return NULL;
    pthread_mutex_lock(&native_lock);
    for (size_t index = 0; index < native_count; ++index) {
        if (strcmp(natives[index].name, name) == 0) {
            result = natives[index].function;
            break;
        }
    }
    pthread_mutex_unlock(&native_lock);
    return result;
}

void *dfu_jni_find_native_for_class(const char *class_name, const char *name,
                                    const char *signature)
{
    void *result = NULL;
    if (!class_name || !name || !signature)
        return NULL;
    pthread_mutex_lock(&native_lock);
    for (size_t index = 0; index < native_count; ++index) {
        dfu_object *owner = natives[index].owner;
        if (!owner || !owner->class_name ||
            strcmp(owner->class_name, class_name) != 0)
            continue;
        if (strcmp(natives[index].name, name) == 0 &&
            strcmp(natives[index].signature, signature) == 0) {
            result = natives[index].function;
            break;
        }
    }
    pthread_mutex_unlock(&native_lock);
    return result;
}

size_t dfu_jni_registered_native_count(void)
{
    size_t count;
    pthread_mutex_lock(&native_lock);
    count = native_count;
    pthread_mutex_unlock(&native_lock);
    return count;
}
