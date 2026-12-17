#ifndef KERNEL_H
#define KERNEL_H
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>

/* ------------ configuration ------------ */
#define SCHED_RR            0
#define SCHED_PRIO          1
#ifndef SCHED_POLICY
#define SCHED_POLICY        SCHED_PRIO
#endif
#define TICK_HZ             1000u
#define CPU_HZ              12000000u
#define TIME_SLICE_TICKS    10u         /* round-robin quantum */
#define MAX_TASKS           12
#define DEFAULT_STACK       2048u
#define STACK_CANARY        0xDEADBEEFu
#define STACK_FILL          0xA5A5A5A5u

/* ------------ system calls (svc #n) ------------ */
#define SYS_YIELD     0
#define SYS_SLEEP     1
#define SYS_WRITE     2
#define SYS_ALLOC     3
#define SYS_FREE      4
#define SYS_SEM_WAIT  5
#define SYS_SEM_POST  6
#define SYS_EXIT      7
#define SYS_TICKS     8
#define SYS_SPAWN     9
#define SYS_PS        10

/* ------------ kernel objects ------------ */
typedef enum { T_UNUSED = 0, T_READY, T_RUNNING, T_SLEEPING, T_BLOCKED, T_TERMINATED } tstate_t;

typedef struct sem {
    int32_t  count;
    int32_t  owner;          /* task id holding it (mutex mode), -1 if free */
    uint32_t mutex;          /* 1 = ownership tracked + deadlock detection  */
} sem_t;

typedef void (*task_fn)(void *);

typedef struct tcb {
    uint32_t *sp;            /* MUST stay first: PendSV asm relies on it    */
    uint8_t   id, prio, state, _pad;
    uint32_t  wake_tick;
    uint32_t  wait_seq;
    sem_t    *wait_sem;
    uint32_t *stack_base;
    uint32_t  stack_size;
    uint32_t  run_ticks;
    const char *name;
} tcb_t;

/* ------------ kernel internals ------------ */
extern tcb_t *current_tcb;
extern volatile uint32_t ticks;
void kernel_start(void);
int  task_create(const char *name, task_fn fn, void *arg, uint8_t prio, uint32_t stack_bytes);
void kernel_init(void);
void ps_dump(void);

/* memory manager */
void  mem_init(void *start, void *end);
void *kmalloc(uint32_t n);
void  kfree(void *p);
void  mem_dump(void);

/* lib */
void uart_write(const char *s, uint32_t n);
int  vformat(char *out, int n, const char *fmt, va_list ap);
void kprintf(const char *fmt, ...);
void *memset(void *d, int c, size_t n);
void *memcpy(void *d, const void *s, size_t n);

/* ------------ user-side API (system-call stubs) ------------ */
#define _S(x) #x
#define S(x)  _S(x)
#define SYSCALL(ret, name, args, num) \
    __attribute__((naked, noinline)) ret name args { __asm volatile("svc #" S(num) "\n bx lr"); }
#define DECL_SYSCALL(ret, name, args) ret name args

DECL_SYSCALL(void,     sys_yield, (void));
DECL_SYSCALL(void,     sys_sleep, (uint32_t ticks));
DECL_SYSCALL(int,      sys_write, (const char *buf, uint32_t len));
DECL_SYSCALL(void *,   sys_alloc, (uint32_t n));
DECL_SYSCALL(void,     sys_free,  (void *p));
DECL_SYSCALL(int,      sem_wait,  (sem_t *s));      /* 0 ok, -1 deadlock refused */
DECL_SYSCALL(void,     sem_post,  (sem_t *s));
DECL_SYSCALL(void,     sys_exit,  (void));
DECL_SYSCALL(uint32_t, sys_ticks, (void));
DECL_SYSCALL(int,      sys_spawn, (task_fn fn, uint32_t prio, const char *name));
DECL_SYSCALL(void,     sys_ps,    (void));

static inline void sem_init(sem_t *s, int count, int is_mutex)
{ s->count = count; s->owner = -1; s->mutex = (uint32_t)is_mutex; }

int printf(const char *fmt, ...);
#endif
