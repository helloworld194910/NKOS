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
#include <fs.h>
#include <file.h>
#include <vfs.h>
#include <sysfile.h>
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


// LAB4:填写你在lab4中实现的代码

// LAB5:填写你在lab5中实现的代码

// LAB6:填写你在lab6中实现的代码

//lab8 function1-1 YOUR CODE update alloc_proc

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
        //lab6 function1-1 2412790 update alloc_proc
        proc->rq = NULL;
        list_init(&proc->run_link);
        proc->time_slice = 0;
        skew_heap_init(&proc->lab6_run_pool);
        proc->lab6_stride = 0;
        proc->lab6_priority = 1;
        proc->filesp = NULL;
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

//lab8 function1-2 YOUR CODE update proc_run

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

// copy_files&put_files function used by do_fork in LAB8
// copy the files_struct from current to proc
static int
copy_files(uint32_t clone_flags, struct proc_struct *proc)
{
    struct files_struct *filesp, *old_filesp = current->filesp;
    assert(old_filesp != NULL);

    if (clone_flags & CLONE_FS)
    {
        filesp = old_filesp;
        goto good_files_struct;
    }

    int ret = -E_NO_MEM;
    if ((filesp = files_create()) == NULL)
    {
        goto bad_files_struct;
    }

    if ((ret = dup_files(filesp, old_filesp)) != 0)
    {
        goto bad_dup_cleanup_fs;
    }

good_files_struct:
    files_count_inc(filesp);
    proc->filesp = filesp;
    return 0;

bad_dup_cleanup_fs:
    files_destroy(filesp);
bad_files_struct:
    return ret;
}

// decrease the ref_count of files, and if ref_count==0, then destroy files_struct
static void
put_files(struct proc_struct *proc)
{
    struct files_struct *filesp = proc->filesp;
    if (filesp != NULL)
    {
        if (files_count_dec(filesp) == 0)
        {
            files_destroy(filesp);
        }
    }
}

//lab8 function1-3 YOUR CODE update do_fork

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

    ret = copy_files(clone_flags, proc);
    if (ret != 0)
    {
        goto bad_fork_cleanup_kstack;
    }

    // 复制或共享父进程地址空间。
    ret = copy_mm(clone_flags, proc);
    if (ret != 0)
    {
        goto bad_fork_cleanup_files;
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
bad_fork_cleanup_files:
    put_files(proc);
bad_fork_cleanup_kstack:
    put_kstack(proc);
bad_fork_cleanup_proc:
    kfree(proc);
    goto fork_out;
}

// load_icode_read is used by load_icode in LAB8
static int
load_icode_read(int fd, void *buf, size_t len, off_t offset)
{
    int ret;
    if ((ret = sysfile_seek(fd, offset, LSEEK_SET)) != 0)
    {
        return ret;
    }
    if ((ret = sysfile_read(fd, buf, len)) != len)
    {
        return (ret < 0) ? ret : -1;
    }
    return 0;
}

//lab8 function3 YOUR CODE update load_icode
static int load_icode(int fd, int argc, char **kargv);

static bool exec_mem_check(struct mm_struct *mm, uintptr_t addr, size_t len, bool write);

static void
put_kargv(int argc, char **kargv)
{
    while (argc > 0)
    {
        kfree(kargv[--argc]);
    }
}

static int
copy_kargv(struct mm_struct *mm, int argc, char **kargv, const char **argv)
{
    int i, ret = -E_INVAL;
    if (!exec_mem_check(mm, (uintptr_t)argv, sizeof(const char *) * argc, 0))
    {
        return ret;
    }
    for (i = 0; i < argc; i++)
    {
        char *buffer;
        if ((buffer = kmalloc(EXEC_MAX_ARG_LEN + 1)) == NULL)
        {
            goto failed_nomem;
        }
        if (!copy_string(mm, buffer, argv[i], EXEC_MAX_ARG_LEN + 1))
        {
            kfree(buffer);
            goto failed_cleanup;
        }
        kargv[i] = buffer;
    }
    return 0;

failed_nomem:
    ret = -E_NO_MEM;
failed_cleanup:
    put_kargv(i, kargv);
    return ret;
}



int
do_execve(const char *name, int argc, const char **argv)
{
    static_assert(EXEC_MAX_ARG_LEN >= FS_MAX_FPATH_LEN);
    if (argc < 1 || argc > EXEC_MAX_ARG_NUM)
    {
        return -E_INVAL;
    }

    struct mm_struct *mm = current->mm;
    char local_name[PROC_NAME_LEN + 1];
    char *kargv[EXEC_MAX_ARG_NUM];
    lock_mm(mm);
    if (name == NULL)
    {
        snprintf(local_name, sizeof(local_name), "<null> %d", current->pid);
    }
    else if (!copy_string(mm, local_name, name, sizeof(local_name)))
    {
        unlock_mm(mm);
        return -E_INVAL;
    }
    int ret = copy_kargv(mm, argc, kargv, argv);
    unlock_mm(mm);
    if (ret != 0)
    {
        return ret;
    }

    // VFS path lookup can modify its input. Keep argv[0] intact for the new program.
    char *path = kmalloc(strlen(kargv[0]) + 1);
    if (path == NULL)
    {
        put_kargv(argc, kargv);
        return -E_NO_MEM;
    }
    strcpy(path, kargv[0]);
    files_closeall(current->filesp);
    int fd = file_open(path, O_RDONLY);
    kfree(path);
    if (fd < 0)
    {
        put_kargv(argc, kargv);
        return do_exit(fd);
    }

    if (mm != NULL)
    {
        bool intr_flag;
        local_intr_save(intr_flag);
        current->pgdir = boot_pgdir_pa;
        lsatp(boot_pgdir_pa);
        flush_tlb();
        current->mm = NULL;
        local_intr_restore(intr_flag);
        if (mm_count_dec(mm) == 0)
        {
            exit_mmap(mm);
            put_pgdir(mm);
            mm_destroy(mm);
        }
    }

    ret = load_icode(fd, argc, kargv);
    file_close(fd);
    put_kargv(argc, kargv);
    if (ret != 0)
    {
        return do_exit(ret);
    }
    set_proc_name(current, local_name);
    return 0;
}

static int
kernel_execve(const char *name, const char **argv)
{
    assert(current->mm == NULL);
    assert(current->tf == (struct trapframe *)(current->kstack + KSTACKSIZE) - 1);
    int argc = 0;
    while (argv[argc] != NULL)
    {
        argc++;
    }
    int ret = do_execve(name, argc, argv);
    if (ret != 0)
    {
        return ret;
    }
    intr_disable();
    forkrets(current->tf);
    panic("kernel_execve returned after successful load");
}

#define __KERNEL_EXECVE(name, path, ...) ({              \
    const char *argv[] = {path, ##__VA_ARGS__, NULL};    \
    cprintf("kernel_execve: pid = %d, name = \"%s\".\n", \
            current->pid, name);                         \
    kernel_execve(name, argv);                           \
})

#define KERNEL_EXECVE(x, ...) __KERNEL_EXECVE(#x, #x, ##__VA_ARGS__)

#define KERNEL_EXECVE2(x, ...) KERNEL_EXECVE(x, ##__VA_ARGS__)

#define __KERNEL_EXECVE3(x, s, ...) KERNEL_EXECVE(x, #s, ##__VA_ARGS__)

#define KERNEL_EXECVE3(x, s, ...) __KERNEL_EXECVE3(x, s, ##__VA_ARGS__)


// FOR LAB6, set the process's priority (bigger value will get more CPU time)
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

    put_files(current);
    current->filesp = NULL;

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
#ifdef TESTSCRIPT
    return KERNEL_EXECVE3(TEST, TESTSCRIPT);
#elif defined(TEST)
    return KERNEL_EXECVE(TEST);
#else
    return KERNEL_EXECVE(sh);
#endif
}

void check_sync(void);

static int
init_main(void *arg)
{
    (void)arg;
    char bootfs[] = "disk0:";
    int ret = vfs_set_bootfs(bootfs);
    if (ret != 0)
    {
        panic("cannot set boot filesystem: %e", ret);
    }

    check_sync();
    cprintf("[lab7] synchronization checks complete\n");

    int pid = kernel_thread(user_main, NULL, 0);
    if (pid <= 0)
    {
        panic("create user_main failed: %e", pid);
    }
    set_proc_name(find_proc(pid), "user_main");

    while (do_wait(0, NULL) == 0)
    {
        schedule();
    }
    fs_cleanup();
    cprintf("all user-mode processes have quit.\n");
    while (1)
    {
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
    if ((idleproc->filesp = files_create()) == NULL)
    {
        panic("cannot allocate idleproc's file table");
    }
    files_count_inc(idleproc->filesp);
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
