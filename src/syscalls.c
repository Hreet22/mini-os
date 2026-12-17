/* User-side system-call stubs: args already sit in r0-r3 (AAPCS), the kernel
 * reads them from the stacked frame and writes the result back into r0.     */
#include "kernel.h"
#pragma GCC diagnostic ignored "-Wunused-parameter"
SYSCALL(void,     sys_yield, (void),                              SYS_YIELD)
SYSCALL(void,     sys_sleep, (uint32_t t),                        SYS_SLEEP)
SYSCALL(int,      sys_write, (const char *b, uint32_t n),         SYS_WRITE)
SYSCALL(void *,   sys_alloc, (uint32_t n),                        SYS_ALLOC)
SYSCALL(void,     sys_free,  (void *p),                           SYS_FREE)
SYSCALL(int,      sem_wait,  (sem_t *s),                          SYS_SEM_WAIT)
SYSCALL(void,     sem_post,  (sem_t *s),                          SYS_SEM_POST)
SYSCALL(void,     sys_exit,  (void),                              SYS_EXIT)
SYSCALL(uint32_t, sys_ticks, (void),                              SYS_TICKS)
SYSCALL(int,      sys_spawn, (task_fn f, uint32_t p, const char *n), SYS_SPAWN)
SYSCALL(void,     sys_ps,    (void),                              SYS_PS)
