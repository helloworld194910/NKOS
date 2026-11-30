#include <stdio.h>
#include <ulib.h>

/* RISC-V 用户态不能写 supervisor CSR，必须由内核终止该进程。 */

int
main(void) {
    asm volatile("csrw sscratch, zero" ::: "memory");
    panic("FAIL: T.T\n");
}

