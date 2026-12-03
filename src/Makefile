# Makefile for kacchiOS
#
# On macOS use the i686-elf cross compiler (brew install i686-elf-gcc qemu).
# On Linux the normal gcc with -m32 works (gcc-multilib).
ifneq ($(shell which i686-elf-gcc 2>/dev/null),)
  CC = i686-elf-gcc
  LD = i686-elf-ld
  AS = i686-elf-as
else
  CC = gcc
  LD = ld
  AS = as
endif

CFLAGS = -m32 -std=gnu11 -ffreestanding -O2 -Wall -Wextra -nostdinc \
         -fno-builtin -fno-stack-protector -fno-pie -fno-pic \
         -fno-asynchronous-unwind-tables -I.
ASFLAGS = --32
LDFLAGS = -m elf_i386

OBJS = boot.o kernel.o serial.o string.o kprintf.o \
       interrupt.o isr.o ctxsw.o \
       memory.o process.o scheduler.o ipc.o \
       shell.o tests.o

all: kernel.elf

kernel.elf: $(OBJS) link.ld
	$(LD) $(LDFLAGS) -T link.ld -o $@ $(OBJS)

%.o: %.c *.h
	$(CC) $(CFLAGS) -c $< -o $@

%.o: %.S
	$(AS) $(ASFLAGS) $< -o $@

run: kernel.elf
	qemu-system-i386 -kernel kernel.elf -m 64M -serial stdio -display none

run-vga: kernel.elf
	qemu-system-i386 -kernel kernel.elf -m 64M -serial mon:stdio

debug: kernel.elf
	qemu-system-i386 -kernel kernel.elf -m 64M -serial stdio -display none -s -S &
	@echo "Waiting for GDB connection on port 1234..."
	@echo "In another terminal run: gdb -ex 'target remote localhost:1234' -ex 'symbol-file kernel.elf'"

clean:
	rm -f *.o kernel.elf

.PHONY: all run run-vga debug clean
