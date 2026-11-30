#include <stdio.h>
#include <ulib.h>

int zero;

int
main(void) {
    // C 的除零是未定义行为；显式执行 RV64 DIVW，验证架构定义的 -1 结果。
    int value;
    int numerator = 1;
    asm volatile("divw %0, %1, %2"
                 : "=r"(value) : "r"(numerator), "r"(zero));
    assert(value == -1);
    cprintf("value is %d.\n", value);
    return 0;
}

