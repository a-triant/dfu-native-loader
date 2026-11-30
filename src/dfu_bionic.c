/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_bionic.h"
#include "dfu_frame_trace.h"

#include "dfu_diagnostics.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/auxv.h>
#include <time.h>
#include <unistd.h>

#ifndef PROP_VALUE_MAX
#define PROP_VALUE_MAX 92
#endif

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

/* Bionic's 64-bit pthread synchronization objects are deliberately not
 * treated as glibc objects.  These handles fit in the guest objects used by
 * Android NDK r23 and keep the host allocation out of guest storage. */
#define DFU_BIONIC_MUTEX_MAGIC UINT32_C(0x44464d58)
#define DFU_BIONIC_COND_MAGIC UINT32_C(0x44464344)
#define DFU_BIONIC_RWLOCK_MAGIC UINT32_C(0x44465257)
#define DFU_BIONIC_ATTR_MAGIC UINT32_C(0x44464154)
#define DFU_BIONIC_CONDATTR_MAGIC UINT32_C(0x44464341)
#define DFU_BIONIC_RWATTR_MAGIC UINT32_C(0x44465241)
#define DFU_BIONIC_MUTEXATTR_TYPE_MASK UINT32_C(0x0000000f)

/* These values belong to the exact owner Unity 2022.3.62f3 libunity build.
 * The runtime enables this path only after an independent Build ID and
 * selector-instruction guard.  At the pthread_cond_wait callsite, the
 * condition argument is object+0x70 at the wait callsite and the Swappy
 * completion flag is object+0x44. */
#define DFU_SWAPPY_WAIT_CALLER_VMA ((uintptr_t)0x4d6c7c)
#define DFU_SWAPPY_WAIT_STATE_BEFORE_CONDITION ((uintptr_t)0x2c)

typedef struct dfu_bionic_handle {
    uint32_t magic;
    uint32_t reserved;
    void *real;
} dfu_bionic_handle;

typedef struct dfu_bionic_attr {
    uint32_t magic;
    uint32_t detach_state;
    size_t stack_size;
    void *stack_address;
    uint32_t guard_size;
    uint32_t reserved;
} dfu_bionic_attr;

typedef uint64_t dfu_bionic_condattr;
_Static_assert(sizeof(dfu_bionic_condattr) == 8, "Bionic LP64 condition attr");

typedef struct dfu_bionic_rwattr {
    uint32_t magic;
    int pshared;
} dfu_bionic_rwattr;

/* Every cold creation path takes this lock, and those paths can be re-entered
 * by a signal that interrupts the thread already holding it.  A non-recursive
 * lock self-deadlocked that thread inside its own handler; recursion keeps the
 * same mutual exclusion between threads.  Creation still allocates, so a
 * handler that interrupts the allocator remains unsafe -- the deadlock the
 * lock itself caused is what this removes. */
static pthread_mutex_t bridge_lock = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP;
static pthread_mutex_t data_root_lock = PTHREAD_MUTEX_INITIALIZER;
static volatile sig_atomic_t swappy_wait_fallback_enabled;
static volatile uintptr_t swappy_wait_caller_vma =
    DFU_SWAPPY_WAIT_CALLER_VMA;
static volatile uintptr_t swappy_wait_state_before_condition =
    DFU_SWAPPY_WAIT_STATE_BEFORE_CONDITION;
/* These diagnostic targets are written by whichever guest thread performs the
 * file operation and read by every other one.  volatile is not a
 * synchronization primitive; keep them in always-lock-free atomic storage and
 * accept a stale value in the receipt readers. */
static _Atomic int metadata_fd = -1;
static _Atomic int addressable_fd = -1;
static _Atomic int addressable_read_reported;
_Static_assert(ATOMIC_INT_LOCK_FREE == 2,
               "diagnostic fd state must not take a libatomic lock");
#define DIAG_FD_GET(fd) atomic_load_explicit(&(fd), memory_order_relaxed)
#define DIAG_FD_SET(fd, value) \
    atomic_store_explicit(&(fd), (value), memory_order_relaxed)
static char owner_data_root[PATH_MAX];
static char owner_asset_root[PATH_MAX];

void dfu_bionic_set_data_root(const char *root)
{
    size_t length;

    pthread_mutex_lock(&data_root_lock);
    if (!root || !*root) {
        owner_data_root[0] = '\0';
    } else {
        (void)snprintf(owner_data_root, sizeof(owner_data_root), "%s", root);
        length = strlen(owner_data_root);
        while (length > 1 && owner_data_root[length - 1] == '/')
            owner_data_root[--length] = '\0';
    }
    pthread_mutex_unlock(&data_root_lock);
}

void dfu_bionic_set_asset_root(const char *root)
{
    size_t length;

    pthread_mutex_lock(&data_root_lock);
    if (!root || !*root) {
        owner_asset_root[0] = '\0';
    } else {
        (void)snprintf(owner_asset_root, sizeof(owner_asset_root), "%s", root);
        length = strlen(owner_asset_root);
        while (length > 1 && owner_asset_root[length - 1] == '/')
            owner_asset_root[--length] = '\0';
    }
    pthread_mutex_unlock(&data_root_lock);
}

static int data_root_copy(char *destination, size_t destination_size)
{
    int present;

    pthread_mutex_lock(&data_root_lock);
    present = owner_data_root[0] != '\0';
    if (present)
        (void)snprintf(destination, destination_size, "%s", owner_data_root);
    else if (destination_size)
        destination[0] = '\0';
    pthread_mutex_unlock(&data_root_lock);
    return present;
}

static int asset_root_copy(char *destination, size_t destination_size)
{
    int present;

    pthread_mutex_lock(&data_root_lock);
    present = owner_asset_root[0] != '\0';
    if (present)
        (void)snprintf(destination, destination_size, "%s", owner_asset_root);
    else if (destination_size)
        destination[0] = '\0';
    pthread_mutex_unlock(&data_root_lock);
    return present;
}

static int is_metadata_path(const char *path)
{
    return path && (strstr(path, "/global-metadata.dat") != NULL ||
                    strstr(path, "assets/bin/Data/") != NULL ||
                    strstr(path, "bin/Data/") != NULL ||
                    strstr(path, "/runtime-files/") != NULL);
}

static int is_owner_data_path(const char *path)
{
    return path && (is_metadata_path(path) || strstr(path, "/owner-files/") != NULL);
}

static int join_data_path(char *destination, size_t destination_size,
                          const char *root, const char *leaf)
{
    int written;

    written = snprintf(destination, destination_size, "%s/%s", root, leaf);
    return written >= 0 && (size_t)written < destination_size;
}

/* Addressables on the Android build presents ordinary APK assets to Unity's
 * native file layer as jar:file://!/assets/<relative>.  Keep the translation
 * read-only, canonicalize both sides, and require a regular file below the
 * configured app-asset root.  This mirrors the active AArch64 Oceanhorn
 * mechanism without importing its game-specific basename fallback. */
static int asset_uri_relative_copy(char *destination, size_t destination_size,
                                   const char *path)
{
    const char *cursor;
    size_t written = 0;

    if (!destination || destination_size == 0 || !path)
        return -1;
    cursor = strstr(path, "assets/");
    while (cursor) {
        if (cursor == path || cursor[-1] == '/' || cursor[-1] == '!')
            break;
        cursor = strstr(cursor + 1, "assets/");
    }
    if (!cursor)
        return -1;
    cursor += strlen("assets/");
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

static int asset_path_for_root(const char *root, const char *relative,
                               char *destination, size_t destination_size)
{
    char canonical_root[PATH_MAX];
    char candidate[PATH_MAX];
    char canonical_file[PATH_MAX];
    struct stat status;
    size_t root_length;
    int written;

    if (!root || !*root || !relative || !*relative ||
        !realpath(root, canonical_root))
        return -1;
    written = snprintf(candidate, sizeof(candidate), "%s/%s", root,
                       relative);
    if (written < 0 || (size_t)written >= sizeof(candidate) ||
        stat(candidate, &status) != 0 || !S_ISREG(status.st_mode) ||
        !realpath(candidate, canonical_file))
        return -1;
    root_length = strlen(canonical_root);
    if (strncmp(canonical_file, canonical_root, root_length) != 0 ||
        (canonical_file[root_length] != '\0' &&
         canonical_file[root_length] != '/'))
        return -1;
    written = snprintf(destination, destination_size, "%s", canonical_file);
    return written >= 0 && (size_t)written < destination_size ? 0 : -1;
}

static int is_addressable_asset_path(const char *path)
{
    char relative[PATH_MAX];
    return asset_uri_relative_copy(relative, sizeof(relative), path) == 0;
}

/* Unity's Android build constructs paths below an APK, an extracted
 * files-dir, and temporary IL2CPP directories interchangeably. Oceanhorn's
 * active AArch64 path bridge resolves those equivalent names before open,
 * fopen, stat/lstat, and access. Keep DFU's version data-root based and
 * existence-checked: reads can reach staged owner files, while unrelated
 * paths and new writes retain their original Linux semantics. */
static _Thread_local const char *asset_redirect_served_root;

static const char *asset_redirect_path(const char *path, char *buffer,
                                       size_t buffer_size)
{
    char root[PATH_MAX];
    char asset_root[PATH_MAX];
    char relative[PATH_MAX];
    const char *subpath;
    const char *base;
    size_t root_length;

    /* Which root served (or refused) this path is part of the receipt: a
     * cross-root fallback used to be invisible in the log. */
    asset_redirect_served_root = NULL;

    if (!path || !buffer || buffer_size == 0)
        return NULL;

    if (asset_root_copy(asset_root, sizeof(asset_root)) &&
        asset_uri_relative_copy(relative, sizeof(relative), path) == 0 &&
        asset_path_for_root(asset_root, relative, buffer, buffer_size) == 0) {
        asset_redirect_served_root = "addressables";
        return buffer;
    }

    if (!data_root_copy(root, sizeof(root)))
        return NULL;

    root_length = strlen(root);
    if (strncmp(path, root, root_length) == 0 &&
        (path[root_length] == '\0' || path[root_length] == '/')) {
        asset_redirect_served_root = "direct";
        return NULL;
    }

    subpath = strstr(path, "bin/Data/");
    if (subpath) {
        subpath += strlen("bin/Data/");
        if (*subpath && join_data_path(buffer, buffer_size, root, subpath) &&
            access(buffer, F_OK) == 0) {
            asset_redirect_served_root = "data-bin";
            return buffer;
        }
    }

    base = strrchr(path, '/');
    base = base ? base + 1 : path;
    if (strcmp(base, "global-metadata.dat") == 0) {
        if (join_data_path(buffer, buffer_size, root,
                           "Managed/Metadata/global-metadata.dat") &&
            access(buffer, F_OK) == 0) {
            asset_redirect_served_root = "data-metadata";
            return buffer;
        }
        asset_redirect_served_root = "miss-metadata";
        return NULL;
    }
    if (strstr(base, "-resources.dat") != NULL) {
        if (join_data_path(buffer, buffer_size, root, "Managed/Resources") &&
            snprintf(buffer + strlen(buffer),
                     buffer_size - strlen(buffer), "/%s", base) >= 0 &&
            access(buffer, F_OK) == 0) {
            asset_redirect_served_root = "data-resources";
            return buffer;
        }
        asset_redirect_served_root = "miss-resources";
        return NULL;
    }

    if (strncmp(base, "level", 5) == 0 ||
        strncmp(base, "sharedassets", 12) == 0 ||
        strncmp(base, "globalgamemanagers", 18) == 0 ||
        strstr(base, ".assets") != NULL || strstr(base, ".resS") != NULL ||
        strstr(base, ".resource") != NULL || strstr(base, ".unity3d") != NULL ||
        strcmp(base, "boot.config") == 0 ||
        strcmp(base, "RuntimeInitializeOnLoads.json") == 0 ||
        strcmp(base, "ScriptingAssemblies.json") == 0 ||
        strcmp(base, "unity default resources") == 0 ||
        strcmp(base, "unity_builtin_extra") == 0) {
        if (join_data_path(buffer, buffer_size, root, base) &&
            access(buffer, F_OK) == 0) {
            asset_redirect_served_root = "data-flat";
            return buffer;
        }
        if (join_data_path(buffer, buffer_size, root, "Resources") &&
            snprintf(buffer + strlen(buffer),
                     buffer_size - strlen(buffer), "/%s", base) >= 0 &&
            access(buffer, F_OK) == 0) {
            asset_redirect_served_root = "data-resources-dir";
            return buffer;
        }
        asset_redirect_served_root = "miss-data";
    }
    return NULL;
}

static void emit_metadata_io(const char *operation, const char *detail)
{
    char text[512];
    (void)snprintf(text, sizeof(text), "%s %s", operation,
                   detail ? detail : "");
    dfu_diag_emit("bionic-metadata-io", text);
}

static void emit_addressable_io(const char *operation, const char *detail)
{
    char text[512];
    (void)snprintf(text, sizeof(text), "%s %s", operation,
                   detail ? detail : "");
    dfu_diag_emit("bionic-addressable-io", text);
}

static int open_path_is_read_only(int flags)
{
    return (flags & O_ACCMODE) == O_RDONLY &&
           (flags & (O_CREAT | O_TRUNC | O_APPEND | O_EXCL)) == 0;
}

static int fopen_mode_is_read_only(const char *mode)
{
    return mode && mode[0] == 'r' && strchr(mode, '+') == NULL;
}

void dfu_bionic_enable_swappy_wait_fallback(void)
{
    (void)dfu_bionic_enable_swappy_wait_fallback_for(
        DFU_SWAPPY_WAIT_CALLER_VMA, DFU_SWAPPY_WAIT_STATE_BEFORE_CONDITION);
}

int dfu_bionic_enable_swappy_wait_fallback_for(
    uintptr_t caller_vma, uintptr_t state_before_condition)
{
    if (!caller_vma || !state_before_condition)
        return EINVAL;
    swappy_wait_caller_vma = caller_vma;
    swappy_wait_state_before_condition = state_before_condition;
    swappy_wait_fallback_enabled = 1;
    dfu_diag_emit("swappy-wait-fallback", "enabled");
    return 0;
}

/* Keep the Bionic-facing function boundary explicit even though the AArch64
 * scalar signature matches glibc.  This also gives runtime dlsym the same
 * provider path as relocation, as in the proven Unity compatibility loader. */
static unsigned long bionic_getauxval(unsigned long type)
{
    char value[48];
    unsigned long result;
    (void)snprintf(value, sizeof(value), "%lu", type);
    dfu_diag_emit("bionic-getauxval-enter", value);
    result = getauxval(type);
    (void)snprintf(value, sizeof(value), "%lu", result);
    dfu_diag_emit("bionic-getauxval-return", value);
    return result;
}

/* Android/Bionic and glibc assign different numeric values to the
 * _SC_* selectors.  The owner Unity payload actually calls sysconf with
 * Bionic values 0x27/0x28 for page size and 0x61 for online CPU count.
 * Passing those integers directly to glibc makes sysconf(0x61) return -1;
 * mscorlib then feeds that value into PerCoreLockedStacks and IL2CPP raises
 * its signed array-length overflow.  Keep this bridge limited to the
 * observed Bionic selectors, as the references do, and leave unknown values
 * to the host ABI rather than inventing a broad selector translation.
 */
static long bionic_sysconf(int name)
{
    long result;

    switch (name) {
    case 0x27: /* Bionic _SC_PAGESIZE used by libil2cpp. */
    case 0x28: /* Bionic page-size alias used by libunity. */
        return (long)getpagesize();
    case 0x60: /* Bionic _SC_NPROCESSORS_CONF. */
        result = sysconf(_SC_NPROCESSORS_CONF);
        return result > 0 ? result : 1;
    case 0x61: /* Bionic _SC_NPROCESSORS_ONLN. */
        result = sysconf(_SC_NPROCESSORS_ONLN);
        return result > 0 ? result : 1;
    case 0x0a: /* Bionic _SC_OPEN_MAX. */
        return sysconf(_SC_OPEN_MAX);
    default:
        /* Bionic and glibc numbers diverge from 0x0b upward, so forwarding a
         * guest selector is a silently wrong value in a different unit, not a
         * translation.  The audited owner only uses the selectors above; fail
         * closed the way Bionic does for an unsupported name and leave one
         * receipt so a device regression names the selector. */
        if (dfu_diag_is_active()) {
            char value[32];
            (void)snprintf(value, sizeof(value), "name=0x%x", name);
            dfu_diag_emit("bionic-sysconf-unmapped", value);
        }
        errno = EINVAL;
        return -1;
    }
}

static uint32_t load_u32(const void *pointer)
{
    uint32_t value = 0;
    if (pointer)
        memcpy(&value, pointer, sizeof(value));
    return value;
}

static void bionic_diag_sync_impl(const char *operation, const void *first,
                                  const void *second, int result,
                                  int has_result, const void *caller)
{
    /* Unlike last-operation crash state, this is only a receipt consumer. */
    if (!dfu_diag_is_active())
        return;
    char value[192];
    long tid = (long)syscall(SYS_gettid);
    if (has_result)
        (void)snprintf(value, sizeof(value),
                       "%s tid=%ld caller=%p first=%p second=%p result=%d",
                       operation, tid, caller, first, second, result);
    else
        (void)snprintf(value, sizeof(value),
                       "%s tid=%ld caller=%p first=%p second=%p", operation,
                       tid, caller, first, second);
    dfu_diag_emit("bionic-sync", value);
}

#define bionic_diag_sync(operation, first, second, result, has_result) \
    bionic_diag_sync_impl((operation), (first), (second), (result), \
                          (has_result), __builtin_return_address(0))

static int bionic_swappy_wait_fallback(void *condition, uintptr_t caller)
{
    char module[32];
    uintptr_t module_offset = 0;
    uintptr_t state_address;
    uint32_t completed = 1;
    char value[192];

    if (!swappy_wait_fallback_enabled || !condition ||
        dfu_diag_classify_pc(caller, module, sizeof(module), &module_offset) !=
            0 ||
        strcmp(module, "libunity.so") != 0 ||
        module_offset != swappy_wait_caller_vma)
        return 0;

    if ((uintptr_t)condition < swappy_wait_state_before_condition)
        return 0;
    state_address = (uintptr_t)condition -
                    swappy_wait_state_before_condition;

    /* Unity's wait has already locked object+0x48.  A real Choreographer
     * completion would set object+0x44 and return from pthread_cond_wait with
     * that mutex reacquired.  Set only that exact guest state and leave the
     * host mutex locked so the guest's ordinary unlock follows. */
    memcpy((void *)state_address, &completed, sizeof(completed));
    (void)snprintf(value, sizeof(value),
                   "caller=libunity+0x%" PRIxPTR " condition=%p state=%p",
                   module_offset, condition, (void *)state_address);
    dfu_diag_emit("swappy-wait-fallback", value);
    return 1;
}

/* Guest objects guarantee four-byte alignment, not pointer alignment. Only
 * the 32-bit tag is atomic; pointer bytes become immutable before its release
 * publication. Destruction/reinitialization still require caller quiescence. */
static uint32_t handle_tag(const void *storage)
{
    if (!storage || (uintptr_t)storage % _Alignof(uint32_t))
        return 0;
    return __atomic_load_n((const uint32_t *)storage, __ATOMIC_ACQUIRE);
}

static void *handle_pointer(const void *storage, uint32_t magic)
{
    void *real = NULL;
    if (handle_tag(storage) == magic)
        memcpy(&real, (const unsigned char *)storage +
                      offsetof(dfu_bionic_handle, real), sizeof(real));
    return real;
}

static void handle_publish(void *storage, uint32_t magic, void *real)
{
    uint32_t reserved = 0;
    memcpy((unsigned char *)storage + offsetof(dfu_bionic_handle, reserved),
           &reserved, sizeof(reserved));
    memcpy((unsigned char *)storage + offsetof(dfu_bionic_handle, real),
           &real, sizeof(real));
    __atomic_store_n((uint32_t *)storage, magic, __ATOMIC_RELEASE);
}

static void handle_clear(void *storage, uint32_t magic)
{
    if (handle_tag(storage) == magic) {
        /* Quiescent teardown: no reader may still use the retired pointer. */
        __atomic_store_n((uint32_t *)storage, 0, __ATOMIC_RELEASE);
        memset((unsigned char *)storage + sizeof(uint32_t), 0,
               sizeof(dfu_bionic_handle) - sizeof(uint32_t));
    }
}

static pthread_mutex_t *new_mutex_with_type(int type, int *error)
{
    pthread_mutex_t *real = calloc(1, sizeof(*real));
    pthread_mutexattr_t attr;
    if (!real) { *error = ENOMEM; return NULL; }
    int result = pthread_mutexattr_init(&attr);
    int initialized = result == 0;
    if (!result) result = pthread_mutexattr_settype(&attr, type);
    if (!result) result = pthread_mutex_init(real, &attr);
    if (initialized) pthread_mutexattr_destroy(&attr);
    if (result) { free(real); real = NULL; }
    *error = result;
    return real;
}

static pthread_mutex_t *mutex_real(void *storage, int create)
{
    pthread_mutex_t *real = handle_pointer(storage, DFU_BIONIC_MUTEX_MAGIC);
    if (real || !create || !storage || (uintptr_t)storage % 4)
        return real;
    pthread_mutex_lock(&bridge_lock);
    real = handle_pointer(storage, DFU_BIONIC_MUTEX_MAGIC);
    if (!real) {
        uint32_t tag = handle_tag(storage);
        int type = tag == 0 ? PTHREAD_MUTEX_NORMAL :
                   tag == 0x4000 ? PTHREAD_MUTEX_RECURSIVE :
                   tag == 0x8000 ? PTHREAD_MUTEX_ERRORCHECK : -1;
        int result;
        if (type >= 0) real = new_mutex_with_type(type, &result);
        if (real) handle_publish(storage, DFU_BIONIC_MUTEX_MAGIC, real);
    }
    pthread_mutex_unlock(&bridge_lock);
    return real;
}

/* These helpers translate the audited low-word Bionic mutex attribute bits
 * into a separate host attribute. Never pass opaque guest attribute storage
 * to glibc. General attribute layouts/upper-word semantics remain unqualified;
 * the exact owner uses init/settype/destroy through this same bridge. */
static int bionic_mutexattr_init(void *attr)
{
    uint32_t value = 0;

    if (!attr)
        return EINVAL;
    memcpy(attr, &value, sizeof(value));
    return 0;
}

static int bionic_mutexattr_destroy(void *attr)
{
    uint32_t value = UINT32_MAX;

    if (!attr)
        return EINVAL;
    memcpy(attr, &value, sizeof(value));
    return 0;
}

static int bionic_mutexattr_settype(void *attr, int type)
{
    uint32_t value;

    if (!attr || type < PTHREAD_MUTEX_NORMAL ||
        type > PTHREAD_MUTEX_ERRORCHECK)
        return EINVAL;
    value = load_u32(attr);
    value &= ~DFU_BIONIC_MUTEXATTR_TYPE_MASK;
    value |= (uint32_t)type & DFU_BIONIC_MUTEXATTR_TYPE_MASK;
    memcpy(attr, &value, sizeof(value));
    return 0;
}

static int bionic_mutex_init(void *mutex, const void *attr)
{
    if (!mutex || (uintptr_t)mutex % 4) return EINVAL;
    uint32_t bits = attr ? load_u32(attr) : 0;
    if (bits & ~UINT32_C(0x1f) || (bits & 15) > 2) return EINVAL;
    if (bits & 0x10) return ENOTSUP;
    pthread_mutex_lock(&bridge_lock);
    int result = EBUSY;
    if (!handle_pointer(mutex, DFU_BIONIC_MUTEX_MAGIC)) {
        pthread_mutex_t *real = new_mutex_with_type((int)(bits & 15), &result);
        if (real) handle_publish(mutex, DFU_BIONIC_MUTEX_MAGIC, real);
    }
    pthread_mutex_unlock(&bridge_lock);
    return result;
}

static int bionic_mutex_destroy(void *mutex)
{
    pthread_mutex_t *real = handle_pointer(mutex, DFU_BIONIC_MUTEX_MAGIC);
    if (!real) return EINVAL;
    int result = pthread_mutex_destroy(real);
    if (!result) { handle_clear(mutex, DFU_BIONIC_MUTEX_MAGIC); free(real); }
    return result;
}

static int bionic_mutex_lock(void *mutex)
{
    DFU_TRACE_SCOPE(bridge_timing, DFU_TRACE_MUTEX_BRIDGE);
    pthread_mutex_t *real = mutex_real(mutex, 0);
    if (!real)
        real = mutex_real(mutex, 1);
    DFU_TRACE_SCOPE(wait_timing, DFU_TRACE_MUTEX_WAIT);
    return real ? pthread_mutex_lock(real) : EINVAL;
}

static int bionic_mutex_trylock(void *mutex)
{
    DFU_TRACE_SCOPE(bridge_timing, DFU_TRACE_MUTEX_BRIDGE);
    pthread_mutex_t *real = mutex_real(mutex, 0);
    if (!real)
        real = mutex_real(mutex, 1);
    return real ? pthread_mutex_trylock(real) : EINVAL;
}

static int bionic_mutex_unlock(void *mutex)
{
    DFU_TRACE_SCOPE(bridge_timing, DFU_TRACE_MUTEX_BRIDGE);
    pthread_mutex_t *real = mutex_real(mutex, 0);
    return real ? pthread_mutex_unlock(real) : EINVAL;
}

static void *new_cond_with_attr(const void *attr)
{
    pthread_cond_t *real = calloc(1, sizeof(*real));
    pthread_condattr_t host_attr;
    int result;
    if (!real)
        return NULL;
    result = pthread_condattr_init(&host_attr);
    int host_attr_initialized = result == 0;
    if (result == 0 && attr) {
        dfu_bionic_condattr value;
        memcpy(&value, attr, sizeof(value));
        if (value & 2)
            result = pthread_condattr_setclock(&host_attr, CLOCK_MONOTONIC);
    }
    if (result == 0)
        result = pthread_cond_init(real, &host_attr);
    if (host_attr_initialized)
        pthread_condattr_destroy(&host_attr);
    if (result != 0) {
        free(real);
        return NULL;
    }
    return real;
}

static pthread_cond_t *condition_real(void *condition, int create,
                                      const void *attr)
{
    pthread_cond_t *real = handle_pointer(condition, DFU_BIONIC_COND_MAGIC);
    if (real || !create || !condition || (uintptr_t)condition % 4) return real;
    pthread_mutex_lock(&bridge_lock);
    real = handle_pointer(condition, DFU_BIONIC_COND_MAGIC);
    if (!real) {
        uint32_t tag = handle_tag(condition);
        if (tag == 0 || tag == 2) {
            dfu_bionic_condattr value = tag;
            real = new_cond_with_attr(attr ? attr : &value);
            if (real) handle_publish(condition, DFU_BIONIC_COND_MAGIC, real);
        }
    }
    pthread_mutex_unlock(&bridge_lock);
    return real;
}

static int bionic_cond_init(void *condition, const void *attr)
{
    if (!condition || (uintptr_t)condition % 4) return EINVAL;
    if (attr) {
        dfu_bionic_condattr value;
        memcpy(&value, attr, sizeof(value));
        if (value & ~UINT64_C(3)) return EINVAL;
        if (value & 1) return ENOTSUP;
    }
    bionic_diag_sync("cond-init-enter", condition, attr, 0, 0);
    pthread_mutex_lock(&bridge_lock);
    int result = EBUSY;
    if (!handle_pointer(condition, DFU_BIONIC_COND_MAGIC)) {
        pthread_cond_t *real = new_cond_with_attr(attr);
        result = real ? 0 : ENOMEM;
        if (real) handle_publish(condition, DFU_BIONIC_COND_MAGIC, real);
    }
    pthread_mutex_unlock(&bridge_lock);
    bionic_diag_sync("cond-init-return", condition, attr, result, 1);
    return result;
}

static int bionic_cond_destroy(void *condition)
{
    pthread_cond_t *real = handle_pointer(condition, DFU_BIONIC_COND_MAGIC);
    if (!real) return EINVAL;
    bionic_diag_sync("cond-destroy-enter", condition, NULL, 0, 0);
    int result = pthread_cond_destroy(real);
    if (!result) { handle_clear(condition, DFU_BIONIC_COND_MAGIC); free(real); }
    bionic_diag_sync("cond-destroy-return", condition, NULL, result, 1);
    return result;
}

static int bionic_cond_wait(void *condition, void *mutex)
{
    int result;
    uintptr_t caller = (uintptr_t)__builtin_return_address(0);
    pthread_cond_t *condition_value;
    pthread_mutex_t *mutex_value;
    if (!condition || !mutex)
        return EINVAL;
    bionic_diag_sync("cond-wait-enter", condition, mutex, 0, 0);
    condition_value = condition_real(condition, 1, NULL);
    mutex_value = mutex_real(mutex, 0);
    if (!condition_value || !mutex_value)
        return EINVAL;
    if (bionic_swappy_wait_fallback(condition, caller)) {
        bionic_diag_sync("cond-wait-swappy-fallback", condition, mutex, 0,
                         1);
        return 0;
    }
    {
        DFU_TRACE_SCOPE(wait_timing, DFU_TRACE_COND_WAIT);
        result = pthread_cond_wait(condition_value, mutex_value);
    }
    bionic_diag_sync("cond-wait-return", condition, mutex, result, 1);
    return result;
}

static int bionic_cond_timedwait(void *condition, void *mutex,
                                 const struct timespec *deadline)
{
    int result;
    if (!condition || !mutex || !deadline)
        return EINVAL;
    bionic_diag_sync("cond-timedwait-enter", condition, mutex, 0, 0);
    pthread_cond_t *condition_value = condition_real(condition, 1, NULL);
    pthread_mutex_t *mutex_value = mutex_real(mutex, 0);
    if (!condition_value || !mutex_value)
        return EINVAL;
    {
        DFU_TRACE_SCOPE(wait_timing, DFU_TRACE_COND_TIMEDWAIT);
        result = pthread_cond_timedwait(condition_value, mutex_value, deadline);
    }
    bionic_diag_sync("cond-timedwait-return", condition, mutex, result, 1);
    return result;
}

static int bionic_cond_signal(void *condition)
{
    int result;
    if (!condition)
        return EINVAL;
    bionic_diag_sync("cond-signal-enter", condition, NULL, 0, 0);
    pthread_cond_t *condition_value = condition_real(condition, 1, NULL);
    result = condition_value ? pthread_cond_signal(condition_value) : EINVAL;
    bionic_diag_sync("cond-signal-return", condition, condition_value, result, 1);
    return result;
}

static int bionic_cond_broadcast(void *condition)
{
    int result;
    if (!condition)
        return EINVAL;
    bionic_diag_sync("cond-broadcast-enter", condition, NULL, 0, 0);
    pthread_cond_t *condition_value = condition_real(condition, 1, NULL);
    result = condition_value ? pthread_cond_broadcast(condition_value) : EINVAL;
    bionic_diag_sync("cond-broadcast-return", condition, condition_value,
                     result, 1);
    return result;
}

static int bionic_condattr_init(void *attr)
{
    if (!attr) return EINVAL;
    dfu_bionic_condattr value = 0;
    memcpy(attr, &value, sizeof(value));
    return 0;
}

static int bionic_condattr_destroy(void *attr)
{
    if (!attr) return EINVAL;
    memset(attr, 0, sizeof(dfu_bionic_condattr));
    return 0;
}

static int bionic_condattr_setclock(void *attr, int clock_id)
{
    dfu_bionic_condattr value;
    if (!attr || (clock_id != CLOCK_REALTIME && clock_id != CLOCK_MONOTONIC))
        return EINVAL;
    memcpy(&value, attr, sizeof(value));
    if (value & ~UINT64_C(3)) return EINVAL;
    value = (value & ~UINT64_C(2)) | ((uint64_t)clock_id << 1);
    memcpy(attr, &value, sizeof(value));
    return 0;
}

static int bionic_condattr_setpshared(void *attr, int pshared)
{
    if (!attr || (pshared != PTHREAD_PROCESS_PRIVATE && pshared != PTHREAD_PROCESS_SHARED))
        return EINVAL;
    dfu_bionic_condattr value;
    memcpy(&value, attr, sizeof(value));
    if (value & ~UINT64_C(3)) return EINVAL;
    if (pshared == PTHREAD_PROCESS_SHARED) return ENOTSUP;
    value &= ~UINT64_C(1);
    memcpy(attr, &value, sizeof(value));
    return 0;
}

static int bionic_rwlock_init(void *lock, const void *attr)
{
    if (!lock || (uintptr_t)lock % 4) return EINVAL;
    if (attr) {
        dfu_bionic_rwattr value;
        memcpy(&value, attr, sizeof(value));
        if (value.magic != DFU_BIONIC_RWATTR_MAGIC ||
            (value.pshared != PTHREAD_PROCESS_PRIVATE && value.pshared != PTHREAD_PROCESS_SHARED))
            return EINVAL;
        if (value.pshared == PTHREAD_PROCESS_SHARED) return ENOTSUP;
    }
    pthread_mutex_lock(&bridge_lock);
    int result = EBUSY;
    if (!handle_pointer(lock, DFU_BIONIC_RWLOCK_MAGIC)) {
        pthread_rwlock_t *real = calloc(1, sizeof(*real));
        result = real ? pthread_rwlock_init(real, NULL) : EBUSY;
        if (!result) handle_publish(lock, DFU_BIONIC_RWLOCK_MAGIC, real);
        else free(real);
    }
    pthread_mutex_unlock(&bridge_lock);
    return result;
}

static int bionic_rwlock_destroy(void *lock)
{
    pthread_rwlock_t *real = handle_pointer(lock, DFU_BIONIC_RWLOCK_MAGIC);
    if (!real) return EINVAL;
    int result = pthread_rwlock_destroy(real);
    if (!result) { handle_clear(lock, DFU_BIONIC_RWLOCK_MAGIC); free(real); }
    return result;
}
static pthread_rwlock_t *rwlock_real(void *storage, int create)
{
    pthread_rwlock_t *real = handle_pointer(storage, DFU_BIONIC_RWLOCK_MAGIC);
    if (real || !create || !storage || (uintptr_t)storage % 4)
        return real;
    pthread_mutex_lock(&bridge_lock);
    real = handle_pointer(storage, DFU_BIONIC_RWLOCK_MAGIC);
    if (!real && handle_tag(storage) == 0) {
        /* A zero-initialised object is PTHREAD_RWLOCK_INITIALIZER.  The owner
         * libil2cpp imports pthread_rwlock_rdlock/wrlock/unlock and not
         * pthread_rwlock_init, so a static lock can only be acquired here;
         * without this it returned EINVAL and never excluded anyone. */
        real = calloc(1, sizeof(*real));
        if (real) {
            if (pthread_rwlock_init(real, NULL) == 0) {
                handle_publish(storage, DFU_BIONIC_RWLOCK_MAGIC, real);
            } else {
                free(real);
                real = NULL;
            }
        }
    }
    pthread_mutex_unlock(&bridge_lock);
    return real;
}

static int bionic_rwlock_rdlock(void *lock)
{
    pthread_rwlock_t *real = rwlock_real(lock, 1);
    return real ? pthread_rwlock_rdlock(real) : EINVAL;
}
static int bionic_rwlock_wrlock(void *lock)
{
    pthread_rwlock_t *real = rwlock_real(lock, 1);
    return real ? pthread_rwlock_wrlock(real) : EINVAL;
}
static int bionic_rwlock_unlock(void *lock)
{
    pthread_rwlock_t *real = rwlock_real(lock, 1);
    return real ? pthread_rwlock_unlock(real) : EINVAL;
}

static int bionic_rwlockattr_init(void *attr)
{
    if (!attr)
        return EINVAL;
    dfu_bionic_rwattr value = {
        .magic = DFU_BIONIC_RWATTR_MAGIC,
        .pshared = PTHREAD_PROCESS_PRIVATE,
    };
    memcpy(attr, &value, sizeof(value));
    return 0;
}

static int bionic_rwlockattr_destroy(void *attr)
{
    if (!attr)
        return EINVAL;
    memset(attr, 0, sizeof(dfu_bionic_rwattr));
    return 0;
}

static int bionic_rwlockattr_setpshared(void *attr, int pshared)
{
    if (!attr || load_u32(attr) != DFU_BIONIC_RWATTR_MAGIC ||
        (pshared != PTHREAD_PROCESS_PRIVATE &&
         pshared != PTHREAD_PROCESS_SHARED))
        return EINVAL;
    if (pshared == PTHREAD_PROCESS_SHARED)
        return ENOTSUP;
    memcpy((unsigned char *)attr + offsetof(dfu_bionic_rwattr, pshared),
           &pshared, sizeof(pshared));
    return 0;
}

static int bionic_attr_init(void *attr)
{
    if (!attr)
        return EINVAL;
    dfu_bionic_attr value;
    memset(&value, 0, sizeof(value));
    value.magic = DFU_BIONIC_ATTR_MAGIC;
    value.detach_state = PTHREAD_CREATE_JOINABLE;
    value.stack_size = 1024u * 1024u;
    value.guard_size = (uint32_t)getpagesize();
    memcpy(attr, &value, sizeof(value));
    return 0;
}

static int bionic_attr_destroy(void *attr)
{
    if (!attr || load_u32(attr) != DFU_BIONIC_ATTR_MAGIC)
        return EINVAL;
    memset(attr, 0, sizeof(dfu_bionic_attr));
    return 0;
}

static int bionic_attr_setdetachstate(void *attr, int state)
{
    if (!attr || load_u32(attr) != DFU_BIONIC_ATTR_MAGIC)
        return EINVAL;
    memcpy((unsigned char *)attr + offsetof(dfu_bionic_attr, detach_state),
           &state, sizeof(state));
    return 0;
}

static int bionic_attr_setstacksize(void *attr, size_t size)
{
    if (!attr || load_u32(attr) != DFU_BIONIC_ATTR_MAGIC)
        return EINVAL;
    memcpy((unsigned char *)attr + offsetof(dfu_bionic_attr, stack_size),
           &size, sizeof(size));
    return 0;
}

/* The guard size is kept in 32 bits of loader-owned attribute storage, so a
 * request that does not fit is refused rather than truncated.  bionic_create
 * applies the stored value to the host attribute. */
static int bionic_attr_setguardsize(void *attr, size_t size)
{
    uint32_t guard;
    if (!attr || load_u32(attr) != DFU_BIONIC_ATTR_MAGIC || size > UINT32_MAX)
        return EINVAL;
    guard = (uint32_t)size;
    memcpy((unsigned char *)attr + offsetof(dfu_bionic_attr, guard_size),
           &guard, sizeof(guard));
    return 0;
}

static int bionic_attr_getguardsize(const void *attr, size_t *size)
{
    dfu_bionic_attr value;
    if (!attr || !size)
        return EINVAL;
    memcpy(&value, attr, sizeof(value));
    if (value.magic != DFU_BIONIC_ATTR_MAGIC)
        return EINVAL;
    *size = value.guard_size;
    return 0;
}

static int bionic_attr_getstack(void *attr, void **stack, size_t *size)
{
    dfu_bionic_attr value;
    if (!attr || !stack || !size)
        return EINVAL;
    memcpy(&value, attr, sizeof(value));
    if (value.magic != DFU_BIONIC_ATTR_MAGIC)
        return EINVAL;
    *stack = value.stack_address;
    *size = value.stack_size;
    return 0;
}

static int bionic_attr_getdetachstate(const void *attr, int *state)
{
    dfu_bionic_attr value;
    if (!attr || !state)
        return EINVAL;
    memcpy(&value, attr, sizeof(value));
    if (value.magic != DFU_BIONIC_ATTR_MAGIC)
        return EINVAL;
    *state = (int)value.detach_state;
    return 0;
}

static int bionic_attr_getstacksize(const void *attr, size_t *size)
{
    dfu_bionic_attr value;
    if (!attr || !size)
        return EINVAL;
    memcpy(&value, attr, sizeof(value));
    if (value.magic != DFU_BIONIC_ATTR_MAGIC)
        return EINVAL;
    *size = value.stack_size;
    return 0;
}

static int bionic_create(void *thread_storage, const void *attr,
                         void *(*start)(void *), void *argument)
{
    pthread_attr_t host_attr;
    pthread_attr_t *host_attr_pointer = NULL;
    dfu_bionic_attr guest_attr;
    pthread_t thread;
    int result;
    if (!thread_storage || !start)
        return EINVAL;
    bionic_diag_sync("thread-create-enter", thread_storage, argument, 0, 0);
    if (attr) {
        memcpy(&guest_attr, attr, sizeof(guest_attr));
        if (guest_attr.magic != DFU_BIONIC_ATTR_MAGIC) {
            return EINVAL;
        }
        /* A caller-supplied stack must be honoured or refused: running the
         * guest start routine on a different stack than the attribute
         * promises changes stack bounds and any stack-relative expectation.
         * The audited owner imports no pthread_attr_setstack, so this only
         * ever refuses an explicitly requested foreign stack. */
        if (guest_attr.stack_address)
            return ENOTSUP;
        result = pthread_attr_init(&host_attr);
        if (result != 0) {
            return result;
        }
        host_attr_pointer = &host_attr;
        if (guest_attr.stack_size)
            result = pthread_attr_setstacksize(&host_attr,
                                               guest_attr.stack_size);
        else
            result = 0;
        /* guard_size was recorded but never applied, so a guest that asked for
         * a different guard silently got glibc's default. */
        if (result == 0)
            result = pthread_attr_setguardsize(&host_attr,
                                               guest_attr.guard_size);
        if (result == 0 && guest_attr.detach_state == PTHREAD_CREATE_DETACHED)
            result = pthread_attr_setdetachstate(&host_attr,
                                                 PTHREAD_CREATE_DETACHED);
        if (result != 0) {
            pthread_attr_destroy(&host_attr);
            return result;
        }
    }
    if (dfu_diag_is_active())
        dfu_diag_emit("thread-create-model", "direct-host-pthread");
    /* The guest callback is also the host pthread start routine.  This is
     * the proven Gunbrick/NextOS ABI: adding a host trampoline changes the
     * first guest frame, stack/TLS observations, cancellation behavior, and
     * callback return path. */
    result = pthread_create(&thread, host_attr_pointer, start, argument);
    if (host_attr_pointer)
        pthread_attr_destroy(&host_attr);
    if (result == 0)
        memcpy(thread_storage, &thread, sizeof(thread));
    bionic_diag_sync("thread-create-return", thread_storage, argument,
                     result, 1);
    return result;
}

static int bionic_getattr_np(uintptr_t thread_value, void *guest_attr)
{
    pthread_attr_t host_attr;
    size_t stack_size = 0;
    void *stack_address = NULL;
    int detach_state = PTHREAD_CREATE_JOINABLE;
    int result;
    pthread_t thread;
    memset(&thread, 0, sizeof(thread));
    memcpy(&thread, &thread_value,
           sizeof(thread) < sizeof(thread_value) ? sizeof(thread)
                                                   : sizeof(thread_value));
    if (!guest_attr)
        return EINVAL;
    result = pthread_getattr_np(thread, &host_attr);
    if (result != 0)
        return result;
    (void)pthread_attr_getstack(&host_attr, &stack_address, &stack_size);
    (void)pthread_attr_getdetachstate(&host_attr, &detach_state);
    (void)pthread_attr_destroy(&host_attr);
    result = bionic_attr_init(guest_attr);
    if (result != 0)
        return result;
    memcpy((unsigned char *)guest_attr + offsetof(dfu_bionic_attr, stack_size),
           &stack_size, sizeof(stack_size));
    memcpy((unsigned char *)guest_attr +
               offsetof(dfu_bionic_attr, stack_address),
           &stack_address, sizeof(stack_address));
    memcpy((unsigned char *)guest_attr +
               offsetof(dfu_bionic_attr, detach_state),
           &detach_state, sizeof(detach_state));
    return 0;
}

/* Bionic keeps pthread_once state inside the guest object: a four-byte int
 * that is PTHREAD_ONCE_INIT (zero) until the routine runs.  glibc's
 * pthread_once_t is the same four zero-initialised bytes, so the guest word is
 * driven directly.  The previous 128-entry address table both refused work
 * after exhaustion (EAGAIN with the initialiser never run) and let a reused
 * address inherit a retired initialisation; keeping the state in the object
 * removes both and matches what Bionic itself does with that word. */
_Static_assert(sizeof(pthread_once_t) == 4,
               "host pthread_once_t must be the Bionic four-byte control word");
_Static_assert(PTHREAD_ONCE_INIT == 0,
               "host PTHREAD_ONCE_INIT must match Bionic's zero-initialised state");
_Static_assert(_Alignof(pthread_once_t) <= 4,
               "guest synchronization objects guarantee four-byte alignment");

static int bionic_once(void *control, void (*routine)(void))
{
    if (!control || !routine)
        return EINVAL;
    if ((uintptr_t)control % _Alignof(pthread_once_t))
        return EINVAL;
    return pthread_once((pthread_once_t *)control, routine);
}

/* Bionic pthread keys are a guest namespace, not a promise that the numeric
 * key can be passed directly to glibc.  Oceanhorn's active AArch64 path uses
 * one real host key per thread and keeps the guest values in a bounded slot
 * array.  This also avoids glibc key zero/reservation details leaking into
 * Android code and preserves isolation when guest keys are created on worker
 * threads.  Guest destructors are deliberately ignored, matching that proven
 * NextOS model; the backing slot array is released by the host key destructor. */
#define DFU_BIONIC_KEY_CAPACITY 1024u
static pthread_key_t bionic_key_base;
static pthread_once_t bionic_key_base_once = PTHREAD_ONCE_INIT;
static int bionic_key_base_init_result;
static pthread_mutex_t bionic_key_namespace_lock = PTHREAD_MUTEX_INITIALIZER;
static unsigned bionic_key_next = 1;

static void bionic_key_slots_destroy(void *opaque)
{
    free(opaque);
}

static void bionic_key_base_init(void)
{
    bionic_key_base_init_result =
        pthread_key_create(&bionic_key_base, bionic_key_slots_destroy);
}

static void **bionic_key_slots(void)
{
    void **slots;

    /* A failed host key creation leaves no valid key. Never read/write a
     * default or stale key belonging to another host subsystem. pthread_once
     * publishes the result; failure remains closed for this process. */
    if (pthread_once(&bionic_key_base_once, bionic_key_base_init) != 0 ||
        bionic_key_base_init_result != 0)
        return NULL;
    slots = pthread_getspecific(bionic_key_base);
    if (!slots) {
        slots = calloc(DFU_BIONIC_KEY_CAPACITY, sizeof(*slots));
        if (!slots || pthread_setspecific(bionic_key_base, slots) != 0) {
            free(slots);
            return NULL;
        }
    }
    return slots;
}

static int bionic_key_create(unsigned int *key, void (*destructor)(void *))
{
    unsigned value;
    (void)destructor;
    if (!key)
        return EINVAL;
    pthread_mutex_lock(&bionic_key_namespace_lock);
    value = bionic_key_next++;
    pthread_mutex_unlock(&bionic_key_namespace_lock);
    if (value >= DFU_BIONIC_KEY_CAPACITY)
        return EAGAIN;
    *key = value;
    return 0;
}

static int bionic_key_valid(unsigned int key)
{
    return key > 0 && key < DFU_BIONIC_KEY_CAPACITY;
}

static int bionic_key_delete(unsigned int key)
{
    return bionic_key_valid(key) ? 0 : EINVAL;
}

static void *bionic_key_getspecific(unsigned int key)
{
    void **slots;
    if (!bionic_key_valid(key))
        return NULL;
    slots = bionic_key_slots();
    return slots ? slots[key] : NULL;
}

static int bionic_key_setspecific(unsigned int key, const void *value)
{
    void **slots;
    if (!bionic_key_valid(key))
        return EINVAL;
    slots = bionic_key_slots();
    if (!slots)
        return ENOMEM;
    slots[key] = (void *)value;
    return 0;
}

#define DFU_BIONIC_SEM_CAPACITY 128u
/* A signal handler must be able to post while its interrupted thread owns
 * bridge_lock. These atomics must never lower to a libatomic lock. */
_Static_assert(ATOMIC_LONG_LOCK_FREE == 2 && ATOMIC_LLONG_LOCK_FREE == 2,
               "semaphore signal lookup requires always-lock-free atomics");
#define DFU_SEM_LIVE (UINT64_C(1) << 31)
#define DFU_SEM_REFS (DFU_SEM_LIVE - 1)
#define DFU_SEM_GENERATION (UINT64_C(1) << 32)

typedef struct dfu_bionic_sem_entry {
    _Atomic uintptr_t guest;
    /* High 32 bits: generation; bit 31: published; low 31 bits: users.
     * A pin excludes destruction/reinitialization of host, even if the
     * lookup is interrupted by another post on the same thread. */
    _Atomic unsigned long long control;
    sem_t host;
} dfu_bionic_sem_entry;
static dfu_bionic_sem_entry sem_entries[DFU_BIONIC_SEM_CAPACITY];

#if defined(DFU_BIONIC_SEMAPHORE_TEST_HOOKS)
static dfu_bionic_semaphore_test_hook semaphore_test_hook;
static void *semaphore_test_argument;

void dfu_bionic_test_set_semaphore_hook(dfu_bionic_semaphore_test_hook hook,
                                        void *argument)
{
    semaphore_test_argument = argument;
    semaphore_test_hook = hook;
}

void dfu_bionic_test_with_bridge_lock(void (*action)(void *), void *argument)
{
    pthread_mutex_lock(&bridge_lock);
    action(argument);
    pthread_mutex_unlock(&bridge_lock);
}
#define SEM_TEST_HOOK(stage, guest) do { \
    if (semaphore_test_hook) \
        semaphore_test_hook(stage, guest, semaphore_test_argument); \
} while (0)
#else
#define SEM_TEST_HOOK(stage, guest) ((void)0)
#endif

static int sem_bridge_error(int error)
{
    errno = error;
    return -1;
}

static void sem_release_guest(void *opaque)
{
    dfu_bionic_sem_entry *entry = opaque;
    atomic_fetch_sub_explicit(&entry->control, 1, memory_order_release);
}

/* No locks, allocation, lazy initialization, or waiting. Only a successful
 * pin permits host access. Recheck identity after pinning: a slot could have
 * been recycled between the first identity load and the control load. The
 * generation prevents a stale CAS from accepting a retired incarnation. */
static dfu_bionic_sem_entry *sem_acquire_guest(const void *guest)
{
    if (!guest)
        return NULL;
    for (size_t index = 0; index < DFU_BIONIC_SEM_CAPACITY; ++index) {
        dfu_bionic_sem_entry *entry = &sem_entries[index];
        if (atomic_load_explicit(&entry->guest, memory_order_acquire) !=
            (uintptr_t)guest)
            continue;
        unsigned long long control = atomic_load_explicit(
            &entry->control, memory_order_acquire);
        while ((control & DFU_SEM_LIVE) &&
               (control & DFU_SEM_REFS) != DFU_SEM_REFS) {
            SEM_TEST_HOOK("before-pin", guest);
            if (atomic_compare_exchange_weak_explicit(
                    &entry->control, &control, control + 1,
                    memory_order_acquire, memory_order_acquire)) {
                if (atomic_load_explicit(&entry->guest,
                                          memory_order_acquire) ==
                    (uintptr_t)guest) {
                    SEM_TEST_HOOK("after-pin", guest);
                    return entry;
                }
                sem_release_guest(entry);
                break;
            }
        }
    }
    return NULL;
}

static int bionic_sem_init(void *guest, int pshared, unsigned value)
{
    dfu_bionic_sem_entry *free_entry = NULL;
    int result = -1;
    int error = ENOMEM;

    if (!guest)
        return sem_bridge_error(EINVAL);
    if (pshared != 0)
        return sem_bridge_error(ENOSYS);
    pthread_mutex_lock(&bridge_lock);
    for (size_t index = 0; index < DFU_BIONIC_SEM_CAPACITY; ++index) {
        dfu_bionic_sem_entry *entry = &sem_entries[index];
        uintptr_t identity = atomic_load_explicit(&entry->guest,
                                                   memory_order_relaxed);
        unsigned long long control = atomic_load_explicit(
            &entry->control, memory_order_acquire);
        if (identity == (uintptr_t)guest) {
            /* Bionic's sem_init stores the new value; it does not treat a
             * second init as a no-op.  Reinitialize in place instead of
             * reporting success while keeping the old count. */
            if (!(control & DFU_SEM_LIVE)) {
                error = EINVAL;
                goto done;
            }
            if (control & DFU_SEM_REFS) {
                /* Some thread is inside an operation on this host semaphore;
                 * changing the count underneath it is not defined. */
                error = EBUSY;
                goto done;
            }
            if (value > (unsigned)SEM_VALUE_MAX) {
                error = EINVAL;
                goto done;
            }
            /* Quiescent: drain whatever the previous initialisation left and
             * publish exactly the requested count. */
            int saved_errno = errno;
            while (sem_trywait(&entry->host) == 0) {
            }
            for (unsigned posted = 0; posted < value; ++posted) {
                if (sem_post(&entry->host) != 0) {
                    error = errno;
                    goto done;
                }
            }
            errno = saved_errno;
            result = 0;
            goto done;
        }
        /* Never wrap the generation into an old incarnation. An exhausted
         * slot is retired permanently after UINT32_MAX registrations. */
        if (!identity && !free_entry &&
            (control >> 32) != UINT32_MAX)
            free_entry = entry;
    }
    if (free_entry) {
        result = sem_init(&free_entry->host, 0, value);
        if (result == 0) {
            unsigned long long generation = atomic_load_explicit(
                &free_entry->control, memory_order_relaxed) +
                DFU_SEM_GENERATION;
            atomic_store_explicit(&free_entry->guest, (uintptr_t)guest,
                                   memory_order_release);
            SEM_TEST_HOOK("before-publish", guest);
            /* Publishes the fully initialized host semaphore. */
            atomic_store_explicit(&free_entry->control,
                                   generation | DFU_SEM_LIVE,
                                   memory_order_release);
        } else {
            error = errno;
        }
    }
done:
    pthread_mutex_unlock(&bridge_lock);
    return result == 0 ? 0 : sem_bridge_error(error);
}

static int bionic_sem_destroy(void *guest)
{
    int result = -1;
    int error = EINVAL;
    if (!guest)
        return sem_bridge_error(EINVAL);
    pthread_mutex_lock(&bridge_lock);
    for (size_t index = 0; index < DFU_BIONIC_SEM_CAPACITY; ++index) {
        dfu_bionic_sem_entry *entry = &sem_entries[index];
        if (atomic_load_explicit(&entry->guest, memory_order_acquire) !=
            (uintptr_t)guest)
            continue;
        unsigned long long control = atomic_load_explicit(
            &entry->control, memory_order_acquire);
        if (!(control & DFU_SEM_LIVE))
            break;
        /* Never wait for an interrupted operation or a blocked waiter. A
         * successful zero-user CAS closes admission before host teardown. */
        if ((control & DFU_SEM_REFS) ||
            !atomic_compare_exchange_strong_explicit(
                &entry->control, &control, control & ~DFU_SEM_LIVE,
                memory_order_acquire, memory_order_relaxed)) {
            error = EBUSY;
            break;
        }
        SEM_TEST_HOOK("retired", guest);
        result = sem_destroy(&entry->host);
        if (result == 0)
            atomic_store_explicit(&entry->guest, 0, memory_order_release);
        else {
            error = errno;
            atomic_store_explicit(&entry->control, control,
                                   memory_order_release);
        }
        break;
    }
    pthread_mutex_unlock(&bridge_lock);
    return result == 0 ? 0 : sem_bridge_error(error);
}

static int bionic_sem_wait(void *guest)
{
    DFU_TRACE_SCOPE(semaphore_timing, DFU_TRACE_SEMAPHORE_WAIT);
    dfu_bionic_sem_entry *entry = sem_acquire_guest(guest);
    int result, error;
    if (!entry)
        return sem_bridge_error(EINVAL);
    /* Deferred pthread cancellation at sem_wait must release the pin. */
    pthread_cleanup_push(sem_release_guest, entry);
    result = sem_wait(&entry->host);
    error = errno;
    pthread_cleanup_pop(1);
    errno = error;
    return result;
}

static int bionic_sem_trywait(void *guest)
{
    dfu_bionic_sem_entry *entry = sem_acquire_guest(guest);
    if (!entry)
        return sem_bridge_error(EINVAL);
    int result = sem_trywait(&entry->host);
    int error = errno;
    sem_release_guest(entry);
    errno = error;
    return result;
}

static int bionic_sem_timedwait(void *guest, const struct timespec *deadline)
{
    DFU_TRACE_SCOPE(semaphore_timing, DFU_TRACE_SEMAPHORE_WAIT);
    dfu_bionic_sem_entry *entry;
    int result, error;
    if (!deadline)
        return sem_bridge_error(EINVAL);
    entry = sem_acquire_guest(guest);
    if (!entry)
        return sem_bridge_error(EINVAL);
    pthread_cleanup_push(sem_release_guest, entry);
    result = sem_timedwait(&entry->host, deadline);
    error = errno;
    pthread_cleanup_pop(1);
    errno = error;
    return result;
}

static int bionic_sem_post(void *guest)
{
    dfu_bionic_sem_entry *entry = sem_acquire_guest(guest);
    if (!entry)
        return sem_bridge_error(EINVAL);
    int result = sem_post(&entry->host);
    int error = errno;
    sem_release_guest(entry);
    errno = error;
    return result;
}

static int bionic_sem_getvalue(void *guest, int *value)
{
    if (!value)
        return sem_bridge_error(EINVAL);
    dfu_bionic_sem_entry *entry = sem_acquire_guest(guest);
    if (!entry)
        return sem_bridge_error(EINVAL);
    int result = sem_getvalue(&entry->host, value);
    int error = errno;
    sem_release_guest(entry);
    errno = error;
    return result;
}

/* Signals 32 and 33 are reserved by glibc for its own NPTL signalling
 * (SIGCANCEL/SIGSETXID) and can never be installed, blocked or delivered
 * through the host sigset_t: sigaddset/sigismember reject them.  Bionic
 * reserves them for its own runtime too (SIGRTMIN is 35), so the guest's set
 * must not claim a bit the bridge cannot honour. */
static int guest_signal_representable(int signal_number)
{
    return signal_number != 32 && signal_number != 33;
}

static int guest_sig_get(const void *set, int signal_number)
{
    uint64_t value = 0;
    if (!set || signal_number < 1 || signal_number > 64)
        return -1;
    memcpy(&value, set, sizeof(value));
    return (value & (UINT64_C(1) << (signal_number - 1))) != 0;
}

static int guest_sig_set(void *set, int signal_number, int enabled)
{
    uint64_t value = 0;
    if (!set || signal_number < 1 || signal_number > 64)
        return EINVAL;
    if (!guest_signal_representable(signal_number))
        return EINVAL;
    memcpy(&value, set, sizeof(value));
    if (enabled)
        value |= UINT64_C(1) << (signal_number - 1);
    else
        value &= ~(UINT64_C(1) << (signal_number - 1));
    memcpy(set, &value, sizeof(value));
    return 0;
}

static int bionic_sigemptyset(void *set)
{
    if (!set)
        return EINVAL;
    uint64_t value = 0;
    memcpy(set, &value, sizeof(value));
    return 0;
}

/* Every representable signal, i.e. all of 1..64 except the two host-reserved
 * ones that sigaddset can never add.  A full 64-bit mask would advertise bits
 * that guest_sig_to_host silently drops. */
#define GUEST_SIG_FULL_MASK \
    (UINT64_MAX & ~((UINT64_C(1) << 31) | (UINT64_C(1) << 32)))

static int bionic_sigfillset(void *set)
{
    if (!set)
        return EINVAL;
    uint64_t value = GUEST_SIG_FULL_MASK;
    memcpy(set, &value, sizeof(value));
    return 0;
}

static int bionic_sigaddset(void *set, int signal_number)
{
    return guest_sig_set(set, signal_number, 1);
}

static int bionic_sigdelset(void *set, int signal_number)
{
    return guest_sig_set(set, signal_number, 0);
}

static void guest_sig_to_host(const void *guest, sigset_t *host)
{
    (void)sigemptyset(host);
    for (int signal_number = 1; signal_number <= 64; ++signal_number) {
        if (guest_signal_representable(signal_number) &&
            guest_sig_get(guest, signal_number) > 0)
            (void)sigaddset(host, signal_number);
    }
}

static void host_sig_to_guest(const sigset_t *host, void *guest)
{
    uint64_t value = 0;
    for (int signal_number = 1; signal_number <= 64; ++signal_number) {
        if (sigismember(host, signal_number) == 1)
            value |= UINT64_C(1) << (signal_number - 1);
    }
    if (guest)
        memcpy(guest, &value, sizeof(value));
}

static int bionic_pthread_sigmask(int how, const void *set, void *old_set)
{
    sigset_t host_set;
    sigset_t host_old;
    const sigset_t *set_pointer = NULL;
    if (dfu_diag_is_active()) {
        uint64_t guest_value = 0;
        char value[160];
        if (set)
            memcpy(&guest_value, set, sizeof(guest_value));
        (void)snprintf(value, sizeof(value), "how=%d set=0x%" PRIx64,
                       how, guest_value);
        dfu_diag_emit("bionic-pthread-sigmask", value);
    }
    if (set) {
        guest_sig_to_host(set, &host_set);
        set_pointer = &host_set;
    }
    int result = pthread_sigmask(how, set_pointer, old_set ? &host_old : NULL);
    if (result == 0 && old_set)
        host_sig_to_guest(&host_old, old_set);
    return result;
}

static int bionic_sigsuspend(const void *set)
{
    sigset_t host;
    if (!set)
        return EINVAL;
    guest_sig_to_host(set, &host);
    return sigsuspend(&host);
}

typedef struct dfu_bionic_stack {
    void *sp;
    int flags;
    size_t size;
} dfu_bionic_stack;

static int bionic_sigaltstack(const dfu_bionic_stack *guest_stack,
                              dfu_bionic_stack *guest_old_stack)
{
    stack_t host_stack;
    stack_t host_old;
    stack_t *stack_pointer = NULL;
    int result;

    if (guest_stack) {
        memset(&host_stack, 0, sizeof(host_stack));
        host_stack.ss_sp = guest_stack->sp;
        host_stack.ss_flags = guest_stack->flags;
        host_stack.ss_size = guest_stack->size;
        stack_pointer = &host_stack;
    }
    result = sigaltstack(stack_pointer, guest_old_stack ? &host_old : NULL);
    if (dfu_diag_is_active()) {
        char value[192];
        (void)snprintf(value, sizeof(value),
                       "stack=%p flags=%d size=%zu old=%p result=%d errno=%d",
                       guest_stack ? guest_stack->sp : NULL,
                       guest_stack ? guest_stack->flags : 0,
                       guest_stack ? guest_stack->size : 0,
                       (void *)guest_old_stack, result, result == 0 ? 0 : errno);
        dfu_diag_emit("bionic-sigaltstack", value);
    }
    if (result == 0 && guest_old_stack) {
        guest_old_stack->sp = host_old.ss_sp;
        guest_old_stack->flags = host_old.ss_flags;
        guest_old_stack->size = host_old.ss_size;
    }
    return result;
}

static void (*bionic_signal(int signal_number, void (*handler)(int)))(int)
{
    if (dfu_diag_is_active()) {
        char value[160];
        (void)snprintf(value, sizeof(value), "signal=%d handler=%p",
                       signal_number, (const void *)handler);
        dfu_diag_emit("bionic-signal", value);
    }
    return signal(signal_number, handler);
}

/* Android arm64's sigaction layout is not the glibc layout.  In particular,
 * Bionic places the 32-bit flags word first, followed by padding and the
 * handler pointer, then its compact 64-bit mask and restorer pointer.  Reading
 * this as {handler, mask, flags, ...} turns the flags word into a function
 * pointer; the Oceanhorn Unity 2022 reference demonstrated that exact failure
 * mode as a SIGSEGV at 0x7f10000004. */
typedef struct dfu_bionic_sigaction {
    uint32_t flags;
    uint32_t reserved;
    void *handler;
    uint64_t mask;
    void *restorer;
} dfu_bionic_sigaction;

static void guest_action_to_host(const dfu_bionic_sigaction *guest,
                                 struct sigaction *host)
{
    memset(host, 0, sizeof(*host));
    if (guest->flags & SA_SIGINFO)
        host->sa_sigaction = (void (*)(int, siginfo_t *, void *))guest->handler;
    else
        host->sa_handler = (void (*)(int))guest->handler;
    host->sa_flags = (int)guest->flags;
    uint64_t mask = guest->mask;
    memcpy(&host->sa_mask, &mask,
           sizeof(mask) < sizeof(host->sa_mask) ? sizeof(mask)
                                                 : sizeof(host->sa_mask));
}

static void host_action_to_guest(const struct sigaction *host,
                                 dfu_bionic_sigaction *guest)
{
    memset(guest, 0, sizeof(*guest));
    guest->handler = (host->sa_flags & SA_SIGINFO)
                         ? (void *)host->sa_sigaction
                         : (void *)host->sa_handler;
    guest->flags = (uint32_t)host->sa_flags;
    memcpy(&guest->mask, &host->sa_mask,
           sizeof(guest->mask) < sizeof(host->sa_mask)
               ? sizeof(guest->mask)
               : sizeof(host->sa_mask));
}

static int bionic_sigaction(int signal_number,
                            const dfu_bionic_sigaction *action,
                            dfu_bionic_sigaction *old_action)
{
    struct sigaction host_action;
    struct sigaction host_old;
    struct sigaction *action_pointer = NULL;
    if (action) {
        guest_action_to_host(action, &host_action);
        action_pointer = &host_action;
    }

    if (dfu_diag_is_active()) {
        char value[192];
        (void)snprintf(value, sizeof(value),
                       "signal=%d action=%p handler=%p flags=0x%" PRIx32,
                       signal_number, (const void *)action,
                       action ? (const void *)action->handler : NULL,
                       action ? action->flags : 0);
        dfu_diag_emit("bionic-sigaction", value);
    }
    int result = sigaction(signal_number, action_pointer,
                           old_action ? &host_old : NULL);
    if (result == 0 && old_action)
        host_action_to_guest(&host_old, old_action);
    return result;
}

static size_t bionic_strlcpy(char *destination, const char *source,
                            size_t destination_size)
{
    size_t source_length = source ? strlen(source) : 0;
    if (destination && destination_size) {
        size_t count = source_length < destination_size - 1
                           ? source_length
                           : destination_size - 1;
        if (count && source)
            memcpy(destination, source, count);
        destination[count] = '\0';
    }
    return source_length;
}

static int bionic_fd_isset(int fd, const fd_set *set, size_t set_size)
{
    if (!set || set_size < sizeof(*set))
        return 0;
    return FD_ISSET(fd, set) ? 1 : 0;
}

static void bionic_fd_set(int fd, fd_set *set, size_t set_size)
{
    if (set && set_size >= sizeof(*set))
        FD_SET(fd, set);
}

static void *bionic_memmove_chk(void *destination, const void *source,
                                size_t size, size_t destination_size)
{
    if (size > destination_size)
        abort();
    return memmove(destination, source, size);
}

static size_t bionic_strlen_chk(const char *text, size_t maximum)
{
    size_t length = text ? strnlen(text, maximum) : 0;
    if (text && length == maximum)
        abort();
    return length;
}

static int bionic_vsnprintf_chk(char *destination, size_t size, int flags,
                                size_t object_size, const char *format,
                                va_list arguments)
{
    (void)flags;
    if (size > object_size)
        abort();
    return vsnprintf(destination, size, format, arguments);
}

static int bionic_android_log_vprint(int priority, const char *tag,
                                     const char *format, va_list arguments)
{
    (void)priority;
    if (!format)
        return -1;
    fprintf(stderr, "[%s] ", tag ? tag : "android");
    int result = vfprintf(stderr, format, arguments);
    fputc('\n', stderr);
    return result;
}

static int bionic_android_log_print(int priority, const char *tag,
                                    const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    int result = bionic_android_log_vprint(priority, tag, format, arguments);
    va_end(arguments);
    return result;
}

static int bionic_android_log_write(int priority, const char *tag,
                                    const char *text)
{
    return bionic_android_log_print(priority, tag, "%s", text ? text : "");
}

/* Bionic publishes the abort message in a magic read-only segment so a crash
 * handler can recover it.  Keep the most recent text in loader-owned storage
 * and emit it as a dormant receipt; it is written on a fatal path, so it takes
 * no lock and never allocates. */
#define DFU_BIONIC_ABORT_MESSAGE_MAX 512u
static char bionic_abort_message[DFU_BIONIC_ABORT_MESSAGE_MAX];

static void bionic_set_abort_message(const char *message)
{
    if (!message)
        return;
    (void)snprintf(bionic_abort_message, sizeof(bionic_abort_message), "%s",
                   message);
    dfu_diag_emit("bionic-abort-message", bionic_abort_message);
}

typedef struct dfu_bionic_property {
    char name[96];
    char value[PROP_VALUE_MAX];
} dfu_bionic_property;

/* The property API is a query boundary, not a claim that Linux has Android
 * system properties.  Keep a small deterministic table with environment
 * overrides for values Unity commonly probes during startup. */
static dfu_bionic_property property_table[25];
static pthread_once_t property_once = PTHREAD_ONCE_INIT;

static void bionic_properties_init(void)
{
    static const char *const names[] = {
        "ro.build.version.sdk", "ro.product.cpu.abi",
        "ro.product.cpu.abilist", "ro.product.cpu.abi2",
        "ro.product.model", "ro.product.manufacturer", "ro.product.brand",
        "ro.product.device", "ro.product.name", "ro.product.board",
        "ro.build.version.release", "ro.build.id", "ro.build.type",
        "ro.build.tags", "ro.build.fingerprint", "ro.debuggable",
        "ro.secure", "ro.arch", "debug.egl.hw", "ro.opengles.version",
        "persist.sys.locale", "ro.product.locale", "debug.hwui.renderer",
        "ro.hardware", "ro.board.platform",
    };
    static const char *const env_names[] = {
        "DFU_ANDROID_SDK", "DFU_ANDROID_ABI", "DFU_ANDROID_ABILIST",
        "DFU_ANDROID_ABI2", "DFU_ANDROID_MODEL",
        "DFU_ANDROID_MANUFACTURER", "DFU_ANDROID_BRAND",
        "DFU_ANDROID_DEVICE", "DFU_ANDROID_PRODUCT", "DFU_ANDROID_BOARD",
        "DFU_ANDROID_RELEASE", "DFU_ANDROID_BUILD_ID",
        "DFU_ANDROID_BUILD_TYPE", "DFU_ANDROID_BUILD_TAGS",
        "DFU_ANDROID_FINGERPRINT", "DFU_ANDROID_DEBUGGABLE",
        "DFU_ANDROID_SECURE", "DFU_ANDROID_ARCH", "DFU_ANDROID_EGL_HW",
        "DFU_ANDROID_GLES_VERSION", "DFU_ANDROID_LOCALE",
        "DFU_ANDROID_PRODUCT_LOCALE", "DFU_ANDROID_RENDERER",
        "DFU_ANDROID_HARDWARE", "DFU_ANDROID_PLATFORM",
    };
    static const char *const defaults[] = {
        "33", "arm64-v8a", "arm64-v8a", "", "DFU Linux Port", "DFU",
        "DFU", "linux-aarch64", "dfu-linux", "linux-aarch64", "13", "DFU",
        "user", "release-keys", "dfu/linux-aarch64:13/DFU/1:user/release-keys",
        "0", "1", "arm64", "1", "196608", "en-US", "en-US", "opengles",
        "linux-aarch64", "linux-aarch64",
    };
    const size_t count = sizeof(names) / sizeof(names[0]);
    _Static_assert(sizeof(env_names) / sizeof(env_names[0]) ==
                       sizeof(names) / sizeof(names[0]),
                   "Bionic property environment table drift");
    _Static_assert(sizeof(defaults) / sizeof(defaults[0]) ==
                       sizeof(names) / sizeof(names[0]),
                   "Bionic property default table drift");
    for (size_t index = 0; index < count; ++index) {
        snprintf(property_table[index].name,
                 sizeof(property_table[index].name), "%s", names[index]);
        const char *value = getenv(env_names[index]);
        if (!value)
            value = defaults[index];
        snprintf(property_table[index].value,
                 sizeof(property_table[index].value), "%s", value);
    }
}

static const void *bionic_property_find(const char *name)
{
    if (!name)
        return NULL;
    (void)pthread_once(&property_once, bionic_properties_init);
    for (size_t index = 0; index < sizeof(property_table) /
                                  sizeof(property_table[0]); ++index) {
        if (strcmp(property_table[index].name, name) == 0)
            return &property_table[index];
    }
    return NULL;
}

static int bionic_property_get(const char *name, char *value)
{
    const dfu_bionic_property *property = bionic_property_find(name);
    if (!value)
        return 0;
    if (!property) {
        value[0] = '\0';
        return 0;
    }
    snprintf(value, PROP_VALUE_MAX, "%s", property->value);
    return (int)strlen(value);
}

static int bionic_property_read(const void *opaque, char *name,
                                char *value)
{
    const dfu_bionic_property *property = opaque;
    if (!property)
        return 0;
    /* Bionic's contract is __system_property_read(pi, char name[PROP_NAME_MAX],
     * char value[PROP_VALUE_MAX]); PROP_NAME_MAX is 32. Writing up to 96 bytes
     * into that buffer overruns the guest's frame as soon as a property name
     * reaches 32 characters. */
    if (name) {
        /* Copy at most PROP_NAME_MAX-1 bytes; a formatted copy makes the
         * compiler (rightly) flag a possible truncation of a 96-byte source. */
        size_t length = strlen(property->name);
        if (length > 31)
            length = 31;
        memcpy(name, property->name, length);
        name[length] = '\0';
    }
    if (value)
        snprintf(value, PROP_VALUE_MAX, "%s", property->value);
    return (int)strlen(property->value);
}

static int *bionic_errno(void)
{
    return __errno_location();
}

static long bionic_gettid(void)
{
#ifdef SYS_gettid
    return syscall(SYS_gettid);
#else
    return (long)pthread_self();
#endif
}

/* Android's legacy LP64 Bionic FILE is 152 bytes and is not glibc's FILE.
 * __sF is an array of three such records.  Keep the guest-visible layout in
 * loader-owned storage and translate only the standard-stream identities when
 * a FILE-taking operation crosses into glibc.  FILEs returned by host fopen
 * remain host FILEs and are accepted by the same translation boundary. */
typedef struct dfu_bionic_file_buffer {
    unsigned char *base;
    size_t size;
} dfu_bionic_file_buffer;

typedef struct dfu_bionic_file {
    unsigned char *position;
    int32_t read_space;
    int32_t write_space;
    int32_t flags;
    int32_t descriptor;
    dfu_bionic_file_buffer buffer;
    int32_t line_buffer_size;
    void *cookie;
    int (*close)(void *);
    int (*read)(void *, char *, int);
    int64_t (*seek)(void *, int64_t, int);
    int (*write)(void *, const char *, int);
    dfu_bionic_file_buffer extension;
    unsigned char *saved_position;
    int32_t saved_read_space;
    unsigned char ungetc_buffer[3];
    unsigned char getc_buffer[1];
    dfu_bionic_file_buffer line_buffer;
    int32_t block_size;
    int64_t reserved_offset;
} dfu_bionic_file;

_Static_assert(sizeof(dfu_bionic_file) == 152,
               "Bionic LP64 FILE layout must remain 152 bytes");

static dfu_bionic_file bionic_standard_files[3] = {
    { .flags = 0x0004, .descriptor = 0 },
    { .flags = 0x0008, .descriptor = 1 },
    { .flags = 0x000a, .descriptor = 2 },
};

static void *bionic_standard_stream_values[3] = {
    &bionic_standard_files[0],
    &bionic_standard_files[1],
    &bionic_standard_files[2],
};

static int bionic_is_standard_stream(void *stream)
{
    return stream == (void *)&bionic_standard_files[0] ||
           stream == (void *)&bionic_standard_files[1] ||
           stream == (void *)&bionic_standard_files[2];
}

static FILE *bionic_host_file(void *stream)
{
    if (stream == (void *)&bionic_standard_files[0])
        return stdin;
    if (stream == (void *)&bionic_standard_files[1])
        return stdout;
    if (stream == (void *)&bionic_standard_files[2])
        return stderr;
    return (FILE *)stream;
}

/* Keep the common scalar file ABI explicit at the Bionic boundary.  These
 * wrappers are also the narrow diagnostic point for the first owner-data
 * file; they delegate directly to glibc and do not rewrite the path or bytes. */
static int bionic_open(const char *path, int flags, ...)
{
    char redirect[PATH_MAX];
    const char *effective_path =
        open_path_is_read_only(flags)
            ? asset_redirect_path(path, redirect, sizeof(redirect))
            : NULL;
    int descriptor;
    int saved_errno;
    int preflight_access = -1;
    int preflight_stat = -1;
    struct stat metadata_status;
    memset(&metadata_status, 0, sizeof(metadata_status));
    if (!effective_path)
        effective_path = path;
    if (is_metadata_path(path) || is_metadata_path(effective_path)) {
        preflight_access = access(effective_path, R_OK);
        preflight_stat = stat(effective_path, &metadata_status);
    }
    if (flags & O_CREAT) {
        va_list arguments;
        mode_t mode;
        va_start(arguments, flags);
        mode = va_arg(arguments, mode_t);
        va_end(arguments);
        descriptor = open(effective_path, flags, mode);
    } else {
        descriptor = open(effective_path, flags);
    }
    saved_errno = errno;
    if (is_metadata_path(path) || is_metadata_path(effective_path)) {
        char detail[192];
        (void)snprintf(detail, sizeof(detail),
                       "op=open path=%s flags=0x%x access=%d stat=%d size=%jd fd=%d errno=%d",
                       path, flags, preflight_access, preflight_stat,
                       (intmax_t)metadata_status.st_size, descriptor,
                       descriptor >= 0 ? 0 : saved_errno);
        emit_metadata_io("open", detail);
        if (descriptor >= 0)
            DIAG_FD_SET(metadata_fd, descriptor);
    }
    if (is_addressable_asset_path(path) ||
        is_addressable_asset_path(effective_path)) {
        char detail[384];
        (void)snprintf(detail, sizeof(detail),
                       "op=open path=%s resolved=%s root=%s flags=0x%x fd=%d errno=%d",
                       path ? path : "", effective_path ? effective_path : "",
                       asset_redirect_served_root ? asset_redirect_served_root
                                                  : "none",
                       flags, descriptor, descriptor >= 0 ? 0 : saved_errno);
        emit_addressable_io("open", detail);
        if (descriptor >= 0) {
            DIAG_FD_SET(addressable_fd, descriptor);
            DIAG_FD_SET(addressable_read_reported, 0);
        }
    }
    return descriptor;
}

static int bionic_access(const char *path, int mode)
{
    char redirect[PATH_MAX];
    const char *effective_path = asset_redirect_path(path, redirect,
                                                     sizeof(redirect));
    return access(effective_path ? effective_path : path, mode);
}

static int bionic_stat(const char *path, struct stat *status)
{
    char redirect[PATH_MAX];
    const char *effective_path = asset_redirect_path(path, redirect,
                                                     sizeof(redirect));
    return stat(effective_path ? effective_path : path, status);
}

static int bionic_lstat(const char *path, struct stat *status)
{
    char redirect[PATH_MAX];
    const char *effective_path = asset_redirect_path(path, redirect,
                                                     sizeof(redirect));
    return lstat(effective_path ? effective_path : path, status);
}

static ssize_t bionic_read(int descriptor, void *buffer, size_t count)
{
    ssize_t result = read(descriptor, buffer, count);
    if (descriptor >= 0 && descriptor == DIAG_FD_GET(metadata_fd)) {
        int saved_errno = errno;
        unsigned int magic = 0;
        /* Only bytes the kernel actually returned may be read back; a zero or
         * failed read wrote nothing and must not consume the guest buffer. */
        size_t copy_size = 0;
        if (result > 0)
            copy_size = (size_t)result < sizeof(magic) ? (size_t)result
                                                       : sizeof(magic);
        if (copy_size)
            memcpy(&magic, buffer, copy_size);
        char detail[192];
        (void)snprintf(detail, sizeof(detail),
                       "op=read fd=%d count=%zu result=%zd magic=%08x errno=%d",
                       descriptor, count, result, magic,
                       result >= 0 ? 0 : saved_errno);
        emit_metadata_io("read", detail);
    }
    if (descriptor >= 0 && descriptor == DIAG_FD_GET(addressable_fd) &&
        !DIAG_FD_GET(addressable_read_reported)) {
        char detail[192];
        (void)snprintf(detail, sizeof(detail),
                       "op=read fd=%d count=%zu result=%zd errno=%d",
                       descriptor, count, result,
                       result >= 0 ? 0 : errno);
        emit_addressable_io("read", detail);
        DIAG_FD_SET(addressable_read_reported, 1);
    }
    return result;
}

static int bionic_close(int descriptor)
{
    int result = close(descriptor);
    if (descriptor >= 0 && descriptor == DIAG_FD_GET(metadata_fd)) {
        int saved_errno = errno;
        char detail[160];
        (void)snprintf(detail, sizeof(detail), "op=close fd=%d result=%d errno=%d",
                       descriptor, result, result == 0 ? 0 : saved_errno);
        emit_metadata_io("close", detail);
        DIAG_FD_SET(metadata_fd, -1);
    }
    if (descriptor >= 0 && descriptor == DIAG_FD_GET(addressable_fd)) {
        char detail[160];
        (void)snprintf(detail, sizeof(detail),
                       "op=close fd=%d result=%d errno=%d", descriptor,
                       result, result == 0 ? 0 : errno);
        emit_addressable_io("close", detail);
        DIAG_FD_SET(addressable_fd, -1);
        DIAG_FD_SET(addressable_read_reported, 0);
    }
    return result;
}

static int bionic_unlink(const char *path)
{
    int result = unlink(path);
    if (is_owner_data_path(path)) {
        int saved_errno = errno;
        char detail[256];
        (void)snprintf(detail, sizeof(detail),
                       "op=unlink path=%s result=%d errno=%d", path, result,
                       result == 0 ? 0 : saved_errno);
        emit_metadata_io("unlink", detail);
    }
    return result;
}

static int bionic_rename(const char *old_path, const char *new_path)
{
    int result = rename(old_path, new_path);
    if (is_owner_data_path(old_path) || is_owner_data_path(new_path)) {
        int saved_errno = errno;
        char detail[256];
        (void)snprintf(detail, sizeof(detail),
                       "op=rename old=%s new=%s result=%d errno=%d", old_path,
                       new_path, result, result == 0 ? 0 : saved_errno);
        emit_metadata_io("rename", detail);
    }
    return result;
}

static int bionic_rmdir(const char *path)
{
    int result = rmdir(path);
    if (is_owner_data_path(path) ||
        (path && (strstr(path, "/owner-files") != NULL ||
                  strstr(path, "/runtime-files") != NULL))) {
        int saved_errno = errno;
        char detail[256];
        (void)snprintf(detail, sizeof(detail), "op=rmdir path=%s result=%d errno=%d",
                       path, result, result == 0 ? 0 : saved_errno);
        emit_metadata_io("rmdir", detail);
    }
    return result;
}

static void *bionic_mmap(void *address, size_t length, int protection,
                         int flags, int descriptor, off_t offset)
{
    void *result = mmap(address, length, protection, flags, descriptor, offset);
    if (descriptor >= 0 && descriptor == DIAG_FD_GET(metadata_fd)) {
        int saved_errno = errno;
        char detail[192];
        (void)snprintf(detail, sizeof(detail),
                       "op=mmap fd=%d length=%zu result=%p errno=%d", descriptor,
                       length, result, result == MAP_FAILED ? saved_errno : 0);
        emit_metadata_io("mmap", detail);
    }
    return result;
}

static void *bionic_fopen(const char *path, const char *mode)
{
    char redirect[PATH_MAX];
    const char *effective_path =
        fopen_mode_is_read_only(mode)
            ? asset_redirect_path(path, redirect, sizeof(redirect))
            : NULL;
    FILE *stream = fopen(effective_path ? effective_path : path, mode);
    if (is_metadata_path(path) || is_metadata_path(effective_path)) {
        int descriptor = stream ? fileno(stream) : -1;
        int saved_errno = errno;
        char detail[192];
        (void)snprintf(detail, sizeof(detail),
                       "op=fopen path=%s fd=%d result=%s errno=%d", path,
                       descriptor, stream ? "hit" : "miss",
                       stream ? 0 : saved_errno);
        emit_metadata_io("fopen", detail);
        if (descriptor >= 0)
            DIAG_FD_SET(metadata_fd, descriptor);
    }
    if (is_addressable_asset_path(path) ||
        is_addressable_asset_path(effective_path)) {
        int descriptor = stream ? fileno(stream) : -1;
        int saved_errno = errno;
        char detail[384];
        (void)snprintf(detail, sizeof(detail),
                       "op=fopen path=%s resolved=%s root=%s fd=%d result=%s errno=%d",
                       path ? path : "", effective_path ? effective_path : "",
                       asset_redirect_served_root ? asset_redirect_served_root
                                                  : "none",
                       descriptor, stream ? "hit" : "miss",
                       stream ? 0 : saved_errno);
        emit_addressable_io("fopen", detail);
        if (descriptor >= 0) {
            DIAG_FD_SET(addressable_fd, descriptor);
            DIAG_FD_SET(addressable_read_reported, 0);
        }
    }
    return (void *)stream;
}

static int bionic_fclose(void *stream)
{
    int descriptor;
    int result;

    if (bionic_is_standard_stream(stream)) {
        /* The host owns fds 0/1/2 and glibc's own FILE objects for them; a
         * real close would unregister the host stream while the guest still
         * holds this placeholder, and a reused fd would then receive the
         * host's buffered flush at exit.  Flush what the guest wrote and
         * report the truth instead of a success that closed nothing. */
        (void)fflush(bionic_host_file(stream));
        errno = EBUSY;
        return EOF;
    }
    descriptor = fileno(bionic_host_file(stream));
    result = fclose(bionic_host_file(stream));
    if (descriptor >= 0 && descriptor == DIAG_FD_GET(addressable_fd)) {
        char detail[160];
        (void)snprintf(detail, sizeof(detail),
                       "op=fclose fd=%d result=%d errno=%d", descriptor,
                       result, result == 0 ? 0 : errno);
        emit_addressable_io("close", detail);
        DIAG_FD_SET(addressable_fd, -1);
        DIAG_FD_SET(addressable_read_reported, 0);
    }
    return result;
}

static size_t bionic_fread(void *destination, size_t size, size_t count,
                           void *stream)
{
    FILE *host_stream = bionic_host_file(stream);
    size_t result = fread(destination, size, count, host_stream);
    if (!DIAG_FD_GET(addressable_read_reported) &&
        fileno(host_stream) == DIAG_FD_GET(addressable_fd)) {
        char detail[192];
        (void)snprintf(detail, sizeof(detail),
                       "op=fread fd=%d size=%zu count=%zu result=%zu",
                       DIAG_FD_GET(addressable_fd), size, count, result);
        emit_addressable_io("read", detail);
        DIAG_FD_SET(addressable_read_reported, 1);
    }
    return result;
}

static size_t bionic_fwrite(const void *source, size_t size, size_t count,
                            void *stream)
{
    return fwrite(source, size, count, bionic_host_file(stream));
}

static int bionic_fflush(void *stream)
{
    return fflush(stream ? bionic_host_file(stream) : NULL);
}

static int bionic_fprintf(void *stream, const char *format, ...)
{
    va_list arguments;
    int result;
    va_start(arguments, format);
    result = vfprintf(bionic_host_file(stream), format, arguments);
    va_end(arguments);
    return result;
}

static int bionic_vfprintf(void *stream, const char *format,
                           va_list arguments)
{
    return vfprintf(bionic_host_file(stream), format, arguments);
}

static int bionic_fputc(int character, void *stream)
{
    return fputc(character, bionic_host_file(stream));
}

static int bionic_fputs(const char *text, void *stream)
{
    return fputs(text, bionic_host_file(stream));
}

static int bionic_fgetc(void *stream)
{
    return fgetc(bionic_host_file(stream));
}

static char *bionic_fgets(char *destination, int size, void *stream)
{
    return fgets(destination, size, bionic_host_file(stream));
}

static int bionic_feof(void *stream)
{
    return feof(bionic_host_file(stream));
}

static int bionic_ferror(void *stream)
{
    return ferror(bionic_host_file(stream));
}

static void bionic_clearerr(void *stream)
{
    clearerr(bionic_host_file(stream));
}

static int bionic_fileno(void *stream)
{
    return fileno(bionic_host_file(stream));
}

static int bionic_setvbuf(void *stream, char *buffer, int mode, size_t size)
{
    return setvbuf(bionic_host_file(stream), buffer, mode, size);
}

static int bionic_fseek(void *stream, long offset, int origin)
{
    return fseek(bionic_host_file(stream), offset, origin);
}

static long bionic_ftell(void *stream)
{
    return ftell(bionic_host_file(stream));
}

static int bionic_fseeko(void *stream, off_t offset, int origin)
{
    return fseeko(bionic_host_file(stream), offset, origin);
}

static off_t bionic_ftello(void *stream)
{
    return ftello(bionic_host_file(stream));
}

static void bionic_rewind(void *stream)
{
    rewind(bionic_host_file(stream));
}

static int bionic_ungetc(int character, void *stream)
{
    return ungetc(character, bionic_host_file(stream));
}

static int bionic_fscanf(void *stream, const char *format, ...)
{
    va_list arguments;
    int result;
    va_start(arguments, format);
    result = vfscanf(bionic_host_file(stream), format, arguments);
    va_end(arguments);
    return result;
}

extern char **environ;

/* Bionic exports pointer-valued BSD-style character tables.  Returning
 * glibc's __ctype_b_loc() address here is not ABI-compatible: its entries are
 * 16-bit glibc classes in thread-local storage, while Unity's Android code
 * indexes an 8-bit Bionic table at [character + 1].  Keep the table and the
 * pointer variables in loader-owned storage, as the active Oceanhorn and
 * Gunbrick AArch64 implementations do. */
static unsigned char bionic_ctype_table[257];
static unsigned char bionic_tolower_table[257];
static unsigned char bionic_toupper_table[257];
static const unsigned char *bionic_ctype_ptr = bionic_ctype_table;
static const unsigned char *bionic_tolower_ptr = bionic_tolower_table;
static const unsigned char *bionic_toupper_ptr = bionic_toupper_table;
static pthread_once_t bionic_ctype_once = PTHREAD_ONCE_INIT;

static void bionic_ctype_init(void)
{
    bionic_ctype_table[0] = 0;
    bionic_tolower_table[0] = 0;
    bionic_toupper_table[0] = 0;
    for (int character = 0; character < 256; ++character) {
        unsigned char classes = 0;
        if (isupper(character))
            classes |= 0x01; /* _U */
        if (islower(character))
            classes |= 0x02; /* _L */
        if (isdigit(character))
            classes |= 0x04; /* _N */
        if (isspace(character))
            classes |= 0x08; /* _S */
        if (ispunct(character))
            classes |= 0x10; /* _P */
        if (iscntrl(character))
            classes |= 0x20; /* _C */
        if (isxdigit(character) && !isdigit(character))
            classes |= 0x40; /* _X */
        if (character == ' ')
            classes |= 0x80; /* _B */
        bionic_ctype_table[character + 1] = classes;
        bionic_tolower_table[character + 1] =
            (unsigned char)tolower(character);
        bionic_toupper_table[character + 1] =
            (unsigned char)toupper(character);
    }
}

static int bionic_ctype_ready(void)
{
    return pthread_once(&bionic_ctype_once, bionic_ctype_init) == 0;
}

void *dfu_bionic_data_lookup(const char *name)
{
    if (!name)
        return NULL;
    if (strcmp(name, "environ") == 0)
        return &environ;
    if (strcmp(name, "__sF") == 0)
        return bionic_standard_files;
    if (strcmp(name, "stdin") == 0)
        return &bionic_standard_stream_values[0];
    if (strcmp(name, "stdout") == 0)
        return &bionic_standard_stream_values[1];
    if (strcmp(name, "stderr") == 0)
        return &bionic_standard_stream_values[2];
    if (strcmp(name, "_ctype_") == 0)
        return bionic_ctype_ready() ? (void *)&bionic_ctype_ptr : NULL;
    if (strcmp(name, "_tolower_tab_") == 0)
        return bionic_ctype_ready() ? (void *)&bionic_tolower_ptr : NULL;
    if (strcmp(name, "_toupper_tab_") == 0)
        return bionic_ctype_ready() ? (void *)&bionic_toupper_ptr : NULL;
    return NULL;
}

int dfu_bionic_is_weak_zero_symbol(const char *name)
{
    static const char *const names[] = {
        "AHardwareBuffer_acquire", "AHardwareBuffer_describe",
        "AHardwareBuffer_release", "AImageReader_acquireLatestImage",
        "AImageReader_delete", "AImageReader_getWindow",
        "AImageReader_newWithUsage", "AImageReader_setBufferRemovedListener",
        "AImageReader_setImageListener", "AImage_delete",
        "AImage_deleteAsync", "AImage_getHardwareBuffer",
        "AImage_getTimestamp", "AImage_getWidth",
        "AMEDIAFORMAT_KEY_COLOR_RANGE", "AMEDIAFORMAT_KEY_COLOR_STANDARD",
        "AMEDIAFORMAT_KEY_ENCODER_DELAY", "AMEDIAFORMAT_KEY_ROTATION",
        "AMEDIAFORMAT_KEY_SLICE_HEIGHT", "AMediaCodec_setOutputSurface",
        "AMediaDataSource_delete", "AMediaDataSource_new",
        "AMediaDataSource_setClose", "AMediaDataSource_setGetSize",
        "AMediaDataSource_setReadAt", "AMediaDataSource_setUserdata",
        "AMediaExtractor_setDataSourceCustom", "ANativeWindow_toSurface",
        "_ZTH15gDeferredAction",
    };
    if (!name)
        return 0;
    for (size_t index = 0; index < sizeof(names) / sizeof(names[0]); ++index) {
        if (strcmp(name, names[index]) == 0)
            return 1;
    }
    return 0;
}

void *dfu_bionic_lookup(const char *name)
{
    if (!name)
        return NULL;

#define DFU_BIONIC_PUBLIC(public_name, symbol) \
    if (strcmp(name, public_name) == 0) return (void *)(symbol)

    DFU_BIONIC_PUBLIC("sysconf", bionic_sysconf);

    /* pthread synchronization and attributes */
    DFU_BIONIC_PUBLIC("pthread_mutexattr_init", bionic_mutexattr_init);
    DFU_BIONIC_PUBLIC("pthread_mutexattr_destroy", bionic_mutexattr_destroy);
    DFU_BIONIC_PUBLIC("pthread_mutexattr_settype", bionic_mutexattr_settype);
    DFU_BIONIC_PUBLIC("pthread_mutex_init", bionic_mutex_init);
    DFU_BIONIC_PUBLIC("pthread_mutex_destroy", bionic_mutex_destroy);
    DFU_BIONIC_PUBLIC("pthread_mutex_lock", bionic_mutex_lock);
    DFU_BIONIC_PUBLIC("pthread_mutex_trylock", bionic_mutex_trylock);
    DFU_BIONIC_PUBLIC("pthread_mutex_unlock", bionic_mutex_unlock);
    DFU_BIONIC_PUBLIC("pthread_cond_init", bionic_cond_init);
    DFU_BIONIC_PUBLIC("pthread_cond_destroy", bionic_cond_destroy);
    DFU_BIONIC_PUBLIC("pthread_cond_wait", bionic_cond_wait);
    DFU_BIONIC_PUBLIC("pthread_cond_timedwait", bionic_cond_timedwait);
    DFU_BIONIC_PUBLIC("pthread_cond_signal", bionic_cond_signal);
    DFU_BIONIC_PUBLIC("pthread_cond_broadcast", bionic_cond_broadcast);
    DFU_BIONIC_PUBLIC("pthread_condattr_init", bionic_condattr_init);
    DFU_BIONIC_PUBLIC("pthread_condattr_destroy", bionic_condattr_destroy);
    DFU_BIONIC_PUBLIC("pthread_condattr_setclock", bionic_condattr_setclock);
    DFU_BIONIC_PUBLIC("pthread_condattr_setpshared", bionic_condattr_setpshared);
    DFU_BIONIC_PUBLIC("pthread_rwlock_init", bionic_rwlock_init);
    DFU_BIONIC_PUBLIC("pthread_rwlock_destroy", bionic_rwlock_destroy);
    DFU_BIONIC_PUBLIC("pthread_rwlock_rdlock", bionic_rwlock_rdlock);
    DFU_BIONIC_PUBLIC("pthread_rwlock_wrlock", bionic_rwlock_wrlock);
    DFU_BIONIC_PUBLIC("pthread_rwlock_unlock", bionic_rwlock_unlock);
    DFU_BIONIC_PUBLIC("pthread_rwlockattr_init", bionic_rwlockattr_init);
    DFU_BIONIC_PUBLIC("pthread_rwlockattr_destroy", bionic_rwlockattr_destroy);
    DFU_BIONIC_PUBLIC("pthread_rwlockattr_setpshared", bionic_rwlockattr_setpshared);
    DFU_BIONIC_PUBLIC("pthread_attr_init", bionic_attr_init);
    DFU_BIONIC_PUBLIC("pthread_attr_destroy", bionic_attr_destroy);
    DFU_BIONIC_PUBLIC("pthread_attr_setdetachstate", bionic_attr_setdetachstate);
    DFU_BIONIC_PUBLIC("pthread_attr_setstacksize", bionic_attr_setstacksize);
    DFU_BIONIC_PUBLIC("pthread_attr_setguardsize", bionic_attr_setguardsize);
    DFU_BIONIC_PUBLIC("pthread_attr_getguardsize", bionic_attr_getguardsize);
    DFU_BIONIC_PUBLIC("pthread_attr_getstack", bionic_attr_getstack);
    DFU_BIONIC_PUBLIC("pthread_attr_getdetachstate", bionic_attr_getdetachstate);
    DFU_BIONIC_PUBLIC("pthread_attr_getstacksize", bionic_attr_getstacksize);
    DFU_BIONIC_PUBLIC("pthread_create", bionic_create);
    DFU_BIONIC_PUBLIC("pthread_getattr_np", bionic_getattr_np);
    DFU_BIONIC_PUBLIC("pthread_once", bionic_once);
    DFU_BIONIC_PUBLIC("pthread_key_create", bionic_key_create);

    if (strcmp(name, "pthread_key_delete") == 0)
        return (void *)bionic_key_delete;
    if (strcmp(name, "pthread_getspecific") == 0)
        return (void *)bionic_key_getspecific;
    if (strcmp(name, "pthread_setspecific") == 0)
        return (void *)bionic_key_setspecific;
    if (strcmp(name, "pthread_join") == 0)
        return (void *)pthread_join;
    if (strcmp(name, "pthread_detach") == 0)
        return (void *)pthread_detach;
    if (strcmp(name, "pthread_equal") == 0)
        return (void *)pthread_equal;
    if (strcmp(name, "pthread_self") == 0)
        return (void *)pthread_self;
    if (strcmp(name, "pthread_exit") == 0)
        return (void *)pthread_exit;
    if (strcmp(name, "pthread_kill") == 0)
        return (void *)pthread_kill;
    if (strcmp(name, "pthread_atfork") == 0)
        return (void *)pthread_atfork;
    if (strcmp(name, "pthread_setname_np") == 0)
        return (void *)pthread_setname_np;
    if (strcmp(name, "pthread_create") == 0)
        return (void *)bionic_create;
    if (strcmp(name, "pthread_getattr_np") == 0)
        return (void *)bionic_getattr_np;

    /* Semaphore objects are a four-byte Bionic type, not glibc sem_t. */
    if (strcmp(name, "sem_init") == 0)
        return (void *)bionic_sem_init;
    if (strcmp(name, "sem_destroy") == 0)
        return (void *)bionic_sem_destroy;
    if (strcmp(name, "sem_wait") == 0)
        return (void *)bionic_sem_wait;
    if (strcmp(name, "sem_trywait") == 0)
        return (void *)bionic_sem_trywait;
    if (strcmp(name, "sem_timedwait") == 0)
        return (void *)bionic_sem_timedwait;
    if (strcmp(name, "sem_post") == 0)
        return (void *)bionic_sem_post;
    if (strcmp(name, "sem_getvalue") == 0)
        return (void *)bionic_sem_getvalue;

    if (strcmp(name, "pthread_sigmask") == 0)
        return (void *)bionic_pthread_sigmask;
    if (strcmp(name, "sigsuspend") == 0)
        return (void *)bionic_sigsuspend;
    if (strcmp(name, "sigemptyset") == 0)
        return (void *)bionic_sigemptyset;
    if (strcmp(name, "sigfillset") == 0)
        return (void *)bionic_sigfillset;
    if (strcmp(name, "sigaddset") == 0)
        return (void *)bionic_sigaddset;
    if (strcmp(name, "sigdelset") == 0)
        return (void *)bionic_sigdelset;
    if (strcmp(name, "sigaction") == 0)
        return (void *)bionic_sigaction;
    if (strcmp(name, "signal") == 0)
        return (void *)bionic_signal;
    if (strcmp(name, "sigaltstack") == 0)
        return (void *)bionic_sigaltstack;

    if (strcmp(name, "strlcpy") == 0)
        return (void *)bionic_strlcpy;
    if (strcmp(name, "__FD_ISSET_chk") == 0)
        return (void *)bionic_fd_isset;
    if (strcmp(name, "__FD_SET_chk") == 0)
        return (void *)bionic_fd_set;
    if (strcmp(name, "__memmove_chk") == 0)
        return (void *)bionic_memmove_chk;
    if (strcmp(name, "__strlen_chk") == 0)
        return (void *)bionic_strlen_chk;
    if (strcmp(name, "__vsnprintf_chk") == 0)
        return (void *)bionic_vsnprintf_chk;
    if (strcmp(name, "__android_log_print") == 0)
        return (void *)bionic_android_log_print;
    if (strcmp(name, "__android_log_vprint") == 0)
        return (void *)bionic_android_log_vprint;
    if (strcmp(name, "__android_log_write") == 0)
        return (void *)bionic_android_log_write;
    if (strcmp(name, "android_set_abort_message") == 0)
        return (void *)bionic_set_abort_message;
    if (strcmp(name, "__system_property_find") == 0)
        return (void *)bionic_property_find;
    if (strcmp(name, "__system_property_get") == 0)
        return (void *)bionic_property_get;
    if (strcmp(name, "__system_property_read") == 0)
        return (void *)bionic_property_read;
    if (strcmp(name, "__errno") == 0)
        return (void *)bionic_errno;
    if (strcmp(name, "gettid") == 0)
        return (void *)bionic_gettid;
    if (strcmp(name, "getauxval") == 0)
        return (void *)bionic_getauxval;

    if (strcmp(name, "open") == 0)
        return (void *)bionic_open;
    if (strcmp(name, "access") == 0)
        return (void *)bionic_access;
    if (strcmp(name, "stat") == 0)
        return (void *)bionic_stat;
    if (strcmp(name, "lstat") == 0)
        return (void *)bionic_lstat;
    if (strcmp(name, "read") == 0)
        return (void *)bionic_read;
    if (strcmp(name, "close") == 0)
        return (void *)bionic_close;
    if (strcmp(name, "unlink") == 0)
        return (void *)bionic_unlink;
    if (strcmp(name, "rename") == 0)
        return (void *)bionic_rename;
    if (strcmp(name, "rmdir") == 0)
        return (void *)bionic_rmdir;
    if (strcmp(name, "mmap") == 0)
        return (void *)bionic_mmap;

    /* Bionic FILE pointers cannot be passed directly to glibc stdio. */
    if (strcmp(name, "fopen") == 0)
        return (void *)bionic_fopen;
    if (strcmp(name, "fclose") == 0)
        return (void *)bionic_fclose;
    if (strcmp(name, "fread") == 0)
        return (void *)bionic_fread;
    if (strcmp(name, "fwrite") == 0)
        return (void *)bionic_fwrite;
    if (strcmp(name, "fflush") == 0)
        return (void *)bionic_fflush;
    if (strcmp(name, "fprintf") == 0)
        return (void *)bionic_fprintf;
    if (strcmp(name, "vfprintf") == 0)
        return (void *)bionic_vfprintf;
    if (strcmp(name, "fputc") == 0)
        return (void *)bionic_fputc;
    if (strcmp(name, "fputs") == 0)
        return (void *)bionic_fputs;
    if (strcmp(name, "fgetc") == 0)
        return (void *)bionic_fgetc;
    if (strcmp(name, "fgets") == 0)
        return (void *)bionic_fgets;
    if (strcmp(name, "feof") == 0)
        return (void *)bionic_feof;
    if (strcmp(name, "ferror") == 0)
        return (void *)bionic_ferror;
    if (strcmp(name, "clearerr") == 0)
        return (void *)bionic_clearerr;
    if (strcmp(name, "fileno") == 0)
        return (void *)bionic_fileno;
    if (strcmp(name, "setvbuf") == 0)
        return (void *)bionic_setvbuf;
    if (strcmp(name, "fseek") == 0)
        return (void *)bionic_fseek;
    if (strcmp(name, "ftell") == 0)
        return (void *)bionic_ftell;
    if (strcmp(name, "fseeko") == 0)
        return (void *)bionic_fseeko;
    if (strcmp(name, "ftello") == 0)
        return (void *)bionic_ftello;
    if (strcmp(name, "rewind") == 0)
        return (void *)bionic_rewind;
    if (strcmp(name, "ungetc") == 0)
        return (void *)bionic_ungetc;
    if (strcmp(name, "fscanf") == 0)
        return (void *)bionic_fscanf;

#undef DFU_BIONIC_PUBLIC
    return NULL;
}
