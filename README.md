# Mini OS — ARM Cortex-M3 (QEMU)

## Run
    sudo apt install gcc-arm-none-eabi qemu-system-arm gdb-multiarch
    make run              # Priority scheduling   (quit: Ctrl-A, then X)
    make run POLICY=0     # Round Robin
    make debug            # QEMU waits for GDB;  in 2nd terminal: make gdb

## Architecture (matches the diagram)
    SysTick (1 kHz) -> pends PendSV -> PendSV_Handler (asm: save r4-r11, call schedule(), restore) -> next task

| Feature | Where |
|---|---|
| Bootloader (vector table, .data copy, .bss zero) | src/startup.s `Reset_Handler` |
| Context switch | src/startup.s `PendSV_Handler` |
| Scheduler (RR / Priority, `-DSCHED_POLICY`) | src/kernel.c `pick_next`, `schedule` |
| Process mgmt (create, sleep, exit, spawn) | src/kernel.c `task_create`, `svc_dispatch` |
| Memory mgmt (first-fit, split, coalesce, double-free check) | src/mem.c |
| Interrupts / exceptions (SysTick, SVC, PendSV, HardFault) | startup.s + kernel.c |
| System calls (`svc #n`, tasks run unprivileged) | src/syscalls.c, `svc_dispatch` |
| Semaphores / mutexes | kernel.c `sem_wait_k`, `sem_post_k` |
| Deadlock detection (wait-for cycle, request refused) | kernel.c `deadlock_check` |
| Stack mgmt (canary overflow check, high-water mark) | kernel.c `task_create`, `ps_dump` |
| CPU utilization (per task, total, per window) | kernel.c `ps_dump` |

## Demo tasks (src/main.c)
producer/consumer (semaphores), 3 periodic workers (priorities 1/3/5), memory test,
dynamic spawn, deadlock A/B, rogue task (illegal instruction -> killed), monitor (task table every 2 s).

## Limits
No priority inheritance; mutexes held by a killed task are not auto-released; single core, no MPU.
