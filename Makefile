# Mini OS - ARM Cortex-M3 (QEMU lm3s6965evb)
#   make            build        make run   run in QEMU  (quit: Ctrl-A then X)
#   make POLICY=0   round-robin  make debug start QEMU waiting for GDB
CROSS  ?= arm-none-eabi-
POLICY ?= 1            # 0 = Round Robin, 1 = Priority
CC      = $(CROSS)gcc
CFLAGS  = -mcpu=cortex-m3 -mthumb -O1 -g -Wall -Wextra -ffreestanding -fno-builtin \
          -fno-tree-loop-distribute-patterns -DSCHED_POLICY=$(POLICY)
LDFLAGS = -T linker.ld -nostdlib -Wl,--gc-sections -Wl,-Map=build/mini_os.map
SRC     = src/startup.s src/kernel.c src/mem.c src/lib.c src/syscalls.c src/main.c
OBJ     = $(patsubst src/%,build/%.o,$(SRC))
QEMU    = qemu-system-arm -M lm3s6965evb -cpu cortex-m3 -nographic -kernel build/mini_os.elf

all: build/mini_os.elf
build/%.o: src/%
	@mkdir -p build
	$(CC) $(CFLAGS) -c $< -o $@
build/mini_os.elf: $(OBJ) linker.ld
	$(CC) $(CFLAGS) $(LDFLAGS) $(OBJ) -lgcc -o $@
	$(CROSS)size $@
run: all
	$(QEMU)
debug: all
	$(QEMU) -S -gdb tcp::1234
gdb:
	$(CROSS)gdb build/mini_os.elf -ex "target remote :1234" -ex "break PendSV_Handler" -ex "break svc_dispatch" -ex continue
clean:
	rm -rf build
.PHONY: all run debug gdb clean
