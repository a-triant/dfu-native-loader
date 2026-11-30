/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_owner_input_step.h"

#include <signal.h>

#ifndef TRAP_TRACE
#define TRAP_TRACE 2
#endif

#ifndef TRAP_HWBKPT
#define TRAP_HWBKPT 4
#endif

dfu_owner_input_step_result dfu_owner_input_step_classify(
    int active, int64_t state_tid, int64_t stop_tid, int siginfo_ok,
    int si_code, uintptr_t pc, uintptr_t expected_pc)
{
    if (!active)
        return DFU_OWNER_INPUT_STEP_REJECT_INACTIVE;
    if (state_tid <= 0 || stop_tid <= 0 || state_tid != stop_tid)
        return DFU_OWNER_INPUT_STEP_REJECT_TID;
    if (!siginfo_ok)
        return DFU_OWNER_INPUT_STEP_REJECT_SIGINFO;
    if (si_code != TRAP_TRACE && si_code != TRAP_HWBKPT)
        return DFU_OWNER_INPUT_STEP_REJECT_CODE;
    if (expected_pc == 0u || pc != expected_pc)
        return DFU_OWNER_INPUT_STEP_REJECT_PC;
    return si_code == TRAP_TRACE ? DFU_OWNER_INPUT_STEP_ACCEPT_TRACE
                                 : DFU_OWNER_INPUT_STEP_ACCEPT_HWBKPT;
}
