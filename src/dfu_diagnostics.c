/* SPDX-License-Identifier: GPL-3.0-or-later */

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "dfu_diagnostics.h"

#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <link.h>
#include <signal.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ucontext.h>
#include <sys/syscall.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#define DFU_DIAG_MAX_RANGES 32u
#define DFU_DIAG_MODULE_SIZE 32u
#define DFU_DIAG_OPERATION_SIZE 96u
#define DFU_DIAG_LINE_SIZE 1024u
#define DFU_DIAG_ALT_STACK_SIZE (64u * 1024u)
#define DFU_DIAG_GUEST_RANGE_RESERVE 8u

typedef struct dfu_diag_range {
    char module[DFU_DIAG_MODULE_SIZE];
    uintptr_t start;
    uintptr_t end;
    uintptr_t load_bias;
} dfu_diag_range;

static int receipt_fd = -1;
/* Crash-only channel.  It is always a descriptor this module owns: when the
 * caller supplies one it is dup'd (never borrowed), so a caller-side close or
 * descriptor recycling cannot make the handler write into a foreign file.
 * The identity recorded at dup time is re-checked with fstat inside the
 * handler before the first write. */
static int crash_fd = -1;
static dev_t crash_device;
static ino_t crash_inode;
static volatile sig_atomic_t diagnostic_pid;
static volatile sig_atomic_t diagnostic_main_tid;
static volatile sig_atomic_t current_stage = DFU_DIAG_STAGE_BOOTSTRAP;
static volatile sig_atomic_t last_completed_stage = -1;
/* A signal reads the interrupted thread's last complete breadcrumb. A global
 * pair races between ordinary JNI/render workers and can attribute another
 * thread's operation to a fault. Keep the same signal-safe double buffer,
 * owned by the thread that writes it; lifecycle stages remain process-wide. */
static _Thread_local volatile sig_atomic_t operation_slot;
static _Thread_local char operation_slots[2][DFU_DIAG_OPERATION_SIZE];
static dfu_diag_range ranges[DFU_DIAG_MAX_RANGES];
static volatile sig_atomic_t range_count;
static union {
    max_align_t alignment;
    unsigned char bytes[DFU_DIAG_ALT_STACK_SIZE];
} alternate_stack;
static int signal_stack_ready;

static const char *const stage_names[DFU_DIAG_STAGE_COUNT] = {
    "bootstrap",
    "map",
    "relocate",
    "resolve",
    "finalize",
    "main-init-array",
    "main-jni-onload",
    "native-loader",
    "unity-init-array",
    "unity-jni-onload",
    "il2cpp-init-array",
    "il2cpp-jni-onload",
    "initjni",
    "surface-create",
    "surface-change",
    "focus",
    "resume",
    "render",
    "present",
    "shutdown",
};

static size_t diag_string_length(const char *text)
{
    size_t length = 0;
    if (!text)
        return 0;
    while (text[length])
        ++length;
    return length;
}

/* fstat is async-signal-safe, so the handler can refuse to write once its
 * owned descriptor no longer names the file captured at enable time. */
static int diag_owned_crash_descriptor(int fd)
{
    struct stat status;
    if (fd < 0)
        return 0;
    if (fstat(fd, &status) != 0)
        return 0;
    return S_ISREG(status.st_mode) && status.st_dev == crash_device &&
           status.st_ino == crash_inode;
}

static void diag_write_all(const char *text, size_t length)
{
    int fd = crash_fd >= 0 ? crash_fd : receipt_fd;
    if (fd < 0 || !text)
        return;
    if (fd != receipt_fd && !diag_owned_crash_descriptor(fd))
        return;
    while (length > 0) {
        ssize_t written = write(fd, text, length);
        if (written < 0 && errno == EINTR)
            continue;
        if (written <= 0)
            return;
        text += written;
        length -= (size_t)written;
    }
}

static void diag_write_line(const char *line)
{
    /* Emit the terminator with its record: independent producer threads must
     * not concatenate prefixes between two separate writes. Keep this path
     * bounded and signal-safe; a signal handler must never take a log lock. */
    char record[DFU_DIAG_LINE_SIZE + 1u];
    size_t length = 0;
    if (!line)
        return;
    while (length < DFU_DIAG_LINE_SIZE && line[length]) {
        record[length] = line[length];
        ++length;
    }
    record[length++] = '\n';
    diag_write_all(record, length);
}

static size_t diag_append_text(char *buffer, size_t position, size_t capacity,
                               const char *text)
{
    size_t length = diag_string_length(text);
    if (position >= capacity)
        return position;
    if (length > capacity - position)
        length = capacity - position;
    for (size_t index = 0; index < length; ++index)
        buffer[position + index] = text[index];
    return position + length;
}

static size_t diag_append_unsigned(char *buffer, size_t position,
                                   size_t capacity, uintptr_t value,
                                   unsigned base, int prefix)
{
    char digits[2 + sizeof(uintptr_t) * 2];
    size_t count = 0;
    if (prefix) {
        if (position < capacity)
            buffer[position++] = '0';
        if (position < capacity)
            buffer[position++] = 'x';
    }
    do {
        unsigned digit = (unsigned)(value % base);
        digits[count++] = (char)(digit < 10 ? '0' + digit : 'a' + digit - 10);
        value /= base;
    } while (value != 0 && count < sizeof(digits));
    while (count > 0 && position < capacity)
        buffer[position++] = digits[--count];
    return position;
}

static size_t diag_append_signed(char *buffer, size_t position,
                                 size_t capacity, int value)
{
    if (value < 0) {
        if (position < capacity)
            buffer[position++] = '-';
        return diag_append_unsigned(buffer, position, capacity,
                                    (uintptr_t)(-(value + 1)) + 1, 10, 0);
    }
    return diag_append_unsigned(buffer, position, capacity, (uintptr_t)value,
                                10, 0);
}

static size_t diag_append_signal_value(char *buffer, size_t position,
                                       size_t capacity, const char *key,
                                       uintptr_t value)
{
    position = diag_append_text(buffer, position, capacity, key);
    if (position < capacity)
        buffer[position++] = '=';
    return diag_append_unsigned(buffer, position, capacity, value, 16, 1);
}

static const dfu_diag_range *diag_find_range(uintptr_t pc)
{
    sig_atomic_t count = range_count;
    if (count < 0 || count > (sig_atomic_t)DFU_DIAG_MAX_RANGES)
        return NULL;
    for (sig_atomic_t index = 0; index < count; ++index) {
        const dfu_diag_range *range = &ranges[index];
        if (pc >= range->start && pc < range->end)
            return range;
    }
    return NULL;
}

static uintptr_t diag_pc_from_context(void *context)
{
#if defined(__aarch64__)
    ucontext_t *uc = (ucontext_t *)context;
    return uc ? (uintptr_t)uc->uc_mcontext.pc : 0;
#elif defined(__x86_64__)
    ucontext_t *uc = (ucontext_t *)context;
    return uc ? (uintptr_t)uc->uc_mcontext.gregs[REG_RIP] : 0;
#elif defined(__i386__)
    ucontext_t *uc = (ucontext_t *)context;
    return uc ? (uintptr_t)uc->uc_mcontext.gregs[REG_EIP] : 0;
#else
    (void)context;
    return 0;
#endif
}

static uintptr_t diag_sp_from_context(void *context)
{
#if defined(__aarch64__)
    ucontext_t *uc = (ucontext_t *)context;
    return uc ? (uintptr_t)uc->uc_mcontext.sp : 0;
#elif defined(__x86_64__)
    ucontext_t *uc = (ucontext_t *)context;
    return uc ? (uintptr_t)uc->uc_mcontext.gregs[REG_RSP] : 0;
#elif defined(__i386__)
    ucontext_t *uc = (ucontext_t *)context;
    return uc ? (uintptr_t)uc->uc_mcontext.gregs[REG_ESP] : 0;
#else
    (void)context;
    return 0;
#endif
}

static uintptr_t diag_fp_from_context(void *context)
{
#if defined(__aarch64__)
    ucontext_t *uc = (ucontext_t *)context;
    return uc ? (uintptr_t)uc->uc_mcontext.regs[29] : 0;
#elif defined(__x86_64__)
    ucontext_t *uc = (ucontext_t *)context;
    return uc ? (uintptr_t)uc->uc_mcontext.gregs[REG_RBP] : 0;
#elif defined(__i386__)
    ucontext_t *uc = (ucontext_t *)context;
    return uc ? (uintptr_t)uc->uc_mcontext.gregs[REG_EBP] : 0;
#else
    (void)context;
    return 0;
#endif
}

static uintptr_t diag_lr_from_context(void *context)
{
#if defined(__aarch64__)
    ucontext_t *uc = (ucontext_t *)context;
    return uc ? (uintptr_t)uc->uc_mcontext.regs[30] : 0;
#else
    (void)context;
    return 0;
#endif
}

#if defined(__aarch64__)
static uintptr_t diag_reg_from_context(void *context, unsigned index)
{
    ucontext_t *uc = (ucontext_t *)context;
    return uc && index < 31u ? (uintptr_t)uc->uc_mcontext.regs[index] : 0;
}
#endif

/* The handler must not enter libc for the thread identity.  Use the raw
 * Linux syscall on the supported host/cross-build ABIs; the stored process
 * identity is the conservative fallback on an unsupported ABI. */
static pid_t diag_current_tid(void)
{
#if defined(__linux__) && defined(SYS_gettid)
    long value;
#if defined(__aarch64__)
    register long x0 __asm__("x0") = 0;
    register long x8 __asm__("x8") = SYS_gettid;
    __asm__ volatile("svc 0" : "+r"(x0) : "r"(x8) : "memory");
    value = x0;
#elif defined(__x86_64__)
    register long rax __asm__("rax") = SYS_gettid;
    __asm__ volatile("syscall" : "+a"(rax) : : "rcx", "r11", "memory");
    value = rax;
#elif defined(__i386__)
    register long eax __asm__("eax") = SYS_gettid;
    __asm__ volatile("int $0x80" : "+a"(eax) : : "memory");
    value = eax;
#else
    return (pid_t)diagnostic_pid;
#endif
    return value > 0 ? (pid_t)value : (pid_t)diagnostic_pid;
#else
    return (pid_t)diagnostic_pid;
#endif
}

/* Disposition each crash signal had before the loader installed its handler;
 * the handler chains to it after writing the report. */
static struct sigaction diag_previous_actions[65];

static void dfu_diag_signal_handler(int signal_number, siginfo_t *info,
                                    void *context)
{
    char line[DFU_DIAG_LINE_SIZE];
    size_t position = 0;
    uintptr_t pc = diag_pc_from_context(context);
    uintptr_t sp = diag_sp_from_context(context);
    uintptr_t lr = diag_lr_from_context(context);
    uintptr_t fp = diag_fp_from_context(context);
    uintptr_t fault = info ? (uintptr_t)info->si_addr : 0;
    pid_t tid = diag_current_tid();
    const dfu_diag_range *range = diag_find_range(pc);
    const dfu_diag_range *lr_range = diag_find_range(lr);
    sig_atomic_t stage = current_stage;
    sig_atomic_t completed = last_completed_stage;
    sig_atomic_t slot = operation_slot;

    position = diag_append_text(line, position, sizeof(line),
                                "crash-context pid=");
    position = diag_append_unsigned(line, position, sizeof(line),
                                    (uintptr_t)diagnostic_pid, 10, 0);
    position = diag_append_text(line, position, sizeof(line), " tid=");
    position = diag_append_unsigned(line, position, sizeof(line),
                                    (uintptr_t)(tid > 0 ? tid : 0), 10, 0);
    position = diag_append_text(line, position, sizeof(line), " thread=");
    if (tid > 0 && diagnostic_main_tid > 0)
        position = diag_append_text(
            line, position, sizeof(line),
            tid == (pid_t)diagnostic_main_tid ? "main" : "worker");
    else
        position = diag_append_text(line, position, sizeof(line), "unknown");
    if (position < sizeof(line))
        line[position++] = '\n';
    diag_write_all(line, position);

    position = 0;
    position = diag_append_text(line, position, sizeof(line), "crash");
    position = diag_append_text(line, position, sizeof(line), " signal=");
    position = diag_append_signed(line, position, sizeof(line), signal_number);
    position = diag_append_text(line, position, sizeof(line), " si_code=");
    position = diag_append_signed(line, position, sizeof(line),
                                  info ? info->si_code : 0);
    position = diag_append_signal_value(line, position, sizeof(line),
                                        " fault_addr", fault);
    position = diag_append_signal_value(line, position, sizeof(line), " pc", pc);
    position = diag_append_signal_value(line, position, sizeof(line), " lr", lr);
    position = diag_append_signal_value(line, position, sizeof(line), " sp", sp);
    position = diag_append_signal_value(line, position, sizeof(line), " fp", fp);
    if (position < sizeof(line))
        line[position++] = '\n';
    diag_write_all(line, position);

    position = 0;
    position = diag_append_text(line, position, sizeof(line), "lr-module=");
    if (lr_range) {
        position = diag_append_text(line, position, sizeof(line),
                                    lr_range->module);
        position = diag_append_text(line, position, sizeof(line),
                                    " lr-offset=");
        position = diag_append_unsigned(line, position, sizeof(line),
                                        lr - lr_range->load_bias, 16, 1);
    } else {
        position = diag_append_text(line, position, sizeof(line), "unknown");
    }
    if (position < sizeof(line))
        line[position++] = '\n';
    diag_write_all(line, position);

#if defined(__aarch64__)
    position = 0;
    position = diag_append_text(line, position, sizeof(line), "crash-regs");
    position = diag_append_signal_value(line, position, sizeof(line), " x0",
                                        diag_reg_from_context(context, 0));
    position = diag_append_signal_value(line, position, sizeof(line), " x1",
                                        diag_reg_from_context(context, 1));
    position = diag_append_signal_value(line, position, sizeof(line), " x2",
                                        diag_reg_from_context(context, 2));
    position = diag_append_signal_value(line, position, sizeof(line), " x8",
                                        diag_reg_from_context(context, 8));
    position = diag_append_signal_value(line, position, sizeof(line), " x9",
                                        diag_reg_from_context(context, 9));
    if (position < sizeof(line))
        line[position++] = '\n';
    diag_write_all(line, position);
#endif

    position = 0;
    position = diag_append_text(line, position, sizeof(line), "crash-stage=");
    if (stage >= 0 && stage < DFU_DIAG_STAGE_COUNT)
        position = diag_append_text(line, position, sizeof(line),
                                    stage_names[stage]);
    else
        position = diag_append_text(line, position, sizeof(line), "unknown");
    position = diag_append_text(line, position, sizeof(line),
                                " last-completed=");
    if (completed >= 0 && completed < DFU_DIAG_STAGE_COUNT)
        position = diag_append_text(line, position, sizeof(line),
                                    stage_names[completed]);
    else
        position = diag_append_text(line, position, sizeof(line), "none");
    position = diag_append_text(line, position, sizeof(line),
                                " last-operation=");
    if (slot >= 0 && slot < 2)
        position = diag_append_text(line, position, sizeof(line),
                                    operation_slots[slot]);
    else
        position = diag_append_text(line, position, sizeof(line), "unknown");
    if (position < sizeof(line))
        line[position++] = '\n';
    diag_write_all(line, position);

    position = 0;
    position = diag_append_text(line, position, sizeof(line), "pc-module=");
    if (range) {
        position = diag_append_text(line, position, sizeof(line), range->module);
        position = diag_append_text(line, position, sizeof(line),
                                    " pc-offset=");
        position = diag_append_unsigned(line, position, sizeof(line),
                                        pc - range->load_bias, 16, 1);
    } else {
        position = diag_append_text(line, position, sizeof(line), "unknown");
    }
    if (position < sizeof(line))
        line[position++] = '\n';
    diag_write_all(line, position);

    /* Chain to the disposition installed before the loader took this signal.
     * Guest Unity/IL2CPP installs its own crash reporter through the forwarded
     * sigaction table; swallowing the fault here would hide it.  Restore that
     * action, unblock and re-raise; if it returns (a handler that recovers),
     * return to the faulting instruction instead of exiting over it. */
    if (signal_number > 0 &&
        signal_number < (int)(sizeof(diag_previous_actions) /
                              sizeof(diag_previous_actions[0]))) {
        const struct sigaction *previous =
            &diag_previous_actions[signal_number];
        int chained;

        if (previous->sa_flags & SA_SIGINFO)
            chained = previous->sa_sigaction != NULL;
        else
            chained = previous->sa_handler != SIG_DFL &&
                      previous->sa_handler != SIG_IGN;
        if (chained) {
            sigset_t unblock;

            (void)sigaction(signal_number, previous, NULL);
            (void)sigemptyset(&unblock);
            (void)sigaddset(&unblock, signal_number);
            (void)sigprocmask(SIG_UNBLOCK, &unblock, NULL);
            (void)raise(signal_number);
            return;
        }
    }

    /* SA_RESETHAND restored the default disposition for this signal when the
     * handler was entered, so re-raising it terminates the process with the
     * authentic signal status instead of kill()+_exit racing to exit(139).
     * The signal is blocked while the handler runs: unblock it, raise it, and
     * keep _exit only as the fallback for a disposition that somehow did not
     * die. */
    {
        sigset_t unblock;
        (void)sigemptyset(&unblock);
        (void)sigaddset(&unblock, signal_number);
        (void)sigprocmask(SIG_UNBLOCK, &unblock, NULL);
        (void)raise(signal_number);
        (void)signal(signal_number, SIG_DFL);
        (void)raise(signal_number);
    }
    _exit(128 + signal_number);
}

static int diag_install_one(int signal_number)
{
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    sigemptyset(&action.sa_mask);
    action.sa_sigaction = dfu_diag_signal_handler;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESETHAND;
    if (signal_number <= 0 ||
        signal_number >= (int)(sizeof(diag_previous_actions) /
                               sizeof(diag_previous_actions[0])))
        return sigaction(signal_number, &action, NULL);
    return sigaction(signal_number, &action,
                     &diag_previous_actions[signal_number]);
}

int dfu_diag_reinstall_crash_handlers(void)
{
    static const int signals[] = {
        SIGSEGV, SIGBUS, SIGILL, SIGABRT, SIGFPE, SIGTRAP,
    };
    stack_t stack;

    /* Guest Unity/IL2CPP may replace or later release its own alternate
     * stack.  Reassert the loader-owned stack at the bounded diagnostic
     * checkpoint so a subsequent worker or render-thread fault remains
     * observable. */
    memset(&stack, 0, sizeof(stack));
    stack.ss_sp = alternate_stack.bytes;
    stack.ss_size = sizeof(alternate_stack.bytes);
    if (sigaltstack(&stack, NULL) != 0)
        return -1;
    for (size_t index = 0; index < sizeof(signals) / sizeof(signals[0]);
         ++index) {
        if (diag_install_one(signals[index]) != 0)
            return -1;
    }
    return 0;
}

int dfu_crash_report_enable(int fd)
{
    struct stat status;
    int duplicate;

    if (fd < 0)
        return -1;
    /* Own the channel: a borrowed descriptor can be closed or recycled by the
     * caller, and the handler would then write into an unrelated file. */
    duplicate = fcntl(fd, F_DUPFD_CLOEXEC, 3);
    if (duplicate < 0)
        return -1;
    if (fstat(duplicate, &status) != 0 || !S_ISREG(status.st_mode)) {
        int saved_errno = errno;
        close(duplicate);
        errno = saved_errno;
        return -1;
    }
    if (crash_fd >= 0 && crash_fd != receipt_fd)
        close(crash_fd);
    crash_fd = duplicate;
    crash_device = status.st_dev;
    crash_inode = status.st_ino;
    /* The handler re-raises against this process. A zero pid means "the
     * calling process group", so leaving it unset here would take down the
     * launcher and everything else in the group along with the game. */
    if (diagnostic_pid <= 0)
        diagnostic_pid = (sig_atomic_t)getpid();
    if (diagnostic_main_tid <= 0)
        diagnostic_main_tid = (sig_atomic_t)diag_current_tid();
    return dfu_diag_reinstall_crash_handlers();
}

int dfu_crash_report_active(void)
{
    return crash_fd >= 0;
}

static int diag_register_host_callback(struct dl_phdr_info *info, size_t size,
                                       void *userdata)
{
    const char *module = "host-loader";
    (void)size;
    (void)userdata;
    if (info->dlpi_name && info->dlpi_name[0] != '\0') {
        const char *slash = strrchr(info->dlpi_name, '/');
        module = slash ? slash + 1 : info->dlpi_name;
    }
    for (size_t index = 0; index < info->dlpi_phnum; ++index) {
        const ElfW(Phdr) *program = &info->dlpi_phdr[index];
        uintptr_t start;
        uintptr_t end;
        if (program->p_type != PT_LOAD || !(program->p_flags & PF_X) ||
            program->p_memsz == 0)
            continue;
        if (range_count >= (sig_atomic_t)(DFU_DIAG_MAX_RANGES -
                                          DFU_DIAG_GUEST_RANGE_RESERVE))
            return 1;
        start = (uintptr_t)info->dlpi_addr + (uintptr_t)program->p_vaddr;
        end = start + (uintptr_t)program->p_memsz;
        if (end > start)
            dfu_diag_register_module_range(module, start, end,
                                           (uintptr_t)info->dlpi_addr);
    }
    return 0;
}

static void diag_register_host_ranges(void)
{
    (void)dl_iterate_phdr(diag_register_host_callback, NULL);
}

int dfu_diag_start(const char *receipt_path)
{
    static const int signals[] = {
        SIGSEGV, SIGBUS, SIGILL, SIGABRT, SIGFPE, SIGTRAP,
    };
    if (!receipt_path || !*receipt_path)
        return 0;
    if (receipt_fd >= 0)
        return 0;
    receipt_fd = open(receipt_path,
                      O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC,
                      0600);
    if (receipt_fd < 0)
        return -1;
    /* The receipt supersedes a separately enabled crash channel; drop the
     * owned duplicate so only one descriptor survives. */
    if (crash_fd >= 0 && crash_fd != receipt_fd)
        close(crash_fd);
    crash_fd = receipt_fd;
    crash_device = 0;
    crash_inode = 0;
    diagnostic_pid = (sig_atomic_t)getpid();
    diagnostic_main_tid = (sig_atomic_t)diag_current_tid();
    if (!signal_stack_ready) {
        stack_t stack;
        memset(&stack, 0, sizeof(stack));
        stack.ss_sp = alternate_stack.bytes;
        stack.ss_size = sizeof(alternate_stack.bytes);
        if (sigaltstack(&stack, NULL) != 0) {
            close(receipt_fd);
            receipt_fd = -1;
            crash_fd = -1;
            crash_device = 0;
            crash_inode = 0;
            return -1;
        }
        signal_stack_ready = 1;
    }
    for (size_t index = 0; index < sizeof(signals) / sizeof(signals[0]);
         ++index) {
        if (diag_install_one(signals[index]) != 0) {
            close(receipt_fd);
            receipt_fd = -1;
            crash_fd = -1;
            crash_device = 0;
            crash_inode = 0;
            return -1;
        }
    }
    current_stage = DFU_DIAG_STAGE_BOOTSTRAP;
    last_completed_stage = -1;
    operation_slot = 0;
    strcpy(operation_slots[0], "bootstrap");
    strcpy(operation_slots[1], "bootstrap");
    diag_register_host_ranges();
    dfu_diag_stage_enter(DFU_DIAG_STAGE_BOOTSTRAP);
    dfu_diag_stage_pass(DFU_DIAG_STAGE_BOOTSTRAP);
    return 0;
}

void dfu_diag_stage_enter(dfu_diag_stage stage)
{
    char line[128];
    if (stage < 0 || stage >= DFU_DIAG_STAGE_COUNT)
        return;
    current_stage = stage;
    strcpy(operation_slots[operation_slot ^ 1], stage_names[stage]);
    operation_slot ^= 1;
    if (receipt_fd < 0)
        return;
    (void)snprintf(line, sizeof(line), "stage-enter=%s", stage_names[stage]);
    diag_write_line(line);
}

void dfu_diag_stage_pass(dfu_diag_stage stage)
{
    char line[128];
    if (stage < 0 || stage >= DFU_DIAG_STAGE_COUNT)
        return;
    last_completed_stage = stage;
    if (receipt_fd < 0)
        return;
    (void)snprintf(line, sizeof(line), "stage-pass=%s", stage_names[stage]);
    diag_write_line(line);
}

void dfu_diag_set_last_operation(const char *operation)
{
    int next;
    /* Called at least twice per frame.  With neither channel open there is no
     * crash handler and nothing reads the breadcrumb, so skip the copy and the
     * full barrier on the production path.  The crash-only channel still needs
     * it even though the diagnostic receipt is off. */
    if (receipt_fd < 0 && crash_fd < 0)
        return;
    if (!operation)
        operation = "unknown";
    next = operation_slot ^ 1;
    strncpy(operation_slots[next], operation, DFU_DIAG_OPERATION_SIZE - 1);
    operation_slots[next][DFU_DIAG_OPERATION_SIZE - 1] = '\0';
    __sync_synchronize();
    operation_slot = next;
}

void dfu_diag_emit(const char *key, const char *value)
{
    char line[DFU_DIAG_LINE_SIZE];
    if (receipt_fd < 0 || !key || !value)
        return;
    (void)snprintf(line, sizeof(line), "%s=%s", key, value);
    diag_write_line(line);
}

void dfu_diag_register_module_range(const char *module, uintptr_t start,
                                    uintptr_t end, uintptr_t load_bias)
{
    sig_atomic_t index;
    char line[256];
    if (!module || !*module || end <= start)
        return;
    index = range_count;
    if (index < 0 || index >= (sig_atomic_t)DFU_DIAG_MAX_RANGES)
        return;
    memset(&ranges[index], 0, sizeof(ranges[index]));
    strncpy(ranges[index].module, module, DFU_DIAG_MODULE_SIZE - 1);
    ranges[index].start = start;
    ranges[index].end = end;
    ranges[index].load_bias = load_bias;
    __sync_synchronize();
    range_count = index + 1;
    if (receipt_fd < 0)
        return;
    (void)snprintf(line, sizeof(line),
                   "module-range=%s start=0x%" PRIxPTR
                   " end=0x%" PRIxPTR " load-bias=0x%" PRIxPTR,
                   ranges[index].module, start, end, load_bias);
    diag_write_line(line);
}

int dfu_diag_classify_pc(uintptr_t pc, char *module, size_t module_size,
                         uintptr_t *module_offset)
{
    const dfu_diag_range *range = diag_find_range(pc);
    if (!range)
        return -1;
    if (module && module_size > 0) {
        strncpy(module, range->module, module_size - 1);
        module[module_size - 1] = '\0';
    }
    if (module_offset)
        *module_offset = pc - range->load_bias;
    return 0;
}

const char *dfu_diag_stage_name(dfu_diag_stage stage)
{
    if (stage < 0 || stage >= DFU_DIAG_STAGE_COUNT)
        return "unknown";
    return stage_names[stage];
}

int dfu_diag_is_active(void)
{
    return receipt_fd >= 0;
}
