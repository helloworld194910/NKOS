#include <defs.h>
#include <mmu.h>
#include <memlayout.h>
#include <clock.h>
#include <trap.h>
#include <riscv.h>
#include <stdio.h>
#include <assert.h>
#include <console.h>
#include <vmm.h>
#include <kdebug.h>
#include <unistd.h>
#include <syscall.h>
#include <error.h>
#include <sched.h>
#include <sync.h>
#include <sbi.h>
#include <proc.h>

#define TICK_NUM 2

static void print_ticks()
{
    cprintf("%d ticks\n", TICK_NUM);
#ifdef DEBUG_GRADE
    cprintf("End of Test.\n");
    panic("EOT: kernel seems ok.");
#endif
}

/* idt_init - initialize IDT to each of the entry points in kern/trap/vectors.S */
void idt_init(void)
{
    extern void __alltraps(void);
    /* Set sscratch register to 0, indicating to exception vector that we are
     * presently executing in the kernel */
    write_csr(sscratch, 0);
    /* Set the exception vector address */
    write_csr(stvec, &__alltraps);
    /* Allow kernel to access user memory */
    set_csr(sstatus, SSTATUS_SUM);
}

/* trap_in_kernel - test if trap happened in kernel */
bool trap_in_kernel(struct trapframe *tf)
{
    return (tf->status & SSTATUS_SPP) != 0;
}

void print_trapframe(struct trapframe *tf)
{
    cprintf("trapframe at %p\n", tf);
    print_regs(&tf->gpr);
    cprintf("  status   0x%08x\n", tf->status);
    cprintf("  epc      0x%08x\n", tf->epc);
    cprintf("  tval 0x%08x\n", tf->tval);
    cprintf("  cause    0x%08x\n", tf->cause);
}

void print_regs(struct pushregs *gpr)
{
    cprintf("  zero     0x%08x\n", gpr->zero);
    cprintf("  ra       0x%08x\n", gpr->ra);
    cprintf("  sp       0x%08x\n", gpr->sp);
    cprintf("  gp       0x%08x\n", gpr->gp);
    cprintf("  tp       0x%08x\n", gpr->tp);
    cprintf("  t0       0x%08x\n", gpr->t0);
    cprintf("  t1       0x%08x\n", gpr->t1);
    cprintf("  t2       0x%08x\n", gpr->t2);
    cprintf("  s0       0x%08x\n", gpr->s0);
    cprintf("  s1       0x%08x\n", gpr->s1);
    cprintf("  a0       0x%08x\n", gpr->a0);
    cprintf("  a1       0x%08x\n", gpr->a1);
    cprintf("  a2       0x%08x\n", gpr->a2);
    cprintf("  a3       0x%08x\n", gpr->a3);
    cprintf("  a4       0x%08x\n", gpr->a4);
    cprintf("  a5       0x%08x\n", gpr->a5);
    cprintf("  a6       0x%08x\n", gpr->a6);
    cprintf("  a7       0x%08x\n", gpr->a7);
    cprintf("  s2       0x%08x\n", gpr->s2);
    cprintf("  s3       0x%08x\n", gpr->s3);
    cprintf("  s4       0x%08x\n", gpr->s4);
    cprintf("  s5       0x%08x\n", gpr->s5);
    cprintf("  s6       0x%08x\n", gpr->s6);
    cprintf("  s7       0x%08x\n", gpr->s7);
    cprintf("  s8       0x%08x\n", gpr->s8);
    cprintf("  s9       0x%08x\n", gpr->s9);
    cprintf("  s10      0x%08x\n", gpr->s10);
    cprintf("  s11      0x%08x\n", gpr->s11);
    cprintf("  t3       0x%08x\n", gpr->t3);
    cprintf("  t4       0x%08x\n", gpr->t4);
    cprintf("  t5       0x%08x\n", gpr->t5);
    cprintf("  t6       0x%08x\n", gpr->t6);
}

extern struct mm_struct *check_mm_struct;

// lab3:填写你在lab3中实现的代码
void kernel_execve_ret(struct trapframe *tf, uintptr_t kstacktop);

// LAB5:填写你在lab5中实现的代码
void interrupt_handler(struct trapframe *tf) {
    const uintptr_t bit = (uintptr_t)1 << (sizeof(tf->cause) * 8 - 1);
    switch (tf->cause & ~bit) {
    case IRQ_S_SOFT:
        clear_csr(sip, MIP_SSIP);
        break;
    case IRQ_S_TIMER:
        //lab6 function1-2 2412790 update interrupt_handler
        clock_set_next_event();
        ++ticks;
        if (current != NULL) {
            run_timer_list();
        }
        break;
    default:
        print_trapframe(tf);
        break;
    }
    // An asynchronous interrupt must not advance the saved PC.
}

static int exception_inst_length(uintptr_t epc) {
    uint16_t low16 = *(const uint16_t *)epc;

    if ((low16 & 0x3) != 0x3) {
        return 2; /* 16 位压缩指令 */
    }
    if ((low16 & 0x1f) != 0x1f) {
        return 4; /* 32 位指令 */
    }
    return 0; /* >= 48 位指令：本实验不支持 */
}

//lab5 function1 2412790: user system-call entry and fault handling.
//lab5 function3 2413921: 在这里插入 COW 写缺页分支。
void exception_handler(struct trapframe *tf) {
    if (!trap_in_kernel(tf)) {
        if (tf->cause == CAUSE_USER_ECALL) {
            /* fork copies this frame; its child must also resume after ecall. */
            tf->epc += 4;
            syscall();
            return;
        }
        /* 可恢复的 COW 写缺页必须在"用户异常一律结束进程"之前处理。
         * 只有 do_cow_pgfault 明确返回 0 才继续执行，其余情况保持原策略：
         * 打印现场并让当前进程退出，不能把非法写当成可恢复缺页吞掉。 */
        if (tf->cause == CAUSE_STORE_PAGE_FAULT && current != NULL &&
            do_cow_pgfault(current->mm, tf->tval) == 0) {
            return; /* 页已私有化，sret 后重新执行这条 store */
        }
        print_trapframe(tf);
        do_exit(-E_KILLED);
        return;
    }
    /* 内核态也可能代表用户写入用户内存（copy_to_user），同样可能命中只读 COW 页。
     * 只有确认是 COW 页才恢复，其余内核缺页保持原有诊断路径，不掩盖真实错误。 */
    if (tf->cause == CAUSE_STORE_PAGE_FAULT && current != NULL &&
        current->mm != NULL && do_cow_pgfault(current->mm, tf->tval) == 0) {
        return;
    }
    uintptr_t epc = tf->epc;
    int len;

    switch (tf->cause) {
    case CAUSE_ILLEGAL_INSTRUCTION:
        /* 按规定先打印原故障地址，再根据编码跳过 2/4 字节。
         * 不直接依赖 badvaddr/stval 解码，因为其内容未必提供完整指令。 */
        cprintf("Illegal instruction at %p\n", (void *)epc);
        len = exception_inst_length(epc);
        if (len == 2 || len == 4) {
            tf->epc = epc + len;
        } else {
            /* 长度无法确认（>= 48 位）：不擅自推进，仅诊断兜底。 */
            print_trapframe(tf);
        }
        break;

    case CAUSE_BREAKPOINT:
        /* ebreak 与 c.ebreak 的原因码相同，但长度可分别为 4/2 字节；
         * 必须读取实际编码，确保返回落到紧随断点后的指令边界。 */
        cprintf("Breakpoint at %p\n", (void *)epc);
        len = exception_inst_length(epc);
        if (len == 2 || len == 4) {
            tf->epc = epc + len;
        } else {
            /* 长度无法确认（>= 48 位）：不擅自推进，仅诊断兜底。 */
            print_trapframe(tf);
        }
        break;

    default:
        /* 其他未要求恢复的同步异常：只打印，不读取 epc 处指令，
         * 即使测试帧 epc=0 也不会在此取指。现场不变意味着这里只做
         * 诊断兜底，真实故障返回后仍可能重复发生，尚无通用恢复策略。 */
        print_trapframe(tf);
        break;
    }
}

static inline void trap_dispatch(struct trapframe *tf)
{
    if ((intptr_t)tf->cause < 0)
    {
        // interrupts
        interrupt_handler(tf);
    }
    else
    {
        // exceptions
        exception_handler(tf);
    }
}

/* *
 * trap - handles or dispatches an exception/interrupt. if and when trap() returns,
 * the code in kern/trap/trapentry.S restores the old CPU state saved in the
 * trapframe and then uses the iret instruction to return from the exception.
 * */
void trap(struct trapframe *tf)
{
    // dispatch based on what type of trap occurred
    //    cputs("some trap");
    if (current == NULL)
    {
        trap_dispatch(tf);
    }
    else
    {
        struct trapframe *otf = current->tf;
        current->tf = tf;

        bool in_kernel = trap_in_kernel(tf);

        trap_dispatch(tf);

        current->tf = otf;
        if (!in_kernel)
        {
            if (current->flags & PF_EXITING)
            {
                do_exit(-E_KILLED);
            }
            if (current->need_resched)
            {
                schedule();
            }
        }
    }
}
