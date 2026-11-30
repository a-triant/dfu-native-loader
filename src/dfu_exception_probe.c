/* SPDX-License-Identifier: GPL-3.0-or-later */

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "dfu_exception_probe.h"

#include "dfu_diagnostics.h"
#include "dfu_loader.h"

#include <inttypes.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define DFU_EXCEPTION_PROBE_BUILD_ID \
    "cc72326dbdd256d9043b0690a3da85eea77f0cda"
#define DFU_EXCEPTION_PROBE_TARGET_VMA UINT64_C(0x1b95000)
#define DFU_EXCEPTION_PROBE_ARRAY_VMA UINT64_C(0x1be009c)
#define DFU_EXCEPTION_PROBE_UNHANDLED_VMA UINT64_C(0x1c03f48)
#define DFU_EXCEPTION_PROBE_MAX_RECORDS UINT32_C(32)
#define DFU_EXCEPTION_PROBE_MAX_HANDLED UINT32_C(512)
#define DFU_EXCEPTION_PROBE_HANDLED_PER_SECOND UINT32_C(16)
#define DFU_EXCEPTION_PROBE_STACK_WORDS UINT32_C(64)
#define DFU_EXCEPTION_PROBE_FP_RECORDS UINT32_C(8)
#define DFU_EXCEPTION_PROBE_TEXT_SIZE UINT32_C(2048)

#if defined(__aarch64__)

/* Little-endian encodings of:
 *
 *   stp x30, x19, [sp, #-16]!
 *   mov x19, x0
 *
 * These are part of the exact-build guard.  The entry shim in the companion
 * AArch64 assembly source reproduces them after it has restored every
 * caller-saved register it temporarily uses to write the receipt. */
static const unsigned char expected_entry[8] = {
    0xfe, 0x4f, 0xbf, 0xa9, 0xf3, 0x03, 0x00, 0xaa,
};

/* Exact-build encoding of `bl 0x1b95000` at the array-overflow branch. */
static const unsigned char expected_array_entry[4] = {
    0xd9, 0xd3, 0xfe, 0x97,
};

/* Exact-build first instruction of the body reached by both the exported
 * il2cpp_unhandled_exception veneer and direct internal BLs:
 *
 *     sub sp, sp, #0x30
 */
static const unsigned char expected_unhandled_entry[4] = {
    0xff, 0xc3, 0x00, 0xd1,
};

extern void dfu_exception_probe_entry(void);
extern void dfu_exception_probe_array_entry(void);
extern void dfu_exception_probe_unhandled_entry(void);

typedef void (*dfu_il2cpp_format_exception_fn)(void *exception_object,
                                               char *buffer,
                                               int buffer_size);
typedef void *(*dfu_il2cpp_object_get_class_fn)(void *object);
typedef const char *(*dfu_il2cpp_class_get_text_fn)(void *klass);

static dfu_il2cpp_format_exception_fn format_exception;
static dfu_il2cpp_format_exception_fn format_stack_trace;
static dfu_il2cpp_object_get_class_fn object_get_class;
static dfu_il2cpp_class_get_text_fn class_get_name;
static dfu_il2cpp_class_get_text_fn class_get_namespace;
/* Keep the diagnostic recursion guard out of TLS: the loader's exact
 * TPIDR_EL0/guard-pad layout is already physically proven and must not grow
 * merely because this opt-in probe is enabled. The guard therefore names the
 * frame that owns the decode instead of being a bare sticky bit: a decode
 * abandoned by a guest unwind cannot outlive its frame identity, so it can
 * never disable decoding for the rest of the process. */
static volatile uint64_t decoding_owner;

#endif

uintptr_t dfu_exception_probe_continuation;
uintptr_t dfu_exception_probe_array_target;
uintptr_t dfu_exception_probe_array_return;
uintptr_t dfu_exception_probe_unhandled_continuation;

static volatile uint64_t probe_frame;
/* Two independent bounded budgets. Normal handled DFU exceptions cannot
 * consume the small reserved budget that keeps the final unhandled record. */
static volatile uint32_t probe_sequence;
static volatile uint32_t probe_handled_count;
static volatile uint32_t probe_unhandled_count;
/* (monotonic second << 32) | records already emitted in that second. */
static volatile uint64_t probe_rate_window;

int dfu_exception_probe_requested(void)
{
    const char *value = getenv("DFU_EXCEPTION_PROBE");
    return value && strcmp(value, "1") == 0;
}

void dfu_exception_probe_set_frame(uint64_t frame)
{
    __atomic_store_n(&probe_frame, frame, __ATOMIC_RELAXED);
}

/* Called by the AArch64 entry shim while the original guest call frame is
 * still suspended below it.  Keep this routine independent of IL2CPP/JNI: a
 * managed throw path must not re-enter guest code merely to identify its
 * caller. */
/* Stack bounds are cached per thread: pthread_getattr_np reads /proc/self/maps
 * for the main thread, and paying that per exception record is unnecessary
 * when the same thread throws repeatedly. */
static pthread_mutex_t stack_bounds_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t stack_bounds_thread;
static uintptr_t stack_bounds_low, stack_bounds_high;
static int stack_bounds_cached;

static int stack_bounds(uintptr_t *low, uintptr_t *high)
{
    pthread_attr_t attr;
    pthread_t self = pthread_self();
    void *base = NULL;
    size_t size = 0;

    if (!low || !high)
        return 0;
    (void)pthread_mutex_lock(&stack_bounds_lock);
    if (stack_bounds_cached && pthread_equal(stack_bounds_thread, self)) {
        *low = stack_bounds_low;
        *high = stack_bounds_high;
        (void)pthread_mutex_unlock(&stack_bounds_lock);
        return 1;
    }
    (void)pthread_mutex_unlock(&stack_bounds_lock);
    if (pthread_getattr_np(self, &attr) != 0)
        return 0;
    (void)pthread_attr_getstack(&attr, &base, &size);
    (void)pthread_attr_destroy(&attr);
    if (!base || size < sizeof(uintptr_t) ||
        (uintptr_t)base > UINTPTR_MAX - size)
        return 0;
    *low = (uintptr_t)base;
    *high = (uintptr_t)base + size;
    (void)pthread_mutex_lock(&stack_bounds_lock);
    stack_bounds_low = *low;
    stack_bounds_high = *high;
    stack_bounds_thread = self;
    stack_bounds_cached = 1;
    (void)pthread_mutex_unlock(&stack_bounds_lock);
    return 1;
}

static void append_context_pc(char *detail, size_t detail_size, size_t *used,
                              const char *prefix, uintptr_t address)
{
    char module[32] = "unknown";
    uintptr_t module_offset = 0;
    int classified;

    if (!detail || !used || *used >= detail_size)
        return;
    classified = dfu_diag_classify_pc(address, module, sizeof(module),
                                      &module_offset);
    if (classified == 0) {
        (void)snprintf(detail + *used, detail_size - *used,
                       "%s%s+0x%" PRIxPTR, prefix, module, module_offset);
    } else {
        (void)snprintf(detail + *used, detail_size - *used,
                       "%s0x%" PRIxPTR, prefix, address);
    }
    *used = strlen(detail);
}

static void append_stack_context(char *detail, size_t detail_size,
                                 uintptr_t original_sp, uintptr_t original_fp)
{
    uintptr_t low = 0;
    uintptr_t high = 0;
    size_t used;
    unsigned stack_hits = 0;
    unsigned fp_hits = 0;

    if (!detail || detail_size == 0 || !stack_bounds(&low, &high) ||
        original_sp < low || original_sp > high ||
        original_sp > high - sizeof(uintptr_t))
        return;

    used = strlen(detail);
    (void)snprintf(detail + used, detail_size - used, " stack=");
    used = strlen(detail);
    for (uint32_t index = 0; index < DFU_EXCEPTION_PROBE_STACK_WORDS;
         ++index) {
        uintptr_t address;
        uintptr_t value;
        size_t offset;

        if (index > (high - original_sp - sizeof(uintptr_t)) /
                        sizeof(uintptr_t))
            break;
        address = original_sp + (size_t)index * sizeof(uintptr_t);
        memcpy(&value, (const void *)address, sizeof(value));
        if (dfu_diag_classify_pc(value, NULL, 0, NULL) != 0)
            continue;
        offset = strlen(detail);
        (void)snprintf(detail + offset, detail_size - offset,
                       "%s%u=", stack_hits ? "," : "", index);
        offset = strlen(detail);
        append_context_pc(detail, detail_size, &offset, "", value);
        if (++stack_hits >= 12)
            break;
    }
    used = strlen(detail);
    if (!stack_hits)
        (void)snprintf(detail + used, detail_size - used, "none");

    if (original_fp >= low && original_fp <= high &&
        original_fp <= high - 2u * sizeof(uintptr_t)) {
        used = strlen(detail);
        (void)snprintf(detail + used, detail_size - used, " fp=");
        for (uint32_t index = 0; index < DFU_EXCEPTION_PROBE_FP_RECORDS;
             ++index) {
            uintptr_t next_fp;
            uintptr_t return_address;
            size_t offset;

            if (original_fp < low || original_fp > high -
                                      2u * sizeof(uintptr_t))
                break;
            memcpy(&next_fp, (const void *)original_fp, sizeof(next_fp));
            memcpy(&return_address, (const void *)(original_fp +
                                                    sizeof(uintptr_t)),
                   sizeof(return_address));
            if (dfu_diag_classify_pc(return_address, NULL, 0, NULL) == 0) {
                offset = strlen(detail);
                (void)snprintf(detail + offset, detail_size - offset,
                               "%s%u=", fp_hits ? "," : "", index);
                offset = strlen(detail);
                append_context_pc(detail, detail_size, &offset, "",
                                  return_address);
                if (++fp_hits >= 8)
                    break;
            }
            if (next_fp <= original_fp ||
                next_fp > high - 2u * sizeof(uintptr_t) ||
                next_fp - original_fp > (uintptr_t)0x100000u)
                break;
            original_fp = next_fp;
        }
        if (!fp_hits) {
            used = strlen(detail);
            (void)snprintf(detail + used, detail_size - used, "none");
        }
    }
}

/* Handled exceptions are rate-limited before they may consume the larger
 * handled budget, so one burst of ordinary DFU throws cannot exhaust a
 * process-lifetime allowance. The unhandled budget is separate and reserved. */
static int probe_rate_allows(void)
{
    struct timespec now;
    uint64_t second;
    uint64_t current;

    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return 1; /* never let the meter itself suppress evidence */
    second = (uint64_t)now.tv_sec;
    current = __atomic_load_n(&probe_rate_window, __ATOMIC_RELAXED);
    for (;;) {
        uint64_t window_second = current >> 32;
        uint32_t used = (uint32_t)(current & UINT64_C(0xffffffff));
        uint64_t updated;

        if (window_second != second) {
            window_second = second;
            used = 0u;
        }
        if (used >= DFU_EXCEPTION_PROBE_HANDLED_PER_SECOND)
            return 0;
        updated = (window_second << 32) | (uint64_t)(used + 1u);
        if (__atomic_compare_exchange_n(&probe_rate_window, &current, updated, 0,
                                        __ATOMIC_RELAXED, __ATOMIC_RELAXED))
            return 1;
    }
}

static uint32_t next_probe_sequence(int unhandled)
{
    volatile uint32_t *counter =
        unhandled ? &probe_unhandled_count : &probe_handled_count;
    uint32_t limit = unhandled ? DFU_EXCEPTION_PROBE_MAX_RECORDS
                               : DFU_EXCEPTION_PROBE_MAX_HANDLED;

    if (!unhandled && !probe_rate_allows())
        return UINT32_MAX;
    if (__atomic_fetch_add(counter, 1u, __ATOMIC_RELAXED) >= limit)
        return UINT32_MAX;
    return __atomic_fetch_add(&probe_sequence, 1u, __ATOMIC_RELAXED);
}

void dfu_exception_probe_record(uintptr_t exception_object,
                                uintptr_t second_argument,
                                uintptr_t caller_lr,
                                uintptr_t original_sp,
                                uintptr_t original_fp)
{
    uint32_t sequence;
    uintptr_t callsite;
    uintptr_t module_offset = 0;
    uint64_t frame;
    char module[32] = "unknown";
    char detail[768];

    sequence = next_probe_sequence(0);
    if (sequence == UINT32_MAX)
        return;
    callsite = caller_lr >= 4u ? caller_lr - 4u : 0;
    (void)dfu_diag_classify_pc(callsite, module, sizeof(module),
                               &module_offset);
    frame = __atomic_load_n(&probe_frame, __ATOMIC_RELAXED);
    (void)snprintf(detail, sizeof(detail),
                   "sequence=%" PRIu32 " frame=%" PRIu64
                   " exception=%p second=%p caller_lr=%p callsite=%p"
                   " module=%s module_offset=0x%" PRIxPTR,
                   sequence, frame, (void *)exception_object,
                   (void *)second_argument, (void *)caller_lr,
                   (void *)callsite, module, module_offset);
    append_stack_context(detail, sizeof(detail), original_sp, original_fp);
    dfu_diag_emit("managed-exception", detail);
}

void dfu_exception_probe_record_array_overflow(uintptr_t message,
                                               int64_t length,
                                               uintptr_t caller_lr,
                                               uintptr_t original_sp,
                                               uintptr_t original_fp)
{
    uint32_t sequence = next_probe_sequence(0);
    uintptr_t callsite = caller_lr >= 4u ? caller_lr - 4u : 0;
    char module[32] = "unknown";
    uintptr_t module_offset = 0;
    char detail[768];

    if (sequence == UINT32_MAX)
        return;
    (void)dfu_diag_classify_pc(callsite, module, sizeof(module),
                               &module_offset);
    (void)snprintf(detail, sizeof(detail),
                   "sequence=%" PRIu32 " frame=%" PRIu64
                   " message=%p length=%" PRId64 " length_hex=0x%" PRIx64
                   " caller_lr=%p callsite=%p module=%s module_offset=0x%" PRIxPTR,
                   sequence, __atomic_load_n(&probe_frame, __ATOMIC_RELAXED),
                   (void *)message, length, (uint64_t)length,
                   (void *)caller_lr, (void *)callsite, module, module_offset);
    append_stack_context(detail, sizeof(detail), original_sp, original_fp);
    dfu_diag_emit("managed-array-overflow", detail);
}

#if defined(__aarch64__)
static void sanitize_text(char *text, size_t size)
{
    if (!text || size == 0)
        return;
    text[size - 1] = '\0';
    for (size_t index = 0; index < size && text[index] != '\0'; ++index) {
        unsigned char character = (unsigned char)text[index];
        if (character < 0x20u || character == 0x7fu)
            text[index] = ' ';
    }
}

static void append_bounded_text(char *detail, size_t detail_size,
                                const char *key, const char *text,
                                size_t maximum)
{
    size_t used;

    if (!detail || detail_size == 0 || !key || !text)
        return;
    used = strlen(detail);
    if (used >= detail_size)
        return;
    (void)snprintf(detail + used, detail_size - used, " %s=%.*s", key,
                   (int)maximum, text);
}

static void append_exception_type(char *detail, size_t detail_size,
                                  uintptr_t exception_object)
{
    void *klass;
    const char *name;
    const char *namespace_name;
    size_t used;

    if (!detail || detail_size == 0 || !exception_object || !object_get_class ||
        !class_get_name || !class_get_namespace)
        return;
    klass = object_get_class((void *)exception_object);
    if (!klass)
        return;
    name = class_get_name(klass);
    namespace_name = class_get_namespace(klass);
    if (!name || !*name)
        return;
    used = strlen(detail);
    if (used >= detail_size)
        return;
    if (namespace_name && *namespace_name)
        (void)snprintf(detail + used, detail_size - used,
                       " type=%.*s.%.*s", 64, namespace_name, 64, name);
    else
        (void)snprintf(detail + used, detail_size - used,
                       " type=%.*s", 128, name);
}

static int claim_decoding(uint64_t frame)
{
    uint64_t owner = frame + 1u;
    uint64_t current =
        __atomic_load_n(&decoding_owner, __ATOMIC_ACQUIRE);

    for (;;) {
        if (current == owner)
            return 0; /* a decode is already running for this frame */
        if (__atomic_compare_exchange_n(&decoding_owner, &current, owner, 0,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            return 1;
    }
}

static void release_decoding(uint64_t frame)
{
    uint64_t owner = frame + 1u;
    uint64_t expected = owner;

    (void)__atomic_compare_exchange_n(&decoding_owner, &expected, 0u, 0,
                                      __ATOMIC_ACQ_REL, __ATOMIC_RELAXED);
}

static void record_unhandled_decoded(uintptr_t exception_object,
                                     uintptr_t caller_lr,
                                     uintptr_t original_sp,
                                     uintptr_t original_fp)
{
    uint32_t sequence;
    char exception_text[DFU_EXCEPTION_PROBE_TEXT_SIZE];
    char stack_text[DFU_EXCEPTION_PROBE_TEXT_SIZE];
    char detail[4096];
    uint64_t frame;
    uintptr_t callsite;
    uintptr_t module_offset = 0;
    char module[32] = "unknown";

    (void)original_sp;
    (void)original_fp;

    if (!exception_object || !format_exception || !format_stack_trace)
        return;
    /* The claim belongs to the current frame identity. A decode abandoned by
     * a guest unwind therefore cannot leave a sticky rejection behind. */
    frame = __atomic_load_n(&probe_frame, __ATOMIC_RELAXED);
    if (!claim_decoding(frame))
        return;
    sequence = next_probe_sequence(1);
    if (sequence == UINT32_MAX) {
        release_decoding(frame);
        return;
    }
    memset(exception_text, 0, sizeof(exception_text));
    memset(stack_text, 0, sizeof(stack_text));
    format_exception((void *)exception_object, exception_text,
                     (int)sizeof(exception_text) - 1);
    format_stack_trace((void *)exception_object, stack_text,
                       (int)sizeof(stack_text) - 1);
    sanitize_text(exception_text, sizeof(exception_text));
    sanitize_text(stack_text, sizeof(stack_text));

    callsite = caller_lr >= 4u ? caller_lr - 4u : 0;
    (void)dfu_diag_classify_pc(callsite, module, sizeof(module),
                               &module_offset);
    (void)snprintf(detail, sizeof(detail),
                   "sequence=%" PRIu32 " frame=%" PRIu64
                   " exception=%p caller_lr=%p callsite=%p module=%s"
                   " module_offset=0x%" PRIxPTR,
                   sequence, frame,
                   (void *)exception_object, (void *)caller_lr,
                   (void *)callsite, module, module_offset);
    append_exception_type(detail, sizeof(detail), exception_object);
    /* dfu_diag_emit intentionally bounds one receipt line to 1024 bytes.
     * Keep both the exception text and the first managed stack frames in that
     * line; native stack/FP context remains on the existing generic record. */
    append_bounded_text(detail, sizeof(detail), "formatted", exception_text,
                        400);
    append_bounded_text(detail, sizeof(detail), "stack", stack_text, 280);
    dfu_diag_emit("managed-exception-decoded", detail);
    release_decoding(frame);
}
#endif

void dfu_exception_probe_record_unhandled(uintptr_t exception_object,
                                          uintptr_t caller_lr,
                                          uintptr_t original_sp,
                                          uintptr_t original_fp)
{
#if defined(__aarch64__)
    record_unhandled_decoded(exception_object, caller_lr, original_sp,
                             original_fp);
#else
    (void)exception_object;
    (void)caller_lr;
    (void)original_sp;
    (void)original_fp;
#endif
}

#if defined(__aarch64__)
static int module_basename_is_libil2cpp(const char *module_path)
{
    const char *basename;
    if (!module_path)
        return 0;
    basename = strrchr(module_path, '/');
    basename = basename ? basename + 1 : module_path;
    return strcmp(basename, "libil2cpp.so") == 0;
}
#endif

nxloader_result dfu_exception_probe_arm(const char *module_path,
                                        nxloader_module *module)
{
    if (!dfu_exception_probe_requested())
        return NXLOADER_OK;
#if !defined(__aarch64__)
    (void)module_path;
    (void)module;
    dfu_diag_emit("managed-exception-probe", "requested-but-not-aarch64");
    return NXLOADER_EARCH;
#else
    unsigned char *target;
    unsigned char *array_target;
    unsigned char *unhandled_target;
    uintptr_t address;
    nxloader_result result;

    if (!module_basename_is_libil2cpp(module_path) || !module)
        return NXLOADER_EINVAL;
    if (!dfu_file_build_id_matches(module_path,
                                   DFU_EXCEPTION_PROBE_BUILD_ID)) {
        dfu_diag_emit("managed-exception-probe", "build-id-mismatch");
        return NXLOADER_EUNSUPPORTED;
    }
    target = nxloader_module_vma_to_pointer(
        module, DFU_EXCEPTION_PROBE_TARGET_VMA, sizeof(expected_entry));
    if (!target || memcmp(target, expected_entry, sizeof(expected_entry)) != 0) {
        dfu_diag_emit("managed-exception-probe", "entry-guard-failed");
        return NXLOADER_EBOUNDS;
    }
    if ((uintptr_t)target > UINTPTR_MAX - 8u)
        return NXLOADER_EOVERFLOW;
    dfu_exception_probe_continuation = (uintptr_t)target + 8u;
    array_target = nxloader_module_vma_to_pointer(
        module, DFU_EXCEPTION_PROBE_ARRAY_VMA,
        sizeof(expected_array_entry));
    if (!array_target ||
        memcmp(array_target, expected_array_entry,
               sizeof(expected_array_entry)) != 0) {
        dfu_exception_probe_continuation = 0;
        dfu_diag_emit("managed-exception-probe", "array-entry-guard-failed");
        return NXLOADER_EBOUNDS;
    }
    unhandled_target = nxloader_module_vma_to_pointer(
        module, DFU_EXCEPTION_PROBE_UNHANDLED_VMA,
        sizeof(expected_unhandled_entry));
    if (!unhandled_target ||
        memcmp(unhandled_target, expected_unhandled_entry,
               sizeof(expected_unhandled_entry)) != 0) {
        dfu_exception_probe_continuation = 0;
        dfu_diag_emit("managed-exception-probe",
                      "unhandled-entry-guard-failed");
        return NXLOADER_EBOUNDS;
    }
    if (nxloader_module_find_export(module, "il2cpp_format_exception",
                                    &address) != NXLOADER_OK || !address)
        return NXLOADER_EUNRESOLVED;
    format_exception = (dfu_il2cpp_format_exception_fn)address;
    if (nxloader_module_find_export(module, "il2cpp_format_stack_trace",
                                    &address) != NXLOADER_OK || !address) {
        format_exception = NULL;
        return NXLOADER_EUNRESOLVED;
    }
    format_stack_trace = (dfu_il2cpp_format_exception_fn)address;
    if (nxloader_module_find_export(module, "il2cpp_object_get_class",
                                    &address) != NXLOADER_OK || !address) {
        format_exception = NULL;
        format_stack_trace = NULL;
        return NXLOADER_EUNRESOLVED;
    }
    object_get_class = (dfu_il2cpp_object_get_class_fn)address;
    if (nxloader_module_find_export(module, "il2cpp_class_get_name",
                                    &address) != NXLOADER_OK || !address) {
        format_exception = NULL;
        format_stack_trace = NULL;
        object_get_class = NULL;
        return NXLOADER_EUNRESOLVED;
    }
    class_get_name = (dfu_il2cpp_class_get_text_fn)address;
    if (nxloader_module_find_export(module, "il2cpp_class_get_namespace",
                                    &address) != NXLOADER_OK || !address) {
        format_exception = NULL;
        format_stack_trace = NULL;
        object_get_class = NULL;
        class_get_name = NULL;
        return NXLOADER_EUNRESOLVED;
    }
    class_get_namespace = (dfu_il2cpp_class_get_text_fn)address;
    dfu_exception_probe_array_target = (uintptr_t)target;
    dfu_exception_probe_array_return = (uintptr_t)array_target + 4u;
    dfu_exception_probe_unhandled_continuation =
        (uintptr_t)unhandled_target + 4u;
    result = nxloader_module_install_hook(
        module, (uintptr_t)target, (uintptr_t)dfu_exception_probe_entry, 4u);
    if (result != NXLOADER_OK) {
        dfu_exception_probe_continuation = 0;
        dfu_exception_probe_array_target = 0;
        dfu_exception_probe_array_return = 0;
        dfu_exception_probe_unhandled_continuation = 0;
        return result;
    }
    result = nxloader_module_install_hook(
        module, (uintptr_t)array_target,
        (uintptr_t)dfu_exception_probe_array_entry, 4u);
    if (result != NXLOADER_OK) {
        dfu_exception_probe_continuation = 0;
        dfu_exception_probe_array_target = 0;
        dfu_exception_probe_array_return = 0;
        dfu_exception_probe_unhandled_continuation = 0;
        return result;
    }
    result = nxloader_module_install_hook(
        module, (uintptr_t)unhandled_target,
        (uintptr_t)dfu_exception_probe_unhandled_entry, 4u);
    if (result != NXLOADER_OK) {
        dfu_exception_probe_continuation = 0;
        dfu_exception_probe_array_target = 0;
        dfu_exception_probe_array_return = 0;
        dfu_exception_probe_unhandled_continuation = 0;
        return result;
    }
    dfu_diag_emit("managed-exception-probe",
                  "armed build-id=cc72326dbdd256d9043b0690a3da85eea77f0cda"
                  " vma=0x1b95000 continuation=0x1b95008"
                  " array-vma=0x1be009c array-continuation=0x1be00a0"
                  " unhandled-vma=0x1c03f48 unhandled-continuation=0x1c03f4c"
                  " decoder=il2cpp_format_exception+stack_trace");
    return NXLOADER_OK;
#endif
}
