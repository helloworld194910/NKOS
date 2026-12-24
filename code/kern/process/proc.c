#include <proc.h>
#include <kmalloc.h>
#include <string.h>
#include <sync.h>
#include <pmm.h>
#include <error.h>
#include <sched.h>
#include <elf.h>
#include <vmm.h>
#include <trap.h>
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <unistd.h>
#include <sbi.h>
#include <check_sync_extra.h>

/* ------------- process/thread mechanism design&implementation -------------
(an simplified Linux process/thread mechanism )
introduction:
  ucore implements a simple process/thread mechanism. process contains the independent memory sapce, at least one threads
for execution, the kernel data(for management), processor state (for context switch), files(in lab6), etc. ucore needs to
manage all these details efficiently. In ucore, a thread is just a special kind of process(share process's memory).
------------------------------
process state       :     meaning               -- reason
    PROC_UNINIT     :   uninitialized           -- alloc_proc
    PROC_SLEEPING   :   sleeping                -- try_free_pages, do_wait, do_sleep
    PROC_RUNNABLE   :   runnable(maybe running) -- proc_init, wakeup_proc,
    PROC_ZOMBIE     :   almost dead             -- do_exit

-----------------------------
process state changing:

  alloc_proc                                 RUNNING
      +                                   +--<----<--+
      +                                   + proc_run +
      V                                   +-->---->--+
PROC_UNINIT -- proc_init/wakeup_proc --> PROC_RUNNABLE -- try_free_pages/do_wait/do_sleep --> PROC_SLEEPING --
                                           A      +                                                           +
                                           |      +--- do_exit --> PROC_ZOMBIE                                +
                                           +                                                                  +
                                           -----------------------wakeup_proc----------------------------------
-----------------------------
process relations
parent:           proc->parent  (proc is children)
children:         proc->cptr    (proc is parent)
older sibling:    proc->optr    (proc is younger sibling)
younger sibling:  proc->yptr    (proc is older sibling)
-----------------------------
related syscall for process:
SYS_exit        : process exit,                           -->do_exit
SYS_fork        : create child process, dup mm            -->do_fork-->wakeup_proc
SYS_wait        : wait process                            -->do_wait
SYS_exec        : after fork, process execute a program   -->load a program and refresh the mm
SYS_clone       : create child thread                     -->do_fork-->wakeup_proc
SYS_yield       : process flag itself need resecheduling, -- proc->need_sched=1, then scheduler will rescheule this process
SYS_sleep       : process sleep                           -->do_sleep
SYS_kill        : kill process                            -->do_kill-->proc->flags |= PF_EXITING
                                                                 -->wakeup_proc-->do_wait-->do_exit
SYS_getpid      : get the process's pid

*/

// the process set's list
list_entry_t proc_list;

#define HASH_SHIFT 10
#define HASH_LIST_SIZE (1 << HASH_SHIFT)
#define pid_hashfn(x) (hash32(x, HASH_SHIFT))

// has list for process set based on pid
static list_entry_t hash_list[HASH_LIST_SIZE];

// idle proc
struct proc_struct *idleproc = NULL;
// init proc
struct proc_struct *initproc = NULL;
// current proc
struct proc_struct *current = NULL;

static int nr_process = 0;

void kernel_thread_entry(void);
void forkrets(struct trapframe *tf);
void switch_to(struct context *from, struct context *to);

//lab4 请补充你在lab4中的代码

//lab5 function2 2411824 update alloc_proc

// 初始化 Lab5 PCB；内核栈分配、PID 和进程登记由 do_fork 完成。
static struct proc_struct *
alloc_proc(void)
{
    struct proc_struct *proc = kmalloc(sizeof(struct proc_struct));
    if (proc != NULL)
    {
        proc->state = PROC_UNINIT; // 刚创建，尚未进入调度
        proc->pid = -1;            // 身份还未分配
        proc->runs = 0;            // 还没运行过
        proc->kstack = 0;          // 内核栈稍后由 setup_kstack 分配
        proc->need_resched = 0;
        proc->parent = NULL;
        proc->mm = NULL; // 内核线程没有用户地址空间
        memset(&(proc->context), 0, sizeof(struct context));
        proc->tf = NULL;
        proc->pgdir = boot_pgdir_pa; // 内核线程共享内核页表(物理地址，给 satp 用)
        proc->flags = 0;
        memset(proc->name, 0, sizeof(proc->name));
        list_init(&proc->list_link);
        list_init(&proc->hash_link);
        // 尚未退出、等待或接入进程树，后续由 set_links 建立亲属关系。
        proc->exit_code = 0;
        proc->wait_state = 0;
        proc->cptr = proc->yptr = proc->optr = NULL;
        proc->sync_waiting_for = NULL;
        //lab6 function1-1 2412790 update alloc_proc
        proc->rq = NULL;
        list_init(&proc->run_link);
        proc->time_slice = 0;
        skew_heap_init(&proc->lab6_run_pool);
        proc->lab6_stride = 0;
        proc->lab6_priority = 1;
    }
    return proc;
}


// set_proc_name - set the name of proc
char *
set_proc_name(struct proc_struct *proc, const char *name)
{
    memset(proc->name, 0, sizeof(proc->name));
    return memcpy(proc->name, name, PROC_NAME_LEN);
}

// get_proc_name - get the name of proc
char *
get_proc_name(struct proc_struct *proc)
{
    static char name[PROC_NAME_LEN + 1];
    memset(name, 0, sizeof(name));
    return memcpy(name, proc->name, PROC_NAME_LEN);
}

// set_links - set the relation links of process
static void
set_links(struct proc_struct *proc)
{
    list_add(&proc_list, &(proc->list_link));
    proc->yptr = NULL;
    if ((proc->optr = proc->parent->cptr) != NULL)
    {
        proc->optr->yptr = proc;
    }
    proc->parent->cptr = proc;
    nr_process++;
}

// remove_links - clean the relation links of process
static void
remove_links(struct proc_struct *proc)
{
    list_del(&(proc->list_link));
    if (proc->optr != NULL)
    {
        proc->optr->yptr = proc->yptr;
    }
    if (proc->yptr != NULL)
    {
        proc->yptr->optr = proc->optr;
    }
    else
    {
        proc->parent->cptr = proc->optr;
    }
    nr_process--;
}

// get_pid - alloc a unique pid for process
static int
get_pid(void)
{
    static_assert(MAX_PID > MAX_PROCESS);
    struct proc_struct *proc;
    list_entry_t *list = &proc_list, *le;
    static int next_safe = MAX_PID, last_pid = MAX_PID;
    if (++last_pid >= MAX_PID)
    {
        last_pid = 1;
        goto inside;
    }
    if (last_pid >= next_safe)
    {
    inside:
        next_safe = MAX_PID;
    repeat:
        le = list;
        while ((le = list_next(le)) != list)
        {
            proc = le2proc(le, list_link);
            if (proc->pid == last_pid)
            {
                if (++last_pid >= next_safe)
                {
                    if (last_pid >= MAX_PID)
                    {
                        last_pid = 1;
                    }
                    next_safe = MAX_PID;
                    goto repeat;
                }
            }
            else if (proc->pid > last_pid && next_safe > proc->pid)
            {
                next_safe = proc->pid;
            }
        }
    }
    return last_pid;
}






// forkret -- the first kernel entry point of a new thread/process
// NOTE: the addr of forkret is setted in copy_thread function
//       after switch_to, the current proc will execute here.
static void
forkret(void)
{
    forkrets(current->tf);
}

// hash_proc - add proc into proc hash_list
static void
hash_proc(struct proc_struct *proc)
{
    list_add(hash_list + pid_hashfn(proc->pid), &(proc->hash_link));
}

// unhash_proc - delete proc from proc hash_list
static void
unhash_proc(struct proc_struct *proc)
{
    list_del(&(proc->hash_link));
}

// find_proc - find proc frome proc hash_list according to pid
struct proc_struct *
find_proc(int pid)
{
    if (0 < pid && pid < MAX_PID)
    {
        list_entry_t *list = hash_list + pid_hashfn(pid), *le = list;
        while ((le = list_next(le)) != list)
        {
            struct proc_struct *proc = le2proc(le, hash_link);
            if (proc->pid == pid)
            {
                return proc;
            }
        }
    }
    return NULL;
}

//lab5 function2 2411824 update kernel_thread

int kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags)
{
    // 手工构造一个"模板中断帧"，因为创建第一个线程时没有父进程现场可以复制
    struct trapframe tf;
    memset(&tf, 0, sizeof(struct trapframe));

    // kernel_thread_entry 会执行：a0 = s1; jalr s0
    // 所以把入口函数放 s0、参数放 s1
    tf.gpr.s0 = (uintptr_t)fn;
    tf.gpr.s1 = (uintptr_t)arg;

    // 恢复现场时先保持 SIE=0，sret 再按 SPP 返回 S 态并从 SPIE 恢复 SIE。
    tf.status = (read_csr(sstatus) | SSTATUS_SPP | SSTATUS_SPIE) & ~SSTATUS_SIE;

    // 新线程恢复现场后从这里开始执行
    tf.epc = (uintptr_t)kernel_thread_entry;

    // 内核线程共享内核地址空间，所以带上 CLONE_VM
    return do_fork(clone_flags | CLONE_VM, 0, &tf);
}


// setup_kstack - alloc pages with size KSTACKPAGE as process kernel stack
static int
setup_kstack(struct proc_struct *proc)
{
    struct Page *page = alloc_pages(KSTACKPAGE);
    if (page != NULL)
    {
        proc->kstack = (uintptr_t)page2kva(page);
        return 0;
    }
    return -E_NO_MEM;
}

// put_kstack - free the memory space of process kernel stack
static void
put_kstack(struct proc_struct *proc)
{
    free_pages(kva2page((void *)(proc->kstack)), KSTACKPAGE);
}

// setup_pgdir - alloc one page as PDT
static int
setup_pgdir(struct mm_struct *mm)
{
    struct Page *page;
    if ((page = alloc_page()) == NULL)
    {
        return -E_NO_MEM;
    }
    pde_t *pgdir = page2kva(page);
    memcpy(pgdir, boot_pgdir_va, PGSIZE);

    mm->pgdir = pgdir;
    return 0;
}

// put_pgdir - free the memory space of PDT
static void
put_pgdir(struct mm_struct *mm)
{
    free_page(kva2page(mm->pgdir));
}

//lab5 function3 2413921: copy_mm — 决定子进程共享还是复制父进程的用户地址空间。
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc)
{
    struct mm_struct *mm, *oldmm = current->mm;
    int ret = 0;

    // 路径一 内核线程：父子都没有用户地址空间，沿用内核页表 boot_pgdir_pa。
    if (oldmm == NULL)
    {
        proc->mm = NULL;
        proc->pgdir = boot_pgdir_pa;
        return 0;
    }

    // 路径二 CLONE_VM：子线程与父进程共享同一个 mm，只增加引用计数。
    // proc->pgdir 直接沿用父进程页表根，退出时由 mm_count 决定谁负责释放。
    if (clone_flags & CLONE_VM)
    {
        mm_count_inc(oldmm);
        proc->mm = oldmm;
        proc->pgdir = PADDR(oldmm->pgdir);
        return 0;
    }

    // 路径三 fork：新建 mm 与页表根，再按 vma 逐段复制用户地址空间。
    if ((mm = mm_create()) == NULL)
    {
        return -E_NO_MEM;
    }
    // setup_pgdir 会复制内核高半区映射，使用户页表也能进入内核。
    if ((ret = setup_pgdir(mm)) != 0)
    {
        mm_destroy(mm);
        return ret;
    }

    lock_mm(oldmm);
    {
        ret = dup_mmap(mm, oldmm);
    }
    unlock_mm(oldmm);

    if (ret != 0)
    {
        // 复制失败：本进程还没登记，直接拆掉刚建的一半地址空间。
        exit_mmap(mm);
        put_pgdir(mm);
        mm_destroy(mm);
        return ret;
    }

    // 新建的 mm 由本进程独占，初值 1 与 do_exit 中的 mm_count_dec 配对。
    mm_count_inc(mm);
    proc->mm = mm;
    // satp 需要物理地址；mm->pgdir 是页表根的内核虚拟地址。
    proc->pgdir = PADDR(mm->pgdir);
    return 0;
}



//lab5 function2 2411824

// 为内核线程或用户子进程准备独立的 trapframe 与首次调度上下文。
static void copy_thread(struct proc_struct *proc, uintptr_t esp, struct trapframe *tf)
{
    // 内核栈顶向下留出一个 trapframe 的空间
    proc->tf = (struct trapframe *)(proc->kstack + KSTACKSIZE) - 1;
    *(proc->tf) = *tf;

    // 保留源帧的 epc、status 和其他寄存器，仅设置子进程返回值与栈指针。
    proc->tf->gpr.a0 = 0;
    // 用户态栈指针；内核线程传进来的 esp 为 0，就用中断帧自身的位置
    proc->tf->gpr.sp = (esp == 0) ? (uintptr_t)proc->tf : esp;

    // 首次 switch_to 不应恢复未定义的被调用者保存寄存器。
    memset(&(proc->context), 0, sizeof(proc->context));

    // 关键：上下文 ra 指向 forkret，sp 指向中断帧。
    // 新线程第一次被 switch_to 切换进来时，ret 会跳到 forkret，
    // forkret 调 forkrets(current->tf) 把 sp 换成中断帧，再由 __trapret 恢复所有寄存器
    proc->context.ra = (uintptr_t)forkret;
    proc->context.sp = (uintptr_t)(proc->tf);
}

//lab5 function2 2411824: user_main 在文件尾 exec 宏定义之后实现。
static int user_main(void *arg);
void check_sync(void);

static int
init_main(void *arg)
{
    (void)arg;
    cprintf("this initproc, pid = %d, name = \"%s\"\n", current->pid, get_proc_name(current));
    size_t free_before = nr_free_pages();
    size_t heap_before = kallocated();
    size_t heap_pages_before = kmalloc_pages();
    check_sync_probe();
    check_rcu();
    check_sync();
    cprintf("[lab7] synchronization checks complete\n");
    int pid = kernel_thread(user_main, NULL, 0);
    if (pid <= 0) {
        panic("create user_main failed: %d", pid);
    }
    assert(find_proc(pid) != NULL && find_proc(pid)->parent == initproc);

    int ret;
    while ((ret = do_wait(0, NULL)) == 0) {
        // 包括用户进程退出后托管给 init 的孤儿，逐个回收。
    }
    assert(ret == -E_BAD_PROC);
    assert(current == initproc && current->mm == NULL);
    assert(current->cptr == NULL && current->wait_state == 0);
    assert(current->parent == idleproc && current->yptr == NULL && current->optr == NULL);
    assert(nr_process == 2);
    assert(list_next(&proc_list) == &initproc->list_link);
    assert(list_prev(&proc_list) == &initproc->list_link);
    cprintf("all user-mode processes have quit.\n");

    // 分别验证活跃堆对象和非堆物理页；SLOB 缓存仍被分配器持有，并非泄漏。
    size_t free_after = nr_free_pages();
    size_t heap_after = kallocated();
    size_t heap_pages_after = kmalloc_pages();
    if (heap_after != heap_before ||
        free_after + heap_pages_after != free_before + heap_pages_before) {
        panic("init memory mismatch: free %lu -> %lu, heap bytes %lu -> %lu, "
              "heap pages %lu -> %lu", free_before, free_after,
              heap_before, heap_after, heap_pages_before, heap_pages_after);
    }
    cprintf("init check memory pass.\n");
    sbi_shutdown();
    while (1) {
        schedule();
    }
}

void proc_init(void)
{
    int i;

    // 初始化进程链表与哈希表（按 pid 索引）
    list_init(&proc_list);
    for (i = 0; i < HASH_LIST_SIZE; i++)
    {
        list_init(hash_list + i);
    }

    // idleproc 不是 fork 出来的，而是直接复用 kern_init 至今的执行现场
    if ((idleproc = alloc_proc()) == NULL)
    {
        panic("cannot alloc idleproc.\n");
    }
    idleproc->pid = 0;
    idleproc->state = PROC_RUNNABLE;
    idleproc->kstack = (uintptr_t)bootstack; // 直接使用启动阶段的内核栈
    idleproc->need_resched = 1;              // 尽快让出 CPU
    set_proc_name(idleproc, "idle");
    nr_process++;
    // 注意：idleproc 不挂入 proc_list，它只是调度器的"保底线程"
    current = idleproc;

    // 第一个真正的内核线程：init_main
    int pid = kernel_thread(init_main, "Hello world!!", 0);
    if (pid <= 0)
    {
        panic("create init_main failed.\n");
    }
    initproc = find_proc(pid);

    assert(idleproc != NULL && idleproc->pid == 0);
    assert(initproc != NULL && initproc->pid == 1);
    set_proc_name(initproc, "init");
}

void proc_run(struct proc_struct *proc)
{
    if (proc != current)
    {
        bool intr_flag;
        struct proc_struct *prev, *next = proc;

        // 切换过程中 current、satp、执行现场必须保持一致，所以要关中断
        local_intr_save(intr_flag);
        {
            prev = current;
            // 1. 更新当前线程
            current = proc;
            // 2. 切换页表（内核线程 pgdir 都是 boot_pgdir_pa，切换是幂等的，
            //    但保留这一步才能在后续实验支持用户进程）
            lsatp(next->pgdir);
            // SATP 写入本身不清除旧的地址转换缓存。
            flush_tlb();
            // 3. 保存 prev 的现场、恢复 next 的现场
            switch_to(&(prev->context), &(next->context));
        }
        local_intr_restore(intr_flag);
    }
}

void cpu_idle(void)
{
    while (1)
    {
        if (current->need_resched)
        {
            schedule();
        }
    }
}


//lab5 function3 2413921: 撤销 copy_mm 已建立的地址空间，供 do_fork 失败回滚使用。
static void put_mm(struct proc_struct *proc)
{
    struct mm_struct *mm = proc->mm;
    if (mm == NULL)
    {
        // 内核线程路径没有用户地址空间，无需回收。
        return;
    }
    // 共享路径只减少引用；复制路径引用归零后由本次 fork 负责整份释放。
    // 引用归零时 mm 一定不是 current->mm：共享时 current 自己还持有一份引用。
    if (mm_count_dec(mm) == 0)
    {
        assert(mm != current->mm);
        exit_mmap(mm);
        put_pgdir(mm);
        mm_destroy(mm);
    }
    proc->mm = NULL;
    proc->pgdir = boot_pgdir_pa;
}

//lab5 function3 2413921: do_fork — 创建、复制、登记并唤醒子进程。
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf)
{
    int ret = -E_NO_FREE_PROC;
    struct proc_struct *proc;

    if (nr_process >= MAX_PROCESS)
    {
        goto fork_out;
    }
    // 1. 分配 PCB
    if ((proc = alloc_proc()) == NULL)
    {
        ret = -E_NO_MEM;
        goto fork_out;
    }
    // 子进程的父进程就是当前进程
    proc->parent = current;

    // 2. 分配内核栈（KSTACKPAGE 个连续物理页）
    ret = setup_kstack(proc);
    if (ret != 0)
    {
        goto bad_fork_cleanup_proc;
    }

    // 3. 处理地址空间：内核线程共享内核页表，fork 复制用户地址空间。
    //    成功后 proc->pgdir 已指向子进程要用的页表根。
    ret = copy_mm(clone_flags, proc);
    if (ret != 0)
    {
        goto bad_fork_cleanup_kstack;
    }

    // 4. 设置中断帧与上下文：子进程从 a0 = 0 返回，执行现场由 tf 复制而来。
    copy_thread(proc, stack, tf);

    // 5. 在同一临界区内取 PID、登记并唤醒，保证调度器不会看到半个子进程。
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        if (nr_process >= MAX_PROCESS)
        {
            ret = -E_NO_FREE_PROC;
        }
        else
        {
            proc->pid = get_pid();
            hash_proc(proc);
            set_links(proc);
            wakeup_proc(proc);
            ret = proc->pid;
        }
    }
    local_intr_restore(intr_flag);
    if (ret < 0)
    {
        // 已复制地址空间但没能登记：连地址空间一起回滚。
        goto bad_fork_cleanup_mm;
    }

fork_out:
    return ret;

bad_fork_cleanup_mm:
    put_mm(proc);
bad_fork_cleanup_kstack:
    put_kstack(proc);
bad_fork_cleanup_proc:
    kfree(proc);
    goto fork_out;
}

//lab5 function4 2412790: exit, yield and kill.
int
do_exit(int error_code)
{
    if (current == idleproc || current == initproc)
    {
        panic("protected process cannot exit");
    }

    struct mm_struct *mm = current->mm;
    if (mm != NULL)
    {
        /* Stop using this page-table root before releasing its last reference. */
        current->pgdir = boot_pgdir_pa;
        lsatp(boot_pgdir_pa);
        flush_tlb();
        current->mm = NULL;
        if (mm_count_dec(mm) == 0)
        {
            exit_mmap(mm);
            put_pgdir(mm);
            mm_destroy(mm);
        }
    }

    bool intr_flag;
    local_intr_save(intr_flag);
    current->exit_code = error_code;
    current->state = PROC_ZOMBIE;

    struct proc_struct *parent = current->parent;
    if (parent != NULL && parent->state == PROC_SLEEPING && parent->wait_state == WT_CHILD)
    {
        wakeup_proc(parent);
    }

    /* cptr is the newest child, optr points to the next older sibling. */
    while (current->cptr != NULL)
    {
        struct proc_struct *child = current->cptr;
        current->cptr = child->optr;
        if (current->cptr != NULL)
        {
            current->cptr->yptr = NULL;
        }

        child->parent = initproc;
        child->yptr = NULL;
        child->optr = initproc->cptr;
        if (child->optr != NULL)
        {
            child->optr->yptr = child;
        }
        initproc->cptr = child;
        if (child->state == PROC_ZOMBIE && initproc->state == PROC_SLEEPING &&
            initproc->wait_state == WT_CHILD)
        {
            wakeup_proc(initproc);
        }
    }
    local_intr_restore(intr_flag);

    /* do_wait can reclaim the PCB and kernel stack after this switch. */
    schedule();
    panic("do_exit resumed the exiting process");
}

int
do_yield(void)
{
    current->need_resched = 1;
    return 0;
}

int
do_kill(int pid)
{
    bool intr_flag;
    int ret = -E_INVAL;
    local_intr_save(intr_flag);
    struct proc_struct *proc = find_proc(pid);
    if (proc != NULL && proc != idleproc && proc != initproc && proc->state != PROC_ZOMBIE)
    {
        ret = -E_KILLED;
        if (!(proc->flags & PF_EXITING))
        {
            proc->flags |= PF_EXITING;
            if (proc->state == PROC_SLEEPING && (proc->wait_state & WT_INTERRUPTED))
            {
                wakeup_proc(proc);
            }
            ret = 0;
        }
    }
    local_intr_restore(intr_flag);
    return ret;
}


#define __KERNEL_EXECVE(name, binary, size) ({           \
    cprintf("kernel_execve: pid = %d, name = \"%s\".\n", \
            current->pid, name);                         \
    kernel_execve(name, binary, (size_t)(size));         \
})

#define KERNEL_EXECVE(x) ({                                    \
    extern unsigned char _binary_obj___user_##x##_out_start[], \
        _binary_obj___user_##x##_out_size[];                   \
    __KERNEL_EXECVE(#x, _binary_obj___user_##x##_out_start,    \
                    _binary_obj___user_##x##_out_size);        \
})

#define __KERNEL_EXECVE2(x, xstart, xsize) ({   \
    extern unsigned char xstart[], xsize[];     \
    __KERNEL_EXECVE(#x, xstart, (size_t)xsize); \
})

#define KERNEL_EXECVE2(x, xstart, xsize) __KERNEL_EXECVE2(x, xstart, xsize)


//lab5 function2 2411824: ELF 装载、exec、wait 与用户程序入口。

// 先验证表区间，再逐项复制，避免直接解引用未对齐的 ELF 输入。
static void
icode_phdr(const unsigned char *binary, const struct elfhdr *elf,
           size_t index, struct proghdr *ph)
{
    memcpy(ph, binary + elf->e_phoff + index * sizeof(*ph), sizeof(*ph));
}

static int
validate_icode(const unsigned char *binary, size_t size)
{
    enum { ICODE_CLASS64 = 2, ICODE_LITTLE_ENDIAN = 1, ICODE_RISCV = 243,
           ICODE_EXECUTABLE = 2 };
    struct elfhdr elf;
    if (binary == NULL || size < sizeof(elf)) {
        return -E_INVAL_ELF;
    }
    memcpy(&elf, binary, sizeof(elf));
    if (elf.e_magic != ELF_MAGIC || elf.e_elf[0] != ICODE_CLASS64 ||
        elf.e_elf[1] != ICODE_LITTLE_ENDIAN || elf.e_elf[2] != 1 ||
        elf.e_type != ICODE_EXECUTABLE || elf.e_machine != ICODE_RISCV ||
        elf.e_version != 1 || elf.e_ehsize != sizeof(elf) ||
        elf.e_phentsize != sizeof(struct proghdr) || elf.e_phnum == 0 ||
        elf.e_phoff > size ||
        elf.e_phnum > (size - elf.e_phoff) / sizeof(struct proghdr)) {
        return -E_INVAL_ELF;
    }

    bool entry_found = 0;
    for (size_t i = 0; i < elf.e_phnum; i++) {
        struct proghdr ph;
        icode_phdr(binary, &elf, i, &ph);
        if (ph.p_type != ELF_PT_LOAD) {
            continue;
        }
        if (ph.p_filesz > ph.p_memsz || ph.p_offset > size ||
            ph.p_filesz > size - ph.p_offset) {
            return -E_INVAL_ELF;
        }
        if (ph.p_memsz == 0) {
            continue;
        }
        // 与 USERTOP 比较后再加法，页对齐的加法也不会溢出。
        if (ph.p_va < USERBASE || ph.p_va >= USERTOP ||
            ph.p_memsz > USERTOP - ph.p_va ||
            !(ph.p_flags & (ELF_PF_R | ELF_PF_W | ELF_PF_X))) {
            return -E_INVAL_ELF;
        }
        if (ph.p_align > 1 &&
            ((ph.p_align & (ph.p_align - 1)) != 0 ||
             ph.p_va % ph.p_align != ph.p_offset % ph.p_align)) {
            return -E_INVAL_ELF;
        }
        uintptr_t start = ROUNDDOWN(ph.p_va, PGSIZE);
        uintptr_t end = ROUNDUP(ph.p_va + ph.p_memsz, PGSIZE);
        if (!USER_ACCESS(start, end) || end > USTACKTOP - USTACKSIZE) {
            return -E_INVAL_ELF;
        }
        // 本实现每段使用独立 VMA，拒绝共享边界页，避免 mm_map 内部断言。
        for (size_t j = 0; j < i; j++) {
            struct proghdr prev;
            icode_phdr(binary, &elf, j, &prev);
            if (prev.p_type == ELF_PT_LOAD && prev.p_memsz != 0 &&
                start < ROUNDUP(prev.p_va + prev.p_memsz, PGSIZE) &&
                ROUNDDOWN(prev.p_va, PGSIZE) < end) {
                return -E_INVAL_ELF;
            }
        }
        if ((ph.p_flags & ELF_PF_X) &&
            ph.p_va <= elf.e_entry && elf.e_entry < ph.p_va + ph.p_memsz) {
            entry_found = 1;
        }
    }
    return entry_found ? 0 : -E_INVAL_ELF;
}

static int
load_icode(unsigned char *binary, size_t size)
{
    assert(current != NULL && current->tf != NULL && current->mm == NULL);
    assert(current->pgdir == boot_pgdir_pa);
    int ret = validate_icode(binary, size);
    if (ret != 0) {
        return ret;
    }
    struct mm_struct *mm = mm_create();
    if (mm == NULL) {
        return -E_NO_MEM;
    }
    if ((ret = setup_pgdir(mm)) != 0) {
        mm_destroy(mm);
        return ret;
    }

    struct elfhdr elf;
    memcpy(&elf, binary, sizeof(elf));
    for (size_t i = 0; i < elf.e_phnum; i++) {
        struct proghdr ph;
        icode_phdr(binary, &elf, i, &ph);
        if (ph.p_type != ELF_PT_LOAD || ph.p_memsz == 0) {
            continue;
        }
        uint32_t flags = 0, perm = PTE_U | PTE_A;
        if (ph.p_flags & ELF_PF_R) {
            flags |= VM_READ;
            perm |= PTE_R;
        }
        if (ph.p_flags & ELF_PF_W) {
            flags |= VM_READ | VM_WRITE;
            perm |= PTE_R | PTE_W | PTE_D;
        }
        if (ph.p_flags & ELF_PF_X) {
            flags |= VM_EXEC;
            perm |= PTE_X;
        }
        if ((ret = mm_map(mm, ph.p_va, ph.p_memsz, flags, NULL)) != 0) {
            goto bad_load;
        }
        uintptr_t end = ROUNDUP(ph.p_va + ph.p_memsz, PGSIZE);
        uintptr_t file_end = ph.p_va + ph.p_filesz;
        for (uintptr_t la = ROUNDDOWN(ph.p_va, PGSIZE); la < end; la += PGSIZE) {
            struct Page *page = pgdir_alloc_page(mm->pgdir, la, perm);
            if (page == NULL) {
                ret = -E_NO_MEM;
                goto bad_load;
            }
            void *kva = page2kva(page);
            memset(kva, 0, PGSIZE);
            uintptr_t copy_start = (la > ph.p_va) ? la : ph.p_va;
            uintptr_t copy_end = (la + PGSIZE < file_end) ? la + PGSIZE : file_end;
            if (copy_start < copy_end) {
                memcpy((char *)kva + copy_start - la,
                       binary + ph.p_offset + copy_start - ph.p_va,
                       copy_end - copy_start);
            }
        }
    }

    uintptr_t stack_base = USTACKTOP - USTACKSIZE;
    if ((ret = mm_map(mm, stack_base, USTACKSIZE,
                      VM_READ | VM_WRITE | VM_STACK, NULL)) != 0) {
        goto bad_load;
    }
    // 当前没有普通匿名缺页分配路径；保护页以外的栈必须全部预分配。
    for (uintptr_t la = stack_base + PGSIZE; la < USTACKTOP; la += PGSIZE) {
        struct Page *page = pgdir_alloc_page(mm->pgdir, la,
                            PTE_U | PTE_R | PTE_W | PTE_A | PTE_D);
        if (page == NULL) {
            ret = -E_NO_MEM;
            goto bad_load;
        }
        memset(page2kva(page), 0, PGSIZE);
    }

    struct trapframe new_tf;
    memset(&new_tf, 0, sizeof(new_tf));
    new_tf.epc = elf.e_entry;
    new_tf.gpr.sp = USTACKTOP;
    new_tf.status = (read_csr(sstatus) | SSTATUS_SPIE | SSTATUS_SUM) &
                    ~(SSTATUS_SPP | SSTATUS_SIE);
    bool intr_flag;
    local_intr_save(intr_flag);
    mm_count_inc(mm);
    current->mm = mm;
    current->pgdir = PADDR(mm->pgdir);
    *current->tf = new_tf;
    lsatp(current->pgdir);
    flush_tlb();
    asm volatile("fence.i" ::: "memory");
    local_intr_restore(intr_flag);
    return 0;

bad_load:
    exit_mmap(mm);
    put_pgdir(mm);
    mm_destroy(mm);
    return ret;
}

// VMA 检查并不证明叶映射存在；用户输入和 wait 输出都逐页检查。
static bool
exec_mem_check(struct mm_struct *mm, uintptr_t addr, size_t len, bool write)
{
    if (len == 0 || len > (uintptr_t)-1 - addr ||
        !user_mem_check(mm, addr, len, write)) {
        return 0;
    }
    if (mm == NULL) {
        return 1;
    }
    if (mm->pgdir == NULL) {
        return 0;
    }
    uintptr_t end = addr + len;
    for (uintptr_t la = ROUNDDOWN(addr, PGSIZE); la < end; la += PGSIZE) {
        pte_t *ptep = get_pte(mm->pgdir, la, 0);
        if (ptep == NULL || (*ptep & (PTE_V | PTE_U | PTE_R)) !=
                                   (PTE_V | PTE_U | PTE_R)) {
            return 0;
        }
        if (write && !(*ptep & (PTE_W | PTE_COW))) {
            return 0;
        }
    }
    return 1;
}

int
do_execve(const char *name, size_t len, unsigned char *binary, size_t size)
{
    if (current == NULL || current->tf == NULL || name == NULL || binary == NULL ||
        len == 0 || size == 0) {
        return -E_INVAL;
    }
    struct mm_struct *oldmm = current->mm;
    char local_name[PROC_NAME_LEN + 1];
    struct Page *image_pages = NULL;
    size_t image_npages = 0;
    unsigned char *image = binary;
    int ret = -E_INVAL;
    memset(local_name, 0, sizeof(local_name));

    lock_mm(oldmm);
    if (!exec_mem_check(oldmm, (uintptr_t)name, len, 0) ||
        !exec_mem_check(oldmm, (uintptr_t)binary, size, 0)) {
        goto bad_input;
    }
    size_t name_len = len < PROC_NAME_LEN ? len : PROC_NAME_LEN;
    memcpy(local_name, name, name_len);
    if (oldmm != NULL) {
        // 不依赖 kmalloc 大块的取整行为；申请并记录足量连续页。
        image_npages = size / PGSIZE + (size % PGSIZE != 0);
        if (image_npages > nr_free_pages() ||
            (image_pages = alloc_pages(image_npages)) == NULL) {
            ret = -E_NO_MEM;
            goto bad_input;
        }
        image = page2kva(image_pages);
        memcpy(image, binary, size);
    }
    ret = validate_icode(image, size);
    unlock_mm(oldmm);
    if (ret != 0) {
        goto out_image;
    }

    // 从此之后不得再解引用旧用户输入，也不得再持有 oldmm 的锁。
    bool intr_flag;
    local_intr_save(intr_flag);
    current->pgdir = boot_pgdir_pa;
    lsatp(boot_pgdir_pa);
    flush_tlb();
    current->mm = NULL;
    local_intr_restore(intr_flag);
    if (oldmm != NULL && mm_count_dec(oldmm) == 0) {
        exit_mmap(oldmm);
        put_pgdir(oldmm);
        mm_destroy(oldmm);
    }

    ret = load_icode(image, size);
    if (image_pages != NULL) {
        free_pages(image_pages, image_npages);
    }
    if (ret != 0) {
        if (oldmm != NULL) {
            return do_exit(ret); // 旧程序已经不存在，不能返回旧用户现场。
        }
        return ret;
    }
    set_proc_name(current, local_name);
    return 0;

bad_input:
    unlock_mm(oldmm);
out_image:
    if (image_pages != NULL) {
        free_pages(image_pages, image_npages);
    }
    return ret;
}

static int
kernel_execve(const char *name, unsigned char *binary, size_t size)
{
    assert(current != NULL && current->mm == NULL);
    assert(current->tf == (struct trapframe *)(current->kstack + KSTACKSIZE) - 1);
    if (name == NULL || !KERN_ACCESS((uintptr_t)name, (uintptr_t)name + 1)) {
        return -E_INVAL;
    }
    size_t maxlen = KERNTOP - (uintptr_t)name;
    if (maxlen > PROC_NAME_LEN) {
        maxlen = PROC_NAME_LEN;
    }
    size_t len = strnlen(name, maxlen);
    int ret = do_execve(name, len, binary, size);
    if (ret != 0) {
        return ret;
    }
    // 预留帧在当前活动调用栈上方；切换前关中断，成功后没有 C 返回路径。
    intr_disable();
    forkrets(current->tf);
    panic("kernel_execve returned after successful load");
}

static int
wait_store_code(int *code_store, int exit_code)
{
    if (code_store == NULL) {
        return 0;
    }
    struct mm_struct *mm = current->mm;
    int ret = -E_INVAL;
    lock_mm(mm);
    if (!exec_mem_check(mm, (uintptr_t)code_store, sizeof(*code_store), 1)) {
        goto out;
    }
    if (mm != NULL) {
        uintptr_t end = (uintptr_t)code_store + sizeof(*code_store);
        for (uintptr_t la = ROUNDDOWN((uintptr_t)code_store, PGSIZE);
             la < end; la += PGSIZE) {
            pte_t *ptep = get_pte(mm->pgdir, la, 0);
            if (!(*ptep & PTE_W)) {
                ret = do_cow_pgfault(mm, la);
                if (ret != 0) {
                    goto out;
                }
            }
        }
    }
    ret = copy_to_user(mm, code_store, &exit_code, sizeof(exit_code)) ? 0 : -E_INVAL;
out:
    unlock_mm(mm);
    return ret;
}

int
do_wait(int pid, int *code_store)
{
    if (pid < 0) {
        return -E_BAD_PROC;
    }
    while (1) {
        bool intr_flag;
        local_intr_save(intr_flag);
        if (current->flags & PF_EXITING) {
            local_intr_restore(intr_flag);
            return do_exit(-E_KILLED);
        }
        struct proc_struct *child = NULL;
        bool has_child = 0;
        if (pid > 0) {
            child = find_proc(pid);
            if (child != NULL && child->parent == current) {
                has_child = 1;
                if (child->state != PROC_ZOMBIE) {
                    child = NULL;
                }
            } else {
                child = NULL;
            }
        } else {
            for (struct proc_struct *p = current->cptr; p != NULL; p = p->optr) {
                has_child = 1;
                if (p->state == PROC_ZOMBIE) {
                    child = p;
                    break;
                }
            }
        }
        if (child != NULL) {
            assert(child != idleproc && child != initproc && child->mm == NULL);
            int exit_code = child->exit_code;
            local_intr_restore(intr_flag);
            // 单核下只有当前父进程能回收该僵尸；COW 分配不占用进程树临界区。
            int ret = wait_store_code(code_store, exit_code);
            if (ret != 0) {
                return ret;
            }
            local_intr_save(intr_flag);
            if (current->flags & PF_EXITING) {
                local_intr_restore(intr_flag);
                return do_exit(-E_KILLED);
            }
            assert(child->parent == current && child->state == PROC_ZOMBIE);
            unhash_proc(child);
            remove_links(child);
            local_intr_restore(intr_flag);
            put_kstack(child);
            kfree(child);
            return 0;
        }
        if (!has_child) {
            local_intr_restore(intr_flag);
            return -E_BAD_PROC;
        }
        current->state = PROC_SLEEPING;
        current->wait_state = WT_CHILD;
        // 扫描、设置睡眠到交给调度器之间不重新开中断，避免丢失唤醒。
        schedule();
        local_intr_restore(intr_flag);
    }
}

static int
user_main(void *arg)
{
    (void)arg;
#ifdef TEST
    int ret = KERNEL_EXECVE2(TEST, TESTSTART, TESTSIZE);
#else
    int ret = KERNEL_EXECVE(sleep);
#endif
    if (ret == 0) {
        panic("user_main resumed after successful exec");
    }
    return ret;
}




void lab6_set_priority(uint32_t priority)
{
    cprintf("set priority to %d\n", priority);
    if (priority == 0)
        current->lab6_priority = 1;
    else
        current->lab6_priority = priority;
}

// do_sleep - set current process state to sleep and add timer with "time"
//          - then call scheduler. if process run again, delete timer first.
int do_sleep(unsigned int time)
{
    if (time == 0)
    {
        return 0;
    }
    bool intr_flag;
    local_intr_save(intr_flag);
    timer_t __timer, *timer = timer_init(&__timer, current, time);
    current->state = PROC_SLEEPING;
    current->wait_state = WT_TIMER;
    add_timer(timer);
    local_intr_restore(intr_flag);

    schedule();

    del_timer(timer);
    return 0;
}
