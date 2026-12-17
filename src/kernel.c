/* ===================================================================
 *  kernel.c - tasks, scheduler, SysTick, SVC syscalls, semaphores,
 *             deadlock detection, fault handling, CPU statistics
 * =================================================================== */
#include "kernel.h"

#define SCB_ICSR   (*(volatile uint32_t *)0xE000ED04)
#define SCB_SHPR2  (*(volatile uint32_t *)0xE000ED1C)   /* SVC priority     */
#define SCB_SHPR3  (*(volatile uint32_t *)0xE000ED20)   /* PendSV, SysTick  */
#define SCB_CFSR   (*(volatile uint32_t *)0xE000ED28)
#define SCB_HFSR   (*(volatile uint32_t *)0xE000ED2C)
#define SYST_CSR   (*(volatile uint32_t *)0xE000E010)
#define SYST_RVR   (*(volatile uint32_t *)0xE000E014)
#define SYST_CVR   (*(volatile uint32_t *)0xE000E018)

tcb_t  tasks[MAX_TASKS];
tcb_t  boot_tcb = { .state = T_RUNNING, .name = "boot" };
tcb_t *current_tcb = &boot_tcb;
volatile uint32_t ticks;

static uint32_t slice, idle_ticks, ctx_switches, wait_seq;
static uint32_t snap_total, snap_idle;          /* window for CPU% */
extern uint8_t _heap_start, _heap_end;

static const char *const st_name[] = { "-", "READY", "RUN", "SLEEP", "BLOCK", "DEAD" };

static inline void pend_sv(void) { SCB_ICSR = 1u << 28; }

/* ---------------- task creation / stack management ---------------- */
static void task_return(void) { sys_exit(); }   /* LR of every new task */

int task_create(const char *name, task_fn fn, void *arg, uint8_t prio, uint32_t stack_bytes)
{
    int id = -1;
    for (int i = 0; i < MAX_TASKS; i++) if (tasks[i].state == T_UNUSED) { id = i; break; }
    if (id < 0) return -1;
    stack_bytes = (stack_bytes + 7u) & ~7u;
    uint32_t *stk = kmalloc(stack_bytes);
    if (!stk) return -1;

    uint32_t words = stack_bytes / 4;
    for (uint32_t i = 0; i < words; i++) stk[i] = STACK_FILL;   /* high-water mark */
    stk[0] = STACK_CANARY;                                      /* overflow guard  */

    uint32_t *sp = stk + words - 16;            /* 8 sw-saved + 8 hw-stacked regs */
    for (int i = 0; i < 8; i++) sp[i] = 0;      /* r4-r11 */
    sp[8]  = (uint32_t)arg;                     /* r0  */
    sp[9]  = sp[10] = sp[11] = sp[12] = 0;      /* r1,r2,r3,r12 */
    sp[13] = (uint32_t)task_return;             /* lr  : returning ends the task */
    sp[14] = (uint32_t)fn & ~1u;                /* pc  */
    sp[15] = 0x01000000u;                       /* xpsr (Thumb bit) */

    tcb_t *t = &tasks[id];
    t->sp = sp; t->id = (uint8_t)id; t->prio = prio; t->state = T_READY;
    t->wake_tick = 0; t->wait_sem = 0; t->run_ticks = 0;
    t->stack_base = stk; t->stack_size = stack_bytes; t->name = name;
    return id;
}

static void idle_task(void *a) { (void)a; for (;;) __asm volatile("wfi"); }

/* ---------------- scheduler ---------------- */
static tcb_t *pick_next(tcb_t *old)
{
    tcb_t *best = 0;
    for (int i = 1; i <= MAX_TASKS; i++) {             /* round-robin walk, old last */
        tcb_t *t = &tasks[(old->id + i) % MAX_TASKS];
        if (t == &tasks[0] || t->state != T_READY) continue;   /* idle only as fallback */
#if SCHED_POLICY == SCHED_RR
        return t;
#else
        if (!best || t->prio < best->prio) best = t;   /* lower number = higher priority */
#endif
    }
    return best ? best : &tasks[0];
}

static void reap_dead(void)
{
    for (int i = 1; i < MAX_TASKS; i++)
        if (tasks[i].state == T_TERMINATED) { kfree(tasks[i].stack_base); tasks[i].state = T_UNUSED; }
}

/* Called from PendSV (asm) after the old context is saved. */
tcb_t *schedule(void)
{
    tcb_t *old = current_tcb;
    if (old->state == T_RUNNING) old->state = T_READY;
    if (old->stack_base && old->state != T_TERMINATED && old->stack_base[0] != STACK_CANARY) {
        kprintf("[KERNEL] STACK OVERFLOW in task '%s' - killed\n", old->name);
        old->state = T_TERMINATED;
    }
    reap_dead();
    tcb_t *n = pick_next(old);
    n->state = T_RUNNING;
    if (n != old) ctx_switches++;
    slice = 0;
    current_tcb = n;
    return n;
}

/* ---------------- SysTick: the timer interrupt ---------------- */
void SysTick_Handler(void)
{
    ticks++;
    tcb_t *c = current_tcb;
    if (c != &boot_tcb) { c->run_ticks++; if (c == &tasks[0]) idle_ticks++; }

    int resched = (c == &tasks[0]);
    for (int i = 1; i < MAX_TASKS; i++) {
        tcb_t *t = &tasks[i];
        if (t->state == T_SLEEPING && (int32_t)(ticks - t->wake_tick) >= 0) { t->state = T_READY; resched = 1; }
    }
    if (++slice >= TIME_SLICE_TICKS) resched = 1;
    if (resched) pend_sv();                         /* -> PendSV -> schedule() */
}

/* ---------------- semaphores + deadlock detection ---------------- */
static int deadlock_check(tcb_t *me, sem_t *s)
{
    int o = s->owner;
    for (int hops = 0; o >= 0 && hops < MAX_TASKS; hops++) {
        if (o == me->id) {
            kprintf("[KERNEL] DEADLOCK detected: %s", me->name);
            int p = s->owner;
            for (int h = 0; h <= hops; h++) {
                kprintf(" -> %s", tasks[p].name);
                p = tasks[p].wait_sem ? tasks[p].wait_sem->owner : -1;
            }
            kprintf("  (request refused)\n");
            return 1;
        }
        tcb_t *t = &tasks[o];
        if (t->state != T_BLOCKED || !t->wait_sem || !t->wait_sem->mutex) return 0;
        o = t->wait_sem->owner;
    }
    return 0;
}

static int sem_wait_k(sem_t *s)
{
    tcb_t *me = current_tcb;
    if (s->count > 0) { s->count--; if (s->mutex) s->owner = me->id; return 0; }
    if (s->mutex && deadlock_check(me, s)) return -1;
    me->state = T_BLOCKED; me->wait_sem = s; me->wait_seq = ++wait_seq;
    pend_sv();
    return 0;                                   /* ownership is handed over by sem_post */
}

static void sem_post_k(sem_t *s)
{
    tcb_t *w = 0;
    for (int i = 1; i < MAX_TASKS; i++) {        /* best waiter: priority, then FIFO */
        tcb_t *t = &tasks[i];
        if (t->state != T_BLOCKED || t->wait_sem != s) continue;
        if (!w || t->prio < w->prio || (t->prio == w->prio && t->wait_seq < w->wait_seq)) w = t;
    }
    if (w) { w->state = T_READY; w->wait_sem = 0; if (s->mutex) s->owner = w->id; pend_sv(); }
    else   { s->count++; if (s->mutex) s->owner = -1; }
}

/* ---------------- CPU utilization / task table ---------------- */
void ps_dump(void)
{
    uint32_t total = 0;
    for (int i = 0; i < MAX_TASKS; i++) total += tasks[i].run_ticks;
    if (!total) total = 1;
    uint32_t wt = total - snap_total, wi = idle_ticks - snap_idle;
    uint32_t cum10 = 1000u - idle_ticks * 1000u / total;
    uint32_t win10 = wt ? 1000u - wi * 1000u / wt : 0;
    snap_total = total; snap_idle = idle_ticks;

    kprintf("\n=== t=%ums  sched=%s  ctx-switches=%u  CPU: total %u.%u%%  last-window %u.%u%% ===\n",
            ticks, SCHED_POLICY == SCHED_RR ? "RoundRobin" : "Priority", ctx_switches,
            cum10 / 10, cum10 % 10, win10 / 10, win10 % 10);
    kprintf(" ID NAME      PRI STATE   CPU%%   STACK used/size\n");
    for (int i = 0; i < MAX_TASKS; i++) {
        tcb_t *t = &tasks[i];
        if (t->state == T_UNUSED) continue;
        uint32_t w = t->stack_size / 4, k = 1;
        while (k < w && t->stack_base[k] == STACK_FILL) k++;
        uint32_t p10 = t->run_ticks * 1000u / total;
        kprintf(" %2d %-9s %3d %-7s %2u.%u   %u/%u B\n", t->id, t->name, t->prio,
                st_name[t->state], p10 / 10, p10 % 10, (w - k) * 4, t->stack_size);
    }
    mem_dump();
    kprintf("\n");
}

/* ---------------- SVC dispatcher ---------------- */
void svc_dispatch(uint32_t *f)
{
    uint8_t n = ((uint8_t *)f[6])[-2];          /* imm8 of the svc instruction */
    tcb_t *cur = current_tcb;
    uint32_t r = 0;
    switch (n) {
    case SYS_YIELD:    pend_sv(); break;
    case SYS_SLEEP:    if (f[0]) { cur->wake_tick = ticks + f[0]; cur->state = T_SLEEPING; }
                       pend_sv(); break;
    case SYS_WRITE:    uart_write((const char *)f[0], f[1]); r = f[1]; break;
    case SYS_ALLOC:    r = (uint32_t)kmalloc(f[0]); break;
    case SYS_FREE:     kfree((void *)f[0]); break;
    case SYS_SEM_WAIT: r = (uint32_t)sem_wait_k((sem_t *)f[0]); break;
    case SYS_SEM_POST: sem_post_k((sem_t *)f[0]); break;
    case SYS_EXIT:     cur->state = T_TERMINATED; pend_sv(); break;
    case SYS_TICKS:    r = ticks; break;
    case SYS_SPAWN:    r = (uint32_t)task_create((const char *)f[2], (task_fn)f[0], 0, (uint8_t)f[1], DEFAULT_STACK); break;
    case SYS_PS:       ps_dump(); break;
    default:           r = (uint32_t)-1; break;
    }
    f[0] = r;                                   /* return value -> r0 of caller */
}

/* ---------------- exceptions ---------------- */
void fault_dispatch(uint32_t *f, uint32_t lr)
{
    kprintf("\n[KERNEL] HARD FAULT  pc=%x  cfsr=%x  hfsr=%x  task='%s'\n",
            f[6], SCB_CFSR, SCB_HFSR, current_tcb->name);
    SCB_CFSR = SCB_CFSR; SCB_HFSR = SCB_HFSR;               /* write-1-to-clear */
    if (!(lr & 8) || current_tcb == &boot_tcb || current_tcb == &tasks[0]) {
        kprintf("[KERNEL] fault in kernel context - system halted\n");
        for (;;) __asm volatile("wfi");
    }
    kprintf("[KERNEL] terminating faulting task, system continues\n");
    current_tcb->state = T_TERMINATED;
    pend_sv();                                  /* PendSV runs before the bad instruction retries */
}

/* ---------------- init ---------------- */
void kernel_init(void)
{
    mem_init(&_heap_start, &_heap_end);
    task_create("idle", idle_task, 0, 255, 256);            /* always tasks[0] */

    SCB_SHPR2 = 0x00000000u;                    /* SVC     : highest      */
    SCB_SHPR3 = 0xFFFF0000u;                    /* PendSV + SysTick lowest (never preempt each other) */
    SYST_RVR = CPU_HZ / TICK_HZ - 1;
    SYST_CVR = 0;
    SYST_CSR = 7;                               /* enable | interrupt | core clock */
}
