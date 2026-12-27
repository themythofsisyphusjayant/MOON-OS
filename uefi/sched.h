/* Bare-metal 100 Hz PIT IRQ0 Round-Robin Task Accounting & Scheduler Telemetry
 * Tracks live per-task tick slices, context switches, and ring/state metadata
 * for the GUI Activity Monitor ([Tasks] tab in Vault & System) and SCHED/PS.
 */
#ifndef MOONOS_SCHED_H
#define MOONOS_SCHED_H

#include <stdint.h>

#define SCHED_MAX_TASKS 4
#define SCHED_QUANTUM_TICKS 5 /* 50 ms slice @ 100 Hz PIT */

typedef struct {
    const char *name;
    uint8_t  ring;     /* 0 = R0, 3 = R3 */
    uint8_t  state;    /* 0=READY, 1=RUN, 2=EXIT, 3=KILLED */
    uint64_t ticks;
} SchedTask;

static SchedTask g_sched_tasks[SCHED_MAX_TASKS] = {
    { "kernel",      0, 1, 0 },
    { "compositor",  0, 0, 0 },
    { "r3_worker",   3, 2, 0 },
    { "r3_pf_probe", 3, 3, 0 },
};

static volatile uint64_t g_sched_ctx_sw = 0;
static volatile uint32_t g_sched_cur_pid = 0;
static volatile uint32_t g_sched_slice = 0;

/* Called from 100 Hz PIT IRQ0 handler (idt.h) */
static inline void sched_irq_tick(void) {
    uint32_t cur = g_sched_cur_pid;
    if (cur < SCHED_MAX_TASKS) g_sched_tasks[cur].ticks++;
    g_sched_slice++;
    if (g_sched_slice >= SCHED_QUANTUM_TICKS) {
        g_sched_slice = 0;
        /* Round-robin between live kernel-mode runnable tasks (PID 0 & 1) */
        uint32_t next = (cur == 0) ? 1U : 0U;
        if (g_sched_tasks[cur].state == 1) g_sched_tasks[cur].state = 0;
        g_sched_tasks[next].state = 1;
        g_sched_cur_pid = next;
        g_sched_ctx_sw++;
    }
}

#endif
