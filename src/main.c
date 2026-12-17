/* ===================================================================
 *  main.c - bootloader banner + demo user tasks (all run unprivileged)
 * =================================================================== */
#include "kernel.h"

/* ---- 1. Producer / consumer: counting + mutex semaphores ---- */
#define BUF_N 4
static int buf[BUF_N], head, tail;
static sem_t s_empty, s_full, s_mutex;

static void producer(void *a)
{
    (void)a;
    for (int i = 1;; i++) {
        sem_wait(&s_empty); sem_wait(&s_mutex);
        buf[head] = i; head = (head + 1) % BUF_N;
        sem_post(&s_mutex); sem_post(&s_full);
        printf("[PROD] put %d\n", i);
        sys_sleep(100);
    }
}
static void consumer(void *a)
{
    (void)a;
    for (;;) {
        sem_wait(&s_full); sem_wait(&s_mutex);
        int v = buf[tail]; tail = (tail + 1) % BUF_N;
        sem_post(&s_mutex); sem_post(&s_empty);
        printf("[CONS] got %d\n", v);
        sys_sleep(250);                         /* slower than producer -> producer blocks */
    }
}

/* ---- 2. Periodic CPU workers with different priorities ---- */
typedef struct { const char *tag; uint32_t work, period; } worker_t;
static const worker_t W[] = { {"HI", 20, 100}, {"MED", 30, 100}, {"LOW", 20, 100} };

static void busy(uint32_t t) { uint32_t e = sys_ticks() + t; while ((int32_t)(sys_ticks() - e) < 0) { } }
static void worker(void *a)
{
    const worker_t *w = a;
    for (uint32_t n = 1;; n++) {
        busy(w->work);
        if (n % 20 == 0) printf("[WORK-%s] %u cycles done\n", w->tag, n);
        sys_sleep(w->period);
    }
}

/* ---- 3. Memory manager test ---- */
static void memtest(void *a)
{
    (void)a;
    sys_sleep(400);
    uint8_t *p1 = sys_alloc(100), *p2 = sys_alloc(200), *p3 = sys_alloc(300);
    printf("[MEM] p1=%x p2=%x p3=%x\n", (uint32_t)p1, (uint32_t)p2, (uint32_t)p3);
    for (int i = 0; i < 100; i++) p1[i] = (uint8_t)i;
    sys_free(p2);
    uint8_t *p4 = sys_alloc(150);
    printf("[MEM] freed p2, alloc(150) -> %x (%s)\n", (uint32_t)p4, p4 == p2 ? "reused hole" : "new block");
    sys_free(p1); sys_free(p3); sys_free(p4);
    sys_free(p4);                                    /* double free is detected */
    printf("[MEM] all freed (blocks coalesced)\n");
    sys_exit();
}

/* ---- 4. Dynamic task creation ---- */
static void child(void *a)
{
    (void)a;
    for (int i = 1; i <= 3; i++) { printf("[CHILD] hello %d/3\n", i); sys_sleep(200); }
    /* returning ends the task (task_return -> sys_exit) */
}
static void spawner(void *a)
{
    (void)a;
    sys_sleep(1500);
    printf("[SPAWN] creating child task\n");
    sys_spawn(child, 2, "child");
    sys_exit();
}

/* ---- 5. Deadlock demo: A takes M1 then M2, B takes M2 then M1 ---- */
static sem_t m1, m2;
static void dl_a(void *x)
{
    (void)x; sys_sleep(5000);
    sem_wait(&m1); printf("[A] holds M1\n"); sys_sleep(50);
    printf("[A] wants M2\n");
    if (sem_wait(&m2) < 0) printf("[A] deadlock refused\n"); else { printf("[A] got M2\n"); sem_post(&m2); }
    sem_post(&m1); printf("[A] done\n"); sys_exit();
}
static void dl_b(void *x)
{
    (void)x; sys_sleep(5000);
    sem_wait(&m2); printf("[B] holds M2\n"); sys_sleep(50);
    printf("[B] wants M1\n");
    if (sem_wait(&m1) < 0) { printf("[B] deadlock refused, releasing M2\n"); }
    else { printf("[B] got M1\n"); sem_post(&m1); }
    sem_post(&m2); printf("[B] done\n"); sys_exit();
}

/* ---- 6. Fault demo: task executes an illegal instruction ---- */
static void rogue(void *a)
{
    (void)a; sys_sleep(3200);
    printf("[ROGUE] executing an undefined instruction...\n");
    __asm volatile(".short 0xde00");   /* UDF */
    printf("[ROGUE] (never printed)\n");
}

/* ---- 7. Monitor ---- */
static void monitor(void *a)
{
    (void)a;
    for (;;) { sys_sleep(2000); sys_ps(); }
}

void kmain(void)
{
    kprintf("\n\n+------------------------------------------+\n");
    kprintf("|  Mini OS  |  ARM Cortex-M3  |  QEMU lm3s6965 |\n");
    kprintf("+------------------------------------------+\n");
    kprintf("[BOOT] .data/.bss initialised, entering kernel\n");
    kernel_init();

    sem_init(&s_empty, BUF_N, 0); sem_init(&s_full, 0, 0); sem_init(&s_mutex, 1, 1);
    sem_init(&m1, 1, 1);          sem_init(&m2, 1, 1);

    task_create("producer", producer, 0, 2, DEFAULT_STACK);
    task_create("consumer", consumer, 0, 2, DEFAULT_STACK);
    task_create("work-HI",  worker, (void *)&W[0], 1, DEFAULT_STACK);
    task_create("work-MED", worker, (void *)&W[1], 3, DEFAULT_STACK);
    task_create("work-LOW", worker, (void *)&W[2], 5, DEFAULT_STACK);
    task_create("memtest",  memtest,  0, 4, DEFAULT_STACK);
    task_create("spawner",  spawner,  0, 4, DEFAULT_STACK);
    task_create("dl-A",     dl_a,     0, 4, DEFAULT_STACK);
    task_create("dl-B",     dl_b,     0, 4, DEFAULT_STACK);
    task_create("rogue",    rogue,    0, 4, DEFAULT_STACK);
    task_create("monitor",  monitor,  0, 6, DEFAULT_STACK);
    kprintf("[BOOT] %s scheduling, tick=%u Hz, slice=%u ticks\n",
            SCHED_POLICY == SCHED_RR ? "Round-Robin" : "Priority", TICK_HZ, TIME_SLICE_TICKS);
    kernel_start();                             /* never returns */
}
