/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "dfu_frame_loop.h"
#include "dfu_frame_timing.h"

#include <errno.h>
#include <string.h>
#include <time.h>

static uint64_t frame_loop_now_ns(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return 0;
    return (uint64_t)now.tv_sec * UINT64_C(1000000000) +
           (uint64_t)now.tv_nsec;
}

static int frame_loop_time_expired(uint64_t start_ns, uint64_t limit_ns)
{
    uint64_t now;
    if (limit_ns == 0 || start_ns == 0)
        return 0;
    now = frame_loop_now_ns();
    return now >= start_ns && now - start_ns >= limit_ns;
}

static uint64_t frame_loop_observe_present(
    const dfu_frame_loop_callbacks *callbacks,
    dfu_frame_loop_receipt *receipt)
{
    uint64_t present_count;
    uint64_t now;
    if (!callbacks->present_count)
        return 0;
    present_count = callbacks->present_count(callbacks->userdata);
    if (present_count <= receipt->presented_frames)
        return 0;
    now = frame_loop_now_ns();
    if (receipt->first_present_ns == 0)
        receipt->first_present_ns = now;
    receipt->last_present_ns = now;
    receipt->presented_frames = present_count;
    return 1;
}

static int frame_loop_checked_now(uint64_t *value);

static int frame_loop_pace_legacy(uint64_t *next_deadline_ns, uint64_t period_ns,
                            dfu_frame_loop_receipt *receipt,
                            uint64_t *previous_wake_ns, int *have_wake)
{
    uint64_t before;
    uint64_t target;
    uint64_t after;
    struct timespec deadline;
    dfu_frame_timing_scope timing_scope;
    int result;
    if (!next_deadline_ns || period_ns == 0)
        return 0;
    result = frame_loop_checked_now(&before);
    if (result)
        return result;
    if (*next_deadline_ns) {
        target = *next_deadline_ns;
    } else {
        if (period_ns > UINT64_MAX - before)
            return EOVERFLOW;
        target = before + period_ns;
    }
    if (target <= before) {
        if (period_ns > UINT64_MAX - before)
            return EOVERFLOW;
        target = before + period_ns;
    }
    deadline.tv_sec = (time_t)(target / UINT64_C(1000000000));
    deadline.tv_nsec = (long)(target % UINT64_C(1000000000));
    dfu_frame_timing_begin(&timing_scope,
                           DFU_FRAME_TIMING_FRAME_PACING);
    while ((result = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME,
                                     &deadline, NULL)) == EINTR)
        ;
    dfu_frame_timing_end(&timing_scope);
    if (result)
        return result;
    result = frame_loop_checked_now(&after);
    if (result)
        return result;
    /* Interval total is the wake-to-wake span, not the sleep duration: the
     * receipt field is emitted as an interval total. */
    if (*have_wake && after >= *previous_wake_ns) {
        ++receipt->pacing_intervals;
        receipt->pacing_interval_total_ns += after - *previous_wake_ns;
    }
    *previous_wake_ns = after;
    *have_wake = 1;
    if (period_ns > UINT64_MAX - target)
        return EOVERFLOW;
    *next_deadline_ns = target + period_ns;
    return 0;
}

static int frame_loop_checked_now(uint64_t *value)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return errno ? errno : EIO;
    if (now.tv_sec < 0 || now.tv_nsec < 0 || now.tv_nsec >= 1000000000L ||
        (uint64_t)now.tv_sec >
            (UINT64_MAX - (uint64_t)now.tv_nsec) / UINT64_C(1000000000))
        return EOVERFLOW;
    *value = (uint64_t)now.tv_sec * UINT64_C(1000000000) +
             (uint64_t)now.tv_nsec;
    return 0;
}

static int frame_loop_pace_corrected(uint64_t iteration_start_ns,
                                     uint64_t period_ns,
                                     uint64_t *last_clock_ns,
                                     dfu_frame_loop_receipt *receipt)
{
    uint64_t before, after, target;
    struct timespec deadline;
    dfu_frame_timing_scope timing_scope;
    int error = frame_loop_checked_now(&before);
    if (error)
        return error;
    if (before < iteration_start_ns || before < *last_clock_ns)
        return EIO;
    if (period_ns > UINT64_MAX - iteration_start_ns)
        return EOVERFLOW;
    target = iteration_start_ns + period_ns;
    if (before >= target) {
        /* Discard schedule debt. The next iteration anchors its own absolute
         * deadline: no extra full-period wait and no catch-up burst. */
        ++receipt->pacing_overruns;
        *last_clock_ns = before;
        return 0;
    }
    deadline.tv_sec = (time_t)(target / UINT64_C(1000000000));
    deadline.tv_nsec = (long)(target % UINT64_C(1000000000));
    dfu_frame_timing_begin(&timing_scope, DFU_FRAME_TIMING_FRAME_PACING);
    do {
        error = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME,
                                &deadline, NULL);
    } while (error == EINTR);
    dfu_frame_timing_end(&timing_scope);
    if (error)
        return error; /* POSIX returns the error number, not errno. */
    error = frame_loop_checked_now(&after);
    if (error)
        return error;
    if (after < target || after < before)
        return EIO;
    *last_clock_ns = after;
    return 0;
}

int dfu_frame_pacing_parse(const char *value, dfu_frame_pacing_mode *mode)
{
    if (!mode)
        return -1;
    if (!value || strcmp(value, "corrected-30") == 0)
        *mode = DFU_FRAME_PACING_CORRECTED_30;
    else if (strcmp(value, "legacy") == 0)
        *mode = DFU_FRAME_PACING_LEGACY;
    else
        return -1;
    return 0;
}

const char *dfu_frame_pacing_mode_string(dfu_frame_pacing_mode mode)
{
    return mode == DFU_FRAME_PACING_LEGACY ? "legacy" :
           mode == DFU_FRAME_PACING_CORRECTED_30 ? "corrected-30" : "invalid";
}

int dfu_frame_loop_run(const dfu_frame_loop_config *config,
                       const dfu_frame_loop_callbacks *callbacks,
                       dfu_frame_loop_receipt *receipt)
{
    uint64_t start_ns;
    uint64_t next_deadline_ns = 0;
    uint64_t last_clock_ns = 0;
    uint64_t previous_iteration_ns = 0;
    uint64_t period_ns;
    int corrected;
    int have_previous_iteration = 0;
    int first_present_handled = 0;
    dfu_frame_loop_stop_reason reason = DFU_FRAME_LOOP_STOP_NONE;

    if (receipt)
        memset(receipt, 0, sizeof(*receipt));
    if (!config || !callbacks || !callbacks->render || !receipt ||
        config->max_iterations == 0 ||
        (config->pacing_mode != DFU_FRAME_PACING_LEGACY &&
         config->pacing_mode != DFU_FRAME_PACING_CORRECTED_30))
        return -1;
    corrected = config->pacing_mode == DFU_FRAME_PACING_CORRECTED_30;
    period_ns = config->frame_period_ns;
    if (corrected && period_ns < DFU_FRAME_PACING_30_PERIOD_NS)
        period_ns = DFU_FRAME_PACING_30_PERIOD_NS;
    if (corrected) {
        receipt->pacing_error = frame_loop_checked_now(&start_ns);
        if (receipt->pacing_error) {
            reason = DFU_FRAME_LOOP_STOP_PACING_ERROR;
            goto stopped;
        }
        last_clock_ns = start_ns;
    } else {
        start_ns = frame_loop_now_ns();
        if (start_ns) {
            previous_iteration_ns = start_ns;
            have_previous_iteration = 1;
        }
    }
    for (;;) {
        uint64_t iteration_start_ns = 0;
        int callback_result;
        int render_result;
        dfu_frame_timing_scope callback_timing;
        if (corrected) {
            receipt->pacing_error = frame_loop_checked_now(&iteration_start_ns);
            if (!receipt->pacing_error && iteration_start_ns < last_clock_ns)
                receipt->pacing_error = EIO;
            if (receipt->pacing_error) {
                reason = DFU_FRAME_LOOP_STOP_PACING_ERROR;
                break;
            }
            last_clock_ns = iteration_start_ns;
            /* Interval total is frame-start to frame-start, which is what the
             * receipt field name means; the sleep duration is only the part
             * between the frame work and the next deadline. */
            if (have_previous_iteration &&
                iteration_start_ns >= previous_iteration_ns) {
                ++receipt->pacing_intervals;
                receipt->pacing_interval_total_ns +=
                    iteration_start_ns - previous_iteration_ns;
            }
            previous_iteration_ns = iteration_start_ns;
            have_previous_iteration = 1;
        }
        if ((corrected && config->max_duration_ns &&
             iteration_start_ns - start_ns >= config->max_duration_ns) ||
            (!corrected && frame_loop_time_expired(start_ns,
                                                   config->max_duration_ns))) {
            receipt->time_limit_reached = 1;
            reason = DFU_FRAME_LOOP_STOP_TIME_LIMIT;
            break;
        }
        dfu_frame_timing_frame_tick();
        if (callbacks->pump_events) {
            dfu_frame_timing_begin(&callback_timing,
                                   DFU_FRAME_TIMING_EVENT_PUMP);
            callback_result = callbacks->pump_events(callbacks->userdata);
            dfu_frame_timing_end(&callback_timing);
            if (callback_result > 0) {
                reason = DFU_FRAME_LOOP_STOP_QUIT;
                break;
            }
            if (callback_result < 0) {
                reason = DFU_FRAME_LOOP_STOP_CALLBACK_ERROR;
                break;
            }
        }
        receipt->last_render_start_ns = frame_loop_now_ns();
        if (receipt->first_render_start_ns == 0)
            receipt->first_render_start_ns = receipt->last_render_start_ns;
        dfu_frame_timing_begin(&callback_timing,
                               DFU_FRAME_TIMING_RENDER_CALLBACK);
        render_result = callbacks->render(callbacks->userdata);
        dfu_frame_timing_end(&callback_timing);
        receipt->last_render_return_ns = frame_loop_now_ns();
        ++receipt->iterations;
        if (frame_loop_observe_present(callbacks, receipt)) {
            if (!first_present_handled) {
                first_present_handled = 1;
                if (callbacks->after_first_present) {
                    if (callbacks->after_first_present(callbacks->userdata) < 0) {
                        reason = DFU_FRAME_LOOP_STOP_CALLBACK_ERROR;
                        break;
                    }
                    /* A coordination barrier is outside the bounded
                     * observation interval.  Restart both the duration clock
                     * and pacing schedule after the same guest resumes. */
                    if (!corrected) {
                        start_ns = frame_loop_now_ns();
                        have_previous_iteration = 0;
                    }
                    next_deadline_ns = 0;
                    if (corrected) {
                        receipt->pacing_error = frame_loop_checked_now(&start_ns);
                        if (receipt->pacing_error || start_ns < last_clock_ns) {
                            if (!receipt->pacing_error) receipt->pacing_error = EIO;
                            reason = DFU_FRAME_LOOP_STOP_PACING_ERROR;
                            break;
                        }
                        iteration_start_ns = last_clock_ns = start_ns;
                        /* The barrier wait is not an interval: the chain
                         * restarts at the resume instant. */
                        previous_iteration_ns = start_ns;
                        have_previous_iteration = 1;
                    }
                }
            }
            if (!config->continue_after_present) {
                reason = DFU_FRAME_LOOP_STOP_PRESENT;
                break;
            }
        }
        if (render_result < 0) {
            reason = DFU_FRAME_LOOP_STOP_FATAL;
            break;
        }
        if (callbacks->pump_events) {
            dfu_frame_timing_begin(&callback_timing,
                                   DFU_FRAME_TIMING_EVENT_PUMP);
            callback_result = callbacks->pump_events(callbacks->userdata);
            dfu_frame_timing_end(&callback_timing);
            if (callback_result > 0) {
                reason = DFU_FRAME_LOOP_STOP_QUIT;
                break;
            }
            if (callback_result < 0) {
                reason = DFU_FRAME_LOOP_STOP_CALLBACK_ERROR;
                break;
            }
        }
        if (render_result == 0) {
            reason = DFU_FRAME_LOOP_STOP_RENDER_FALSE;
            break;
        }
        if (receipt->iterations >= config->max_iterations) {
            reason = DFU_FRAME_LOOP_STOP_MAX_ITERATIONS;
            break;
        }
        if (corrected) {
            receipt->pacing_error = frame_loop_pace_corrected(
                iteration_start_ns, period_ns, &last_clock_ns, receipt);
            if (receipt->pacing_error) {
                reason = DFU_FRAME_LOOP_STOP_PACING_ERROR;
                break;
            }
        } else {
            receipt->pacing_error = frame_loop_pace_legacy(
                &next_deadline_ns, period_ns, receipt,
                &previous_iteration_ns, &have_previous_iteration);
            if (receipt->pacing_error) {
                reason = DFU_FRAME_LOOP_STOP_PACING_ERROR;
                break;
            }
        }
        if (frame_loop_observe_present(callbacks, receipt)) {
            if (!first_present_handled) {
                first_present_handled = 1;
                if (callbacks->after_first_present) {
                    if (callbacks->after_first_present(callbacks->userdata) < 0) {
                        reason = DFU_FRAME_LOOP_STOP_CALLBACK_ERROR;
                        break;
                    }
                    if (!corrected) {
                        start_ns = frame_loop_now_ns();
                        have_previous_iteration = 0;
                    }
                    next_deadline_ns = 0;
                    if (corrected) {
                        receipt->pacing_error = frame_loop_checked_now(&start_ns);
                        if (receipt->pacing_error || start_ns < last_clock_ns) {
                            if (!receipt->pacing_error) receipt->pacing_error = EIO;
                            reason = DFU_FRAME_LOOP_STOP_PACING_ERROR;
                            break;
                        }
                        last_clock_ns = start_ns;
                        iteration_start_ns = start_ns;
                        previous_iteration_ns = start_ns;
                        have_previous_iteration = 1;
                    }
                }
            }
            if (!config->continue_after_present) {
                reason = DFU_FRAME_LOOP_STOP_PRESENT;
                break;
            }
        }
    }
stopped:
    receipt->stop_reason = reason;
    if (callbacks->stopped)
        callbacks->stopped(callbacks->userdata, reason);
    /* A callback that reports an unavailable/fatal result must not be reported
     * as a successful run: the caller only inspects this return value. */
    if (receipt->pacing_error ||
        reason == DFU_FRAME_LOOP_STOP_FATAL ||
        reason == DFU_FRAME_LOOP_STOP_CALLBACK_ERROR)
        return -1;
    return 0;
}

const char *dfu_frame_loop_stop_reason_string(dfu_frame_loop_stop_reason reason)
{
    switch (reason) {
    case DFU_FRAME_LOOP_STOP_PRESENT: return "present";
    case DFU_FRAME_LOOP_STOP_RENDER_FALSE: return "render-false";
    case DFU_FRAME_LOOP_STOP_FATAL: return "fatal";
    case DFU_FRAME_LOOP_STOP_QUIT: return "quit";
    case DFU_FRAME_LOOP_STOP_MAX_ITERATIONS: return "max-iterations";
    case DFU_FRAME_LOOP_STOP_TIME_LIMIT: return "time-limit";
    case DFU_FRAME_LOOP_STOP_CALLBACK_ERROR: return "callback-error";
    case DFU_FRAME_LOOP_STOP_PACING_ERROR: return "pacing-error";
    case DFU_FRAME_LOOP_STOP_NONE: default: return "none";
    }
}
