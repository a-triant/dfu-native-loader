/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Only this executable substitutes the frame loop's clocks. Diagnostics use
 * their real clocks; these synthetic scheduling results are never R36S data. */
#include "dfu_frame_loop.h"
#include "dfu_frame_trace.h"

#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define MS UINT64_C(1000000)
#define P DFU_FRAME_PACING_30_PERIOD_NS
_Static_assert(DFU_FRAME_PACING_CORRECTED_30 == 0,
               "zero-initialized future-family configs must be corrected");
static uint64_t now_ns, work[8], starts[2048], targets[4096], overshoot;
static unsigned renders, attempts, interrupts, clock_reads, fail_read;
static int sleep_error, clock_error_after_sleep, backwards_after_sleep;
static int backwards_in_render;
static int invalid_after_sleep;
static unsigned work_count;
static int present_after_sleep, slept;
static unsigned barrier_calls;
static unsigned invalid_from, invalid_kind;

static uint64_t present_count(void *unused)
{
    (void)unused;
    return present_after_sleep && slept ? (uint64_t)renders : 0;
}

static int barrier(void *unused)
{
    (void)unused;
    ++barrier_calls;
    /* The operator waited at the barrier: the guest resumes much later. */
    now_ns += 5 * UINT64_C(1000000000);
    return 0;
}

int dfu_test_clock_gettime(clockid_t clock, struct timespec *ts)
{
    assert(clock == CLOCK_MONOTONIC);
    ++clock_reads;
    if (clock_reads == fail_read) { errno = EIO; return -1; }
    ts->tv_sec = (time_t)(now_ns / UINT64_C(1000000000));
    ts->tv_nsec = (long)(now_ns % UINT64_C(1000000000));
    /* Malformed kernel-visible timespecs: every one of these must reach the
     * loop's EOVERFLOW rejection instead of being used as a deadline. */
    if (invalid_from && clock_reads >= invalid_from) {
        switch (invalid_kind) {
        case 1u: ts->tv_nsec = 1000000000L; break;
        case 2u: ts->tv_nsec = -1L; break;
        case 3u: ts->tv_sec = -1; break;
        default:
            ts->tv_sec = (time_t)(UINT64_MAX / UINT64_C(1000000000)) + 1;
            break;
        }
    }
    return 0;
}

int dfu_test_clock_nanosleep(clockid_t clock, int flags,
                            const struct timespec *deadline,
                            struct timespec *remaining)
{
    uint64_t target = (uint64_t)deadline->tv_sec * UINT64_C(1000000000) +
                      (uint64_t)deadline->tv_nsec;
    assert(clock == CLOCK_MONOTONIC && flags == TIMER_ABSTIME && !remaining);
    assert(attempts < sizeof(targets) / sizeof(targets[0]));
    targets[attempts++] = target;
    if (interrupts) { --interrupts; now_ns += MS; return EINTR; }
    if (sleep_error) return sleep_error;
    if (now_ns < target) now_ns = target;
    now_ns += overshoot;
    slept = 1;
    if (clock_error_after_sleep) fail_read = clock_reads + 1;
    if (invalid_after_sleep) invalid_from = clock_reads + 1;
    if (backwards_after_sleep) now_ns = target - 1;
    return 0;
}

static int render(void *unused)
{
    (void)unused;
    assert(renders < sizeof(starts) / sizeof(starts[0]));
    starts[renders] = now_ns;
    now_ns += work[renders % work_count];
    if (backwards_in_render) now_ns = starts[renders] - 1;
    ++renders;
    return 1;
}

static void reset(uint64_t initial)
{
    now_ns = initial;
    memset(work, 0, sizeof(work));
    memset(starts, 0, sizeof(starts));
    memset(targets, 0, sizeof(targets));
    renders = attempts = interrupts = clock_reads = fail_read = 0;
    sleep_error = clock_error_after_sleep = backwards_after_sleep = 0;
    backwards_in_render = 0;
    invalid_from = invalid_kind = 0;
    invalid_after_sleep = 0;
    overshoot = 0;
    work_count = 1;
    present_after_sleep = 0;
    slept = 0;
    barrier_calls = 0;
}

static int run(dfu_frame_pacing_mode mode, unsigned count, uint64_t period,
               dfu_frame_loop_receipt *receipt)
{
    dfu_frame_loop_config c = {.max_iterations=count,
        .frame_period_ns=period, .continue_after_present=1, .pacing_mode=mode};
    dfu_frame_loop_callbacks cb = {.render=render};
    return dfu_frame_loop_run(&c, &cb, receipt);
}

static int run_default(unsigned count, uint64_t period,
                       dfu_frame_loop_receipt *receipt)
{
    /* Deliberately omit pacing_mode: this is the future-family/refactoring
     * regression, independent of the environment parser. */
    dfu_frame_loop_config c = {.max_iterations=count,
        .frame_period_ns=period, .continue_after_present=1};
    dfu_frame_loop_callbacks cb = {.render=render};
    return dfu_frame_loop_run(&c, &cb, receipt);
}

int main(void)
{
    dfu_frame_loop_receipt r;
    dfu_frame_pacing_mode mode;
    uint64_t legacy_starts[8], legacy_targets[8];
    unsigned i;
    assert(P == UINT64_C(33333334)); /* Independent 30 FPS ceiling oracle. */
    assert(dfu_frame_pacing_parse(NULL, &mode) == 0 &&
           mode == DFU_FRAME_PACING_CORRECTED_30);
    assert(dfu_frame_pacing_parse("", &mode) < 0);
    assert(dfu_frame_pacing_parse("legacy", &mode) == 0 &&
           mode == DFU_FRAME_PACING_LEGACY);
    assert(dfu_frame_pacing_parse("corrected-30", &mode) == 0 &&
           mode == DFU_FRAME_PACING_CORRECTED_30);
    assert(dfu_frame_pacing_parse("1", &mode) < 0);
    assert(dfu_frame_pacing_parse("corrected", &mode) < 0);
    assert(dfu_frame_pacing_parse("legacy", NULL) < 0);

    /* Early work is included even in the first period; no relative-sleep
     * drift and no uncapped busy loop, including a valid monotonic zero. */
    reset(0); work[0] = 5 * MS;
    assert(run_default(1000, 16666667, &r) == 0);
    for (i=0; i<1000; ++i) assert(starts[i] == i * UINT64_C(33333334));
    assert(attempts == 999 && r.pacing_intervals == 999 && !r.pacing_overruns);
    /* The receipt field is an interval total: frame-start to frame-start. */
    assert(r.pacing_interval_total_ns == 999 * P);

    /* 27.286 ms work must retain the 30 Hz cap, waiting only the remaining
     * 6.047338 ms; this synthetic result is not a measured hardware FPS. */
    reset(100 * MS); work[0] = 27285996;
    assert(run(DFU_FRAME_PACING_CORRECTED_30, 4, 16666667, &r) == 0);
    assert(starts[1] - starts[0] == P);
    assert(r.pacing_intervals == 3 && r.pacing_interval_total_ns == 3 * P);

    /* Exhausted and repeated missed periods cause no extra sleep. */
    reset(100 * MS); work[0] = P;
    assert(run_default(4, 0, &r) == 0);
    assert(!attempts && r.pacing_overruns == 3);
    assert(r.pacing_intervals == 3 && r.pacing_interval_total_ns == 3 * P);
    reset(100 * MS); work[0] = 70 * MS;
    assert(run_default(4, 16666667, &r) == 0);
    assert(!attempts && r.pacing_overruns == 3);
    for (i=1; i<4; ++i) assert(starts[i] - starts[i-1] == 70 * MS);

    /* Slow/fast alternation discards schedule debt without catch-up bursts. */
    reset(100 * MS); work_count=2; work[0]=40*MS; work[1]=2*MS;
    assert(run(DFU_FRAME_PACING_CORRECTED_30, 7, 16666667, &r) == 0);
    for (i=1; i<7; ++i)
        assert(starts[i]-starts[i-1] == (i % 2 ? 40*MS : P));
    assert(attempts == 3 && r.pacing_overruns == 3);

    /* Hundreds of fast/slow alternations must not accumulate deadline debt,
     * relative-work drift, or catch-up bursts in the production default. */
    reset(100 * MS); work_count=4;
    work[0]=0; work[1]=40*MS; work[2]=15*MS; work[3]=70*MS;
    assert(run_default(1001, 16666667, &r) == 0);
    {
        const uint64_t cadence[] = {33333334, 40000000, 33333334, 70000000};
        uint64_t expected = 100 * MS;
        for (i=0; i<1001; ++i) {
            assert(starts[i] == expected);
            expected += cadence[i % 4];
        }
    }
    assert(attempts == 500 && r.pacing_overruns == 500);

    /* Longer requested periods remain authoritative. */
    reset(100 * MS); work[0]=MS;
    assert(run(DFU_FRAME_PACING_CORRECTED_30, 3, 50*MS, &r) == 0);
    assert(starts[1]-starts[0] == 50*MS);

    /* EINTR retries the identical absolute deadline, not another period. */
    reset(100 * MS); work[0]=MS; interrupts=3;
    assert(run(DFU_FRAME_PACING_CORRECTED_30, 2, 16666667, &r) == 0);
    assert(attempts == 4 && starts[1]-starts[0] == P);
    for (i=1; i<attempts; ++i) assert(targets[i] == targets[0]);

    /* Oversleep cannot accumulate catch-up debt or shorten the next period. */
    reset(100 * MS); work[0]=MS; overshoot=5*MS;
    assert(run(DFU_FRAME_PACING_CORRECTED_30, 4, 16666667, &r) == 0);
    for (i=1; i<4; ++i) assert(starts[i]-starts[i-1] == P+5*MS);

    /* A present observed after the pacing sleep (the normal guest swap) hands
     * control to the coordination barrier.  Its restart anchors the next frame
     * at the resume instant: no overrun is charged and the next period is a
     * full one, even though the barrier itself took seconds. */
    reset(100 * MS); present_after_sleep = 1;
    {
        dfu_frame_loop_config c = {.max_iterations=4, .frame_period_ns=16666667,
                                   .continue_after_present=1};
        dfu_frame_loop_callbacks cb = {.render=render,
                                       .present_count=present_count,
                                       .after_first_present=barrier};
        assert(dfu_frame_loop_run(&c, &cb, &r) == 0);
    }
    assert(barrier_calls == 1);
    assert(r.pacing_overruns == 0);
    assert(starts[1] - starts[0] == 5 * UINT64_C(1000000000) + P);

    /* Fail closed on sleep errors, failed clocks, backwards time, and
     * deadline addition overflow; never continue rendering uncapped. */
    reset(100 * MS); sleep_error=EINVAL;
    assert(run(DFU_FRAME_PACING_CORRECTED_30, 3, 0, &r) < 0);
    assert(renders == 1 && attempts == 1 && r.pacing_error == EINVAL);
    assert(r.stop_reason == DFU_FRAME_LOOP_STOP_PACING_ERROR);
    reset(100 * MS); fail_read=1;
    assert(run(DFU_FRAME_PACING_CORRECTED_30, 3, 0, &r) < 0);
    assert(!renders && r.pacing_error == EIO);
    reset(100 * MS); clock_error_after_sleep=1;
    assert(run(DFU_FRAME_PACING_CORRECTED_30, 3, 0, &r) < 0);
    assert(renders == 1 && r.pacing_error == EIO);
    reset(100 * MS); backwards_after_sleep=1;
    assert(run(DFU_FRAME_PACING_CORRECTED_30, 3, 0, &r) < 0);
    assert(renders == 1 && r.pacing_error == EIO);
    reset(100 * MS); backwards_in_render=1;
    assert(run(DFU_FRAME_PACING_CORRECTED_30, 3, 0, &r) < 0);
    assert(renders == 1 && !attempts && r.pacing_error == EIO);
    reset(UINT64_MAX-P+1);
    assert(run(DFU_FRAME_PACING_CORRECTED_30, 3, 0, &r) < 0);
    assert(renders == 1 && !attempts && r.pacing_error == EOVERFLOW);

    /* Malformed kernel timespecs are the same fail-closed EOVERFLOW contract,
     * not just the deadline-addition guard above.  Every shape is rejected
     * before it can become a deadline, at the loop start and at the first
     * clock read inside pacing. */
    for (unsigned kind = 1u; kind <= 4u; ++kind) {
        reset(100 * MS); work[0] = MS;
        invalid_from = 1u; invalid_kind = kind;
        assert(run(DFU_FRAME_PACING_CORRECTED_30, 3, 0, &r) < 0);
        assert(!renders && !attempts && r.pacing_error == EOVERFLOW);
        assert(r.stop_reason == DFU_FRAME_LOOP_STOP_PACING_ERROR);
        reset(100 * MS); work[0] = MS;
        invalid_after_sleep = 1; invalid_kind = kind;
        assert(run(DFU_FRAME_PACING_CORRECTED_30, 3, 0, &r) < 0);
        assert(renders == 1 && attempts == 1 && r.pacing_error == EOVERFLOW);
        assert(r.stop_reason == DFU_FRAME_LOOP_STOP_PACING_ERROR);
        /* The diagnostic legacy path shares the same checked clock. */
        reset(100 * MS); work[0] = MS;
        invalid_from = 2u; invalid_kind = kind;
        assert(run(DFU_FRAME_PACING_LEGACY, 3, 16666667, &r) < 0);
        assert(renders == 1 && !attempts && r.pacing_error == EOVERFLOW);
    }
    invalid_from = invalid_kind = 0;

    /* Explicit diagnostic legacy fallback retains its golden timeline,
     * including the old penalty. It can never be selected by zero-init. */
    reset(100 * MS); work[0]=25*MS;
    assert(dfu_frame_pacing_parse("legacy", &mode) == 0);
    assert(run(mode, 4, 16666667, &r) == 0);
    assert(starts[0]==100*MS && starts[1]==141666667);
    assert(starts[2]==183333334 && starts[3]==225000001);
    memcpy(legacy_starts, starts, sizeof(legacy_starts));
    memcpy(legacy_targets, targets, sizeof(legacy_targets));
    reset(100 * MS); work[0]=25*MS;
    assert(run(DFU_FRAME_PACING_LEGACY, 4, 16666667, &r) == 0);
    assert(!memcmp(legacy_starts, starts, sizeof(legacy_starts)));
    assert(!memcmp(legacy_targets, targets, sizeof(legacy_targets)));
    reset(100 * MS); work[0]=5*MS;
    assert(run(DFU_FRAME_PACING_LEGACY, 4, 16666667, &r) == 0);
    assert(starts[1]==121666667 && starts[2]==138333334 && starts[3]==155000001);
    /* Legacy is a diagnostic fallback, not a licence to spin uncapped: a
     * sleep error must stop the loop exactly like the corrected path. */
    reset(100 * MS); sleep_error = EINVAL;
    assert(run(DFU_FRAME_PACING_LEGACY, 3, 16666667, &r) < 0);
    assert(renders == 1 && attempts == 1 && r.pacing_error == EINVAL);
    assert(r.stop_reason == DFU_FRAME_LOOP_STOP_PACING_ERROR);
    reset(100 * MS);
    assert(run((dfu_frame_pacing_mode)99, 3, 0, &r) < 0 && !renders);

    dfu_frame_trace_export();
    puts("DFU DETERMINISTIC FRAME PACING: PASS (synthetic clocks)");
    return 0;
}
