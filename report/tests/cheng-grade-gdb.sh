#!/bin/sh
# The course script connects before pointing GDB at a RISC-V ELF.
gdb-multiarch -ex 'set architecture riscv:rv64' -ex 'file bin/kernel' "$@"
result=$?

if [ "$result" -eq 0 ] && [ -n "${LAB6_GRADE_SERIAL_PATH:-}" ]; then
    cp .qemu.out "$LAB6_GRADE_SERIAL_PATH" || exit $?
fi
exit "$result"
