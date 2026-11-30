/* SPDX-License-Identifier: GPL-3.0-or-later */

#ifndef DFU_OWNER_INPUT_STEP_H
#define DFU_OWNER_INPUT_STEP_H

#include <stdint.h>

/* Keep the ptrace stop decision pure so the target-specific trap contract is
 * executable-tested without trying to run Android guest code on the host. */
typedef enum dfu_owner_input_step_result {
    DFU_OWNER_INPUT_STEP_REJECT_INACTIVE = 0,
    DFU_OWNER_INPUT_STEP_ACCEPT_TRACE = 1,
    DFU_OWNER_INPUT_STEP_ACCEPT_HWBKPT = 2,
    DFU_OWNER_INPUT_STEP_REJECT_TID = 3,
    DFU_OWNER_INPUT_STEP_REJECT_SIGINFO = 4,
    DFU_OWNER_INPUT_STEP_REJECT_CODE = 5,
    DFU_OWNER_INPUT_STEP_REJECT_PC = 6,
} dfu_owner_input_step_result;

dfu_owner_input_step_result dfu_owner_input_step_classify(
    int active, int64_t state_tid, int64_t stop_tid, int siginfo_ok,
    int si_code, uintptr_t pc, uintptr_t expected_pc);

#endif
