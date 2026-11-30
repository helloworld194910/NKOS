# Lab5 提示词汇总

负责人：2412790-杨茜茹（任务一至三）、2413921-程子涵（任务四、任务五）。实验：uCore Lab5 用户进程管理。

以下是按指导书、实际工程和本人实现整理的可复现提示词。任务一至三的依据是前置迁移提交 `6e9bc57` 和杨茜茹的功能提交 `1d3fe34`；任务四、五的依据是基线 `c559c90` 和程子涵的分支 `lab5cheng` 上的提交。复现命令、实测结果及当前构建限制见 [实验报告第五章](report.md#verification)。


| 实验任务 | 负责人 | 完整提示词 |
| --- | --- | --- |
| Lab2–4 前置代码迁移与兼容 | 2412790-杨茜茹 | [迁移全队共用基线](#yang-prerequisites) |
| 模块一：用户态系统调用 | 2412790-杨茜茹 | [接通 Trap 与系统调用 ABI](#yang-syscall) |
| 模块四：退出、让出与终止 | 2412790-杨茜茹 | [实现进程控制与回收衔接](#yang-process-control) |
| 模块二：创建加载第一个用户进程 | 2411824-于蕾 | [六项任务的完整提示词](#yu-module2) |
| 模块三：复制用户进程 | 2413921-程子涵 | [实现 fork 与地址空间复制](#cheng-fork) |
| Challenge：写时复制 | 2413921-程子涵 | [实现写时复制](#cheng-cow) |

<a id="yang-prerequisites"></a>

## 任务一：Lab2–4 前置代码迁移与兼容

[PROMPT]

**任务**　在 Lab5 课程框架 `569be17` 上迁移本组 Lab4 `444c0c2` 已继承的 Lab2–4 实现，给全组提供同一套物理内存、页表、启动、Trap、内核线程和调度基础。复用可用的函数，按 Lab5 的结构和启动约定适配。后续首个用户进程和用户地址空间复制都依赖这套基线。

**操作要求**　必须修改工程中的实际文件。按下表定位已有的 `lab2`、`lab3`、`lab4` 标记和 Lab5 过渡位置。迁移前核对同名函数的签名、数据结构变化及来源提交。保留 Lab5 页表辅助函数、进程树、用户 ELF 构建、评分入口和既有保存现场逻辑。

**输出要求**　列出来源提交、实际落点和 Lab5 适配点。对这 8 个对象执行编译，报告真实结果，并列出仍依赖 Lab5 新模块的入口。

[RELY]

| 当前工程文件 | 已有依赖与约定 |
| --- | --- |
| `code/kern/mm/default_pmm.c`、`code/kern/mm/pmm.h`、`code/kern/mm/memlayout.h` | `struct pmm_manager`、`struct Page`、`free_area_t`、`PageReserved`、`PageProperty`、空闲链表和原 `default_check()` 约定。框架使用 `default_pmm_manager`。 |
| `code/kern/mm/pmm.c`、`code/kern/mm/mmu.h`、`code/libs/riscv.h`、`code/kern/driver/dtb.h` | `get_memory_base()`、`get_memory_size()`、`nbase`、`pages`、`PADDR`、`KADDR`、页引用计数；Sv39 通过 `PDX1`、`PDX0`、`PTX` 逐级定位，非叶用 `ptd_create()`，叶子用 `pte_create()`。 |
| `code/kern/init/entry.S`、`code/tools/kernel.ld` | 物理装载地址 `0x80200000`；内核链接到高地址；`boot_page_table_sv39` 及高半区直接映射供 `page_init()` 使用。 |
| `code/kern/trap/trap.h`、`code/kern/trap/trapentry.S`、`code/kern/driver/clock.h` | `struct trapframe` 的寄存器和 CSR 槽位、已有 `SAVE_ALL`、`forkrets`、`trap()`、`clock_set_next_event()` 和 `ticks`。 |
| `code/kern/process/proc.h`、`code/kern/process/proc.c`、`code/kern/schedule/sched.c` | `struct context`、`struct proc_struct`、`boot_pgdir_pa`、`set_links()`、`hash_proc()`、`wakeup_proc()`、`proc_list`、`local_intr_save/restore`；`set_links()` 已负责进程链及计数。 |

[GUARANTEE]

| 允许修改的文件 | 必须提供或适配的入口 |
| --- | --- |
| `code/kern/mm/default_pmm.c` | `static void best_init(void)`、`static void best_init_memmap(struct Page *base, size_t n)`、`static struct Page *best_alloc_pages(size_t n)`、`static void best_free_pages(struct Page *base, size_t n)`、`static size_t best_nr_free_pages(void)`、内部 `best_insert_free_block(struct Page *base, size_t n)`，注册 `const struct pmm_manager default_pmm_manager`。 |
| `code/kern/mm/pmm.c` | `static void page_init(void)`、`pte_t *get_pte(pde_t *pgdir, uintptr_t la, bool create)`、`int page_insert(pde_t *pgdir, struct Page *page, uintptr_t la, uint32_t perm)`、`void page_remove(pde_t *pgdir, uintptr_t la)`；按实际非叶权限和启动大页适配 `check_pgdir()`、`check_boot_pgdir()`。 |
| `code/kern/init/entry.S` | 适配 `kern_entry` 和 `boot_page_table_sv39`，接好临时恒等映射、分页开启及高地址跳转。 |
| `code/kern/trap/trap.c` | `void interrupt_handler(struct trapframe *tf)`、`void exception_handler(struct trapframe *tf)` 的 Lab3 基础，内部指令长度辅助函数。 |
| `code/kern/trap/trapentry.S` | `__alltraps`、`__trapret` 和 `RESTORE_ALL` 的 Lab3 恢复主体，匹配已有 Trap 布局。 |
| `code/kern/process/proc.c` | `alloc_proc()`、`kernel_thread()`、`copy_mm()`、`copy_thread()`、`init_main()`、`proc_init()`、`proc_run()`、`cpu_idle()`、`do_fork()` 的旧内核线程路径。 |
| `code/kern/process/switch.S`、`code/kern/schedule/sched.c` | `void switch_to(struct context *from, struct context *to)` 和 `void schedule(void)`。 |

只在上表范围迁入所需实现。`check_pgdir()`、`check_boot_pgdir()` 的改动限于准确验证当前 Sv39 表项和启动映射。保留 `default_pmm_manager` 对外名称、原 `default_check()`、Lab5 原构建与评分、`SAVE_ALL`、`forkrets` 和 `wakeup_proc()`。保留课程标记。首次用户进程、U/S 双向恢复、`do_wait()` 和用户地址空间复制留给对应 Lab5 模块。

[SPECIFICATION]

### `best_init()`、`best_init_memmap()`、`best_insert_free_block()`、`best_alloc_pages()`、`best_free_pages()`、`best_nr_free_pages()`

**Pre-Condition**　页描述符和标志按当前框架定义；登记区间来自保留页，划拨或释放请求以页数为单位。

**Post-Condition**　空闲链按物理地址递增，块头保存长度和 `PageProperty`，`nr_free` 等于空闲页总数。注册对象调用迁入的函数和原检查函数。

- **Case 1 · 初始化与登记**　`best_init()` 建立空链并归零；`best_init_memmap()` 校验 `n > 0` 和保留标志，清理页状态后登记整个区间。
- **Case 2 · 选择与拆分**　`best_alloc_pages()` 选长度最小且足够的块；相同长度取先遇到的低地址块。摘除旧头，余块就地登记，空闲数只扣实际分配页数。
- **Case 3 · 空闲不足**　找不到合适的连续块时返回 `NULL`，链表和计数保持原状。`n == 0` 由既有断言拒绝。
- **Case 4 · 释放与合并**　`best_free_pages()` 清理页状态，辅助函数按地址插链；前插与尾插均只执行一次，分别检查前后物理邻接块并合并。`best_nr_free_pages()` 返回计数。

**Requirements**　管理器注册名与评分脚本一致，空闲数只随登记、分配和释放变化。拆分余块与合并后链表中每块只保留一个有效块头。

### `page_init()` 与启动入口

**Pre-Condition**　DTB 已提供 RAM 范围；启动页表可覆盖高地址内核及即将管理的物理内存。

**Post-Condition**　高地址入口可继续取指；`pages`、`npage`、`va_pa_offset` 与物理布局一致，空闲范围在页描述符数组之后。

- **Case 1 · 启动切换**　写入 `satp` 后先借临时恒等映射保持取指，再跳到高地址，从根表删除临时项并执行 `sfence.vma`。
- **Case 2 · DTB 和描述符**　验证 RAM 起点、长度、加法溢出与内核覆盖范围。裁剪并按页对齐可管理末端。初始化 `npage - nbase` 个描述符为保留页，只将描述符数组末端向上对齐后的完整空闲页登记给 PMM。
- **Case 3 · 参数无效或资源不足**　无效 DTB、描述符放不下等条件给出明确诊断；有效内存范围内没有剩余完整空闲页时跳过空闲区登记。

**Requirements**　管理上界、描述符区间和启动映射要彼此一致。保留原启动入口及 DTB 参数传递。

### `get_pte()`、`page_insert()`、`page_remove()` 与页表检查

**Pre-Condition**　传入有效的页表根，`get_pte()` 的用户页映射路径按 4 KiB 页表层次访问。

**Post-Condition**　叶项映射、引用计数和 TLB 一致；失败时仅回滚本次新建的页表资源。

- **Case 1 · 查询与创建**　`create=0` 遇到缺表返回 `NULL`；`create=1` 分配并清零所需中间页表，两个非叶项用 `ptd_create()` 创建。
- **Case 2 · 插入或替换**　先增加新页引用；同页重插抵消多加的引用并更新权限。替换旧页时撤销旧映射，提交新叶项后同步 TLB。
- **Case 3 · 分配失败**　返回 `-E_NO_MEM`。本次新建第一张表、第二张表分配失败时恢复原根项并释放新表；已有表仍归原地址空间。
- **Case 4 · 删除**　缺表、空叶项和重复删除直接返回。有效项先清除和同步 TLB，再减少页引用，归零才释放物理页。空的中间表由地址空间清理路径管理。
- **Case 5 · 自检**　`check_pgdir()` 核对用户权限在叶项，两级非叶均为有效表指针；`check_boot_pgdir()` 按根级 1 GiB 叶项核对内核直接映射的地址关系。

**Requirements**　保留自检对映射替换、引用和回收的检查。检查启动大页时直接使用对应根叶项。

### `interrupt_handler()`、`exception_handler()`、`__alltraps`、`__trapret` 与 `RESTORE_ALL`

**Pre-Condition**　Lab5 已有 `SAVE_ALL` 及 `trapframe` 排布可用；此任务验证旧内核线程需求。

**Post-Condition**　内核 Trap 能把帧交给 C 并按原布局恢复，Lab3 的内核时钟与异常处理作为 Lab5 拓展的起点。

- **Case 1 · 时钟/软件中断**　时钟重装并计数，软件中断清对应挂起位。中断保留原 `epc`，Lab5 不沿用固定次数关机策略。
- **Case 2 · 内核同步异常**　断点、非法指令根据编码确定 2 或 4 字节后推进 `epc`，无法判定长度时保留诊断。用户异常留给模块一接入。
- **Case 3 · 调用与恢复**　`__alltraps` 传入帧指针并调用 `trap()`，然后经 `__trapret` 恢复 `sstatus`、`sepc`、通用寄存器及栈指针，执行 `sret`。

**Requirements**　恢复顺序遵循 `SAVE_ALL` 与 `trapframe` 槽位；U/S 双向栈恢复由模块二在基线上完成。

### `alloc_proc()`、`kernel_thread()`、`copy_mm()`、`copy_thread()`、`init_main()`、`proc_init()`、`proc_run()`、`cpu_idle()`、`do_fork()`、`schedule()`、`switch_to()`

**Pre-Condition**　PMM、内核堆和内核页表可用，Lab5 已提供 PID、哈希、亲属链和唤醒接口。

**Post-Condition**　具备 Lab4 内核线程创建和切换的基础，并为后续 Lab5 模块保留原有接口。

- **Case 1 · 启动和现场**　`alloc_proc()` 初始化 PCB、链节点和新加字段。`proc_init()` 建立 idle 及 init 的旧路径。`kernel_thread()` 构造 S 态起始帧；`copy_thread()` 保存帧，设置子线程 `a0=0` 及首次进入 `forkret` 的上下文。`init_main()` 仅提供迁移阶段的内核线程入口。
- **Case 2 · 创建登记**　`do_fork()` 依次分配 PCB、内核栈、准备地址空间及现场，再在临界区分配 PID、挂哈希、调用 `set_links()` 并唤醒。`copy_mm()` 仅处理内核线程，遇到已有用户 `mm` 返回 `-E_INVAL`，交给模块三提供真正复制。
- **Case 3 · 创建失败**　达到进程数限制或资源不足返回相应错误，回收已申请的栈和 PCB，不残留半注册的进程。
- **Case 4 · 切换与空闲**　`cpu_idle()` 按 `need_resched` 调 `schedule()`，后者选就绪进程，无其他候选时选 idle。`proc_run()` 关中断更新 `current`、切 `satp` 并同步 TLB，`switch_to()` 保存和恢复 `ra`、`sp` 与 `s0`–`s11`。

**Requirements**　启动页表根使用物理地址。`set_links()` 已含进程数递增，调用处只登记一次。阶段验收使用 `make -C code` 指定这 8 个对象，后续待 Lab5 模块接齐后验证启动和用户进程。

<a id="yang-syscall"></a>

## 任务二：模块一 · 用户态系统调用

[PROMPT]

**任务**　在 Lab5 用户态 `ecall` 入口接通统一分发，让用户库、Trap 和内核服务使用同一套 RV64 约定。以 `6e9bc57` 的 Lab5 基线为起点，在 `code/kern/trap/trap.c` 的 `lab5 function1` 处更新 `exception_handler()`，在 `code/kern/syscall/syscall.c` 的同一任务标记内实现分发及 9 个 `sys_*` 处理函数。同步修改用户库封装，并接上 `print_pgdir()`。

**操作要求**　必须修改工程中的实际文件。使用当前仓库的编号、函数签名和陷入帧；保留 Lab5 用户态原有公开接口的签名。保留 `lab5` 任务标记，在本人完成的标记内将 `YOUR CODE` 换为 `2412790`。按功能给实现和依赖找到真正的调用点。

**输出要求**　列出实际修改的文件、实现的接口、`ecall` 到返回的寄存器约定和用于验证的命令。列明哪个结果来自宿主测试、对象编译或整机运行。链接缺少队友符号时保留原错误。

[RELY]

| 真实文件 | 当前约定 |
| --- | --- |
| `code/libs/unistd.h` | `SYS_exit=1`、`SYS_fork=2`、`SYS_wait=3`、`SYS_exec=4`、`SYS_yield=10`、`SYS_kill=12`、`SYS_getpid=18`、`SYS_putc=30`、`SYS_pgdir=31`。编号表存在空槽。 |
| `code/kern/trap/trap.h`、`code/kern/trap/trap.c`、`code/libs/riscv.h` | `struct trapframe` 提供 `gpr.a0`–`gpr.a5`、`gpr.sp`、`epc`、`cause` 和 `status`。`trap()` 在分发期间设置 `current->tf`，`trap_in_kernel()` 用 `SSTATUS_SPP` 区分来源。`CAUSE_USER_ECALL` 表示 U 态系统调用。 |
| `code/kern/process/proc.h` | `int do_exit(int error_code)`、`int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf)`、`int do_wait(int pid, int *code_store)`、`int do_execve(const char *name, size_t len, unsigned char *binary, size_t size)`、`int do_yield(void)`、`int do_kill(int pid)`。`current->pid` 与 `current->mm` 属于当前进程。 |
| `code/kern/mm/vmm.h`、`code/kern/mm/vmm.c` | `bool user_mem_check(struct mm_struct *mm, uintptr_t start, size_t len, bool write)` 检查地址区间及 VMA 权限。用户态入口需要有当前用户 `mm`。`mm->mmap_list` 按起始地址组织 VMA，`mm->pgdir` 提供页表根。 |
| `code/kern/mm/pmm.h`、`code/libs/stdio.h` | `get_pte(pgdir, va, 0)` 查询现有 4 KiB 叶项，`void print_pgdir(void)` 是已有声明，`void cputchar(int c)` 输出单字符。 |
| `code/user/libs/syscall.c`、`code/user/libs/syscall.h`、`code/user/libs/ulib.c`、`code/user/libs/ulib.h` | 本包 ABI 在 `a0` 传调用号，`a1`–`a5` 传参数，返回值回到 `a0`。用户库原有 `exit/fork/wait/waitpid/yield/kill/getpid` 等入口继续可用。 |

[GUARANTEE]

- `code/kern/trap/trap.c` 提供 `void exception_handler(struct trapframe *tf)` 的用户分支，内核同步异常继续用迁入的处理逻辑。时钟调度另见任务三。
- `code/kern/syscall/syscall.c` 提供 `void syscall(void)`，以及签名为 `static int sys_名称(uint64_t arg[])` 的 `sys_exit`、`sys_fork`、`sys_wait`、`sys_exec`、`sys_yield`、`sys_kill`、`sys_getpid`、`sys_putc`、`sys_pgdir`。分发表指向这 9 个实现，handler 放在初始化分发表之前。
- `code/user/libs/syscall.c` 用 `static inline int syscall(uintptr_t num, uintptr_t arg0, uintptr_t arg1, uintptr_t arg2, uintptr_t arg3, uintptr_t arg4)` 统一发起 `ecall`，调整已有封装传参。新增 `int sys_exec(const char *name, size_t len, const unsigned char *binary, size_t size)`，在用户头文件中声明；在 `ulib.c/.h` 新增同参数的 `int exec(...)`。
- `code/kern/mm/pmm.c` 实现 `void print_pgdir(void)`，只展示当前用户 VMA 内存在的用户页映射及其读写执行权限。

允许修改以上文件内与本任务直接相关的代码、声明及必要的头文件包含。保留 `unistd.h` 编号、`trapframe` 布局、汇编返回约定、已有用户接口签名和原评分测试。`do_wait()`、`do_execve()`、用户 `do_fork()` 的底层实现由各模块负责。Lab5 用户 `exec` 传入旧地址空间中的名称和 ELF，装载层需要在销毁旧地址空间前准备好这两个输入。

[SPECIFICATION]

### `exception_handler()`

**Pre-Condition**　`tf` 指向当前陷入帧；进程上下文中的 `trap()` 已把它挂到 `current->tf`。

**Post-Condition**　从 U 态发起的 `ecall` 进入分发，返回位置指向下一条指令。同步异常和系统调用按原因码走各自路径。

- **Case 1 · U 态 `ecall`**　先执行 `tf->epc += 4`，再调用 `syscall()`。`fork` 随后复制的子帧也具有已推进的 `epc`。
- **Case 2 · U 态其他同步异常**　基础版打印陷入帧并以 `-E_KILLED` 退出。写时复制联调时由相应模块提供可恢复缺页的处理入口。
- **Case 3 · S 态同步异常**　沿基线处理，内核断点和非法指令仍由编码决定步长。

**Requirements**　`ecall` 为 4 字节；这个固定步长只应用于 `ecall`。异步中断的返回地址保持原位。若 `exec` 成功更换程序，装载层之后写入的新入口由返回流程使用。

### 内核 `syscall()` 与用户库 `syscall()`

**Pre-Condition**　内核分发持有有效陷入帧；用户发起调用时按 RV64 的寄存器宽度封装参数。

**Post-Condition**　合法请求只调用一次目标 handler。其 `int` 结果经带符号转换写回完整宽度的 `a0`，用户库从该寄存器取回结果。

- **Case 1 · 合法调用**　用完整 `uintptr_t` 宽度检查 `a0`，将 `a1`–`a5` 按顺序组成参数数组，再调用表项。
- **Case 2 · 无效调用**　编号越界或表内为空时，`a0` 写回 `-E_INVAL`。高位非零的编号先按完整宽度检查。
- **Case 3 · 用户态封装**　以寄存器约束把编号和参数绑定到 `a0`–`a5`，使用 `a0` 作为读写操作数，未用参数明确填 0。返回从 `a0` 转为 `int`。

**Requirements**　保留 `ecall` 的 `memory` clobber，满足指针实参和负值结果的位宽要求。参数传递采用明确形参与寄存器约束，避免从可变参数列表读取不存在的参数，也避免把 8 字节寄存器值写进 4 字节局部变量。

### 9 个 `sys_*` 处理函数和 `print_pgdir()`

**Pre-Condition**　处理函数接收完整的 5 个机器字。涉及用户地址时，先按访问方向校验区间。

**Post-Condition**　正确转发请求，拒绝无效参数，保持下表约定的结果。

| Case | 条件 | 预期行为 |
| --- | --- | --- |
| 1 · `sys_exit` | `a1` 为退出码 | 以 `int` 类型传给 `do_exit()`。成功退出后进入调度。 |
| 2 · `sys_fork` | 普通 `fork` | 调 `do_fork(0, tf->gpr.sp, tf)`，父进程收到创建结果。子帧返回 0 由创建路径设置，联调用例检查同一 `ecall` 后的两个返回值。 |
| 3 · `sys_wait` | PID 能无损转换为 `int`，输出地址可选 | `NULL` 直接转发；非空时要求有用户 `mm`，检查 `sizeof(int)` 字节的可写性，非法 PID 位宽或地址返回 `-E_INVAL`。真正等待和退出码写回由 `do_wait()` 处理。 |
| 4 · `sys_exec` | 依次传名称、名称长度、ELF 地址和大小 | 使用用户 `mm` 分别检查两个区间的可读性。无 `mm` 或校验失败返回 `-E_INVAL`，有效时按四个参数的原顺序转给 `do_execve()`。 |
| 5 · `sys_yield` | 函数无业务参数 | 调 `do_yield()`，按返回路径落实重调度。 |
| 6 · `sys_kill` | PID 从机器字转成 `int` | 对高位与该 `int` 符号扩展不一致的输入返回 `-E_INVAL`；其余由 `do_kill()` 判断目标。 |
| 7 · `sys_getpid` | 存在当前进程 | 返回 `current->pid`。 |
| 8 · `sys_putc` | `a1` 为字符值 | 取低 8 位，调用 `cputchar()` 后返回 0。 |
| 9 · `sys_pgdir` | 当前用户页表可查询 | `print_pgdir()` 按用户 VMA 遍历，调用 `get_pte(mm->pgdir, va, 0)`，只打印 `PTE_V` 和 `PTE_U` 都有效的页及 `rwx`。无用户 `mm` 或缺页表时直接返回。`sys_pgdir()` 返回 0。 |

**Requirements**　等待读取退出码的最终写回需要由 `do_wait()` 在正确时机处理。`exec` 的区间可读性检查与 ELF 内容解析属于两个阶段。`print_pgdir()` 查询不得分配页表，也不得访问内核大页分支。用 `tools/test_lab5.c` 中的 `test_lab5_syscall()` 检查 `epc` 从 `0x1000` 变为 `0x1004`、`getpid` 及编号 0；再在 QEMU 中用 `hello`、`badarg`、`pgdir`、`forktest` 等现有程序验证完整的用户态调用路径。

<a id="yang-process-control"></a>

## 任务三：模块四 · 退出、让出与终止

[PROMPT]

**任务**　在 `code/kern/process/proc.c` 的 `lab5 function4` 标记中实现 `do_exit()`、`do_yield()`、`do_kill()`。在 `code/kern/trap/trap.c` 的 S 态时钟中断分支设置重调度请求。让退出完成本进程的用户地址空间处置并使父进程可以等待回收，让运行中的进程能主动让出或在合适的返回点响应终止请求。

**操作要求**　必须修改工程中的实际文件。保留 `lab5` 标记，把本人完成处的 `YOUR CODE` 改为 `2412790`。用真实 PCB 和等待标志判断唤醒条件，保证亲属链更改位于关中断临界区。确认整个内核栈和 PCB 的最终回收由 `do_wait()` 完成。

**输出要求**　说明退出时的地址空间和 PCB 资源归属、退出码何时可见、唤醒条件和孤儿转交顺序。测试依赖 `wait`、用户 `fork` 或首次 U 态返回时，说明实测边界和剩余联验项。

[RELY]

| 真实文件 | 当前约定 |
| --- | --- |
| `code/kern/process/proc.h`、`code/kern/process/proc.c` | `current`、`idleproc`、`initproc`、`PROC_SLEEPING`、`PROC_RUNNABLE`、`PROC_ZOMBIE`、`PF_EXITING`、`WT_CHILD`、`WT_INTERRUPTED`、`find_proc(int pid)`、`put_pgdir(struct mm_struct *mm)`。`cptr` 指向最新子进程，`optr` 指向更早的兄弟，`yptr` 指向更新的兄弟。 |
| `code/kern/mm/vmm.h`、`code/kern/mm/vmm.c`、`code/kern/mm/pmm.h`、`code/libs/riscv.h` | `mm_count_dec()` 递减引用；`exit_mmap()` 要求 `mm_count(mm) == 0`；`mm_destroy()` 清理 VMA 和 `mm`；`boot_pgdir_pa`、`lsatp()` 与 `flush_tlb()` 用于切回内核页表。 |
| `code/kern/schedule/sched.c`、`code/kern/sync/sync.h`、`code/kern/trap/trap.c` | `wakeup_proc()` 把睡眠进程变为可运行并清等待状态。`schedule()` 负责切换。`local_intr_save/restore` 保存并恢复先前的中断状态。原 `trap()` 在返回用户态前先查 `PF_EXITING`，再查 `need_resched`。 |

[GUARANTEE]

必须实现 `int do_exit(int error_code)`、`int do_yield(void)`、`int do_kill(int pid)`，并更新 `void interrupt_handler(struct trapframe *tf)` 的 `IRQ_S_TIMER` 分支。允许在本人模块加入必要的内部辅助逻辑。保留 `do_wait()`、`set_links()`、`remove_links()`、`wakeup_proc()`、调度器本体、PCB 定义、汇编和原评分测试。等待者负责摘除进程记录、释放内核栈和 PCB；本任务负责退出状态、用户地址空间与唤醒。

[SPECIFICATION]

### `do_exit(int error_code)`

**Pre-Condition**　`current` 为当前进程。普通进程可能有独立、共享或空的用户 `mm`。

**Post-Condition**　正常退出时进程保存退出码并成为 `PROC_ZOMBIE`，交给调度器。等待者仍可以访问僵尸 PCB 和退出码。

- **Case 1 · 保护进程**　尝试退出 `idleproc` 或 `initproc` 时触发内核保护。
- **Case 2 · 有用户地址空间**　把当前记录和硬件页表切回 `boot_pgdir_pa` 并刷新 TLB，清除 `current->mm`。若引用减到 0，按 `exit_mmap()`、`put_pgdir()`、`mm_destroy()` 的顺序释放；仍有引用时保留共享映射。内核线程的 `mm` 为空，跳过该段。
- **Case 3 · 等待者**　在关中断区域写入 `exit_code`、设置 `PROC_ZOMBIE`。父进程同时满足 `PROC_SLEEPING` 和 `WT_CHILD` 才唤醒。
- **Case 4 · 孤儿托管**　从当前进程的 `cptr` 依次摘出子进程，更新原链头反向指针，再把子进程挂到 `initproc` 的子链头，修正 `parent` 和两个兄弟方向。被托管的是僵尸且 `initproc` 正等待子进程时，唤醒 `initproc`。

**Requirements**　父进程观察到僵尸状态时，必要的用户地址空间处置已在前完成。孤儿转交只改变亲属关系，全局链、哈希和计数由等待回收流程维护。恢复原中断状态后调用 `schedule()`，随后继续运行属于错误。

### `do_yield()`、`interrupt_handler()` 与调度检查

**Pre-Condition**　`do_yield()` 在有效的当前进程上下文中调用。时钟中断可能发生在 `current` 建立之前。

**Post-Condition**　调用 `do_yield()` 返回 0 且 `current->need_resched=1`。计时中断在有当前进程时设置同一请求，保留时钟重装与计数。

- **Case 1 · 主动让出**　只更新请求，再由用户 Trap 返回路径执行调度。用户进程再次获选后可从原调用之后继续执行。
- **Case 2 · 忙循环**　时钟中断先重装并计数，再对有效的 `current` 设置调度标志，让一直运行的 U 态进程也能够让出 CPU。
- **Case 3 · 暂无进程或 S 态中断**　`current == NULL` 时仍可处理时钟，跳过进程旗标。调度沿原检查点进行，异步中断保留 `epc`。

**Requirements**　保留计时输出，时钟处理函数不直接修改 `sepc`。通过 `yield` 与 `spin` 的运行输出分别观察主动让出和时钟促成的调度。

### `do_kill(int pid)`

**Pre-Condition**　从 PID 查进程；查找、判断和修改状态放在同一个关中断区域。

**Post-Condition**　首次合法终止请求返回 0，并置 `PF_EXITING`；实际退出发生在进程处理该标志的检查点。

- **Case 1 · 无效目标**　PID 无效、目标不存在、目标是 idle/init 或已是僵尸时返回 `-E_INVAL`。
- **Case 2 · 重复请求**　目标已有 `PF_EXITING` 时返回 `-E_KILLED`，维持现有状态。
- **Case 3 · 可中断等待**　目标是 `PROC_SLEEPING` 且 `wait_state & WT_INTERRUPTED` 非零时，设置退出标志后调用 `wakeup_proc()`。
- **Case 4 · 运行或不可中断等待**　标记退出请求。由原返回或等待路径处理退出，既有进程状态保持到对应检查点。

**Requirements**　各路径都恢复原中断状态。`kill()` 请求终止，`do_exit()` 和 `do_wait()` 分别完成实际退出与最终回收。等待在唤醒后要复查退出标志，这一段与模块二联验。用课程 `Process Control` 中已有的 `do_yield()`、`do_kill(-1)` 检查配合 `exit`、`yield`、`spin` 及补充用例 `waitkill` 验证；`waitkill` 结果单独记录。

<a id="cheng-fork"></a>

## 任务四：模块三 · 复制用户进程

[PROMPT]

**任务**　在 `code/kern/process/proc.c` 的 `lab5 function3` 标记中实现 `do_fork()` 和 `copy_mm()`，在 `code/kern/mm/vmm.c` 实现 `dup_mmap()`，在 `code/kern/mm/pmm.c` 实现 `copy_range()`。让用户进程经 `fork` 得到一个地址空间独立、返回值不同、并已登记到进程树和调度队列的子进程。本任务先交付逐页深拷贝的可回退基础版，写时复制留给任务五。

**操作要求**　必须修改工程中的实际文件。保留 `lab5` 标记，把本人完成处的 `YOUR CODE` 改为 `2413921:`。`copy_range()` 的 `share` 参数必须保留：`0` 走深拷贝，`1` 留给任务五的共享路径，这样基础版能独立验收，也能一行退回。`copy_mm()` 用 `clone_flags` 区分普通 `fork` 与 `CLONE_VM`。失败路径按逆序回收，不能残留半登记的 PCB 或半复制的地址空间。

**输出要求**　说明三条地址空间路径各自的 `mm` 与 `pgdir` 归属、vma 与页的两级复制顺序、失败回滚的每一级，以及 `mm_count` 在共享和独占两种情形下的配对关系。

[RELY]

| 真实文件 | 当前约定 |
| --- | --- |
| `code/kern/process/proc.c`、`code/kern/process/proc.h` | `alloc_proc()`、`setup_kstack()`、`copy_thread()`、`get_pid()`、`hash_proc()`、`set_links()`、`wakeup_proc()`；`struct proc_struct` 的 `mm`、`pgdir`、`parent` 和 `cptr`/`yptr`/`optr` 亲属链；`current`、`nr_process`、`MAX_PROCESS`、`KSTACKSIZE`。 |
| `code/kern/mm/vmm.c`、`code/kern/mm/vmm.h` | `mm_create()`、`setup_pgdir()`、`vma_create()`、`insert_vma_struct()`、`find_vma()`、`lock_mm()`/`unlock_mm()`、`mm_count_inc()`/`mm_count_dec()`、`exit_mmap()`、`mm_destroy()`；`struct mm_struct` 的 `mmap_list`、`map_count`。 |
| `code/kern/mm/pmm.c`、`code/kern/mm/mmu.h`、`code/libs/riscv.h` | `get_pte()`、`page_insert()`、`alloc_page()`、`free_page()`、`page_ref()`、`page2kva()`、`pte2page()`；`PTE_V/R/W/X/U/A/D`、`PADDR()`、`ROUNDDOWN()`、`PTSIZE`、`USER_ACCESS()`；`boot_pgdir_pa`。 |

[GUARANTEE]

| 允许修改的文件 | 必须提供的入口 |
| --- | --- |
| `code/kern/process/proc.c` | `int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf)`；`static int copy_mm(uint32_t clone_flags, struct proc_struct *proc)`；内部 `static void put_mm(struct proc_struct *proc)`。 |
| `code/kern/mm/vmm.c`、`code/kern/mm/vmm.h` | `int dup_mmap(struct mm_struct *to, struct mm_struct *from)`。 |
| `code/kern/mm/pmm.c` | `int copy_range(pde_t *to, pde_t *from, uintptr_t start, uintptr_t end, bool share)`。 |

必须保留 `setup_kstack()`、`put_kstack()`、`copy_thread()`、`set_links()`、`hash_proc()`、`wakeup_proc()`、`mm_create()`、`setup_pgdir()`、`exit_mmap()`、`mm_destroy()`、`get_pte()`、`page_insert()` 的既有语义与签名。`do_fork()` 的 PID 登记必须与 `set_links()` 处于同一临界区；`set_links()` 会自行递增进程数，调用处不得重复计数。内核线程路径不得改动 `boot_pgdir_pa`。

[SPECIFICATION]

### `do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf)`

**Pre-Condition**　`current` 是发起 `fork` 的进程；`tf` 是本次系统调用的陷入帧，内核线程路径为构造帧。

**Post-Condition**　成功返回子进程 pid；子进程处于 `PROC_RUNNABLE`，已挂入 `proc_list` 与 pid 哈希表，其 `tf` 中 `a0` 为 0，`mm`/`pgdir` 由 `copy_mm()` 决定。

- **Case 1 · 进程数已满**　`nr_process >= MAX_PROCESS` 时直接返回 `-E_NO_FREE_PROC`，不分配任何资源。
- **Case 2 · PCB 或内核栈分配失败**　`alloc_proc()` 失败返回 `-E_NO_MEM`；`setup_kstack()` 失败回收 PCB。两者都不留下已登记的进程。
- **Case 3 · 地址空间准备失败**　`copy_mm()` 返回负值后回收内核栈与 PCB。此时还没有 PID，不需要回滚进程树。
- **Case 4 · 登记阶段失败**　地址空间已复制但临界区内发现进程数已满，走 `put_mm()` 按 `mm_count` 决定释放还是只减引用，再回收内核栈和 PCB。

**Requirements**　`proc->parent` 在 `copy_mm()` 之前设置，`copy_thread()` 在地址空间准备好之后调用。子进程 `a0=0` 由 `copy_thread()` 负责，`do_fork()` 不得覆盖。PID 分配、`hash_proc()`、`set_links()`、`wakeup_proc()` 必须在同一个 `local_intr_save`/`local_intr_restore` 区间内完成。

### `copy_mm(uint32_t clone_flags, struct proc_struct *proc)`

**Pre-Condition**　`proc` 的内核栈已就绪，`mm`/`pgdir` 尚未确定。

**Post-Condition**　`proc->mm` 与 `proc->pgdir` 指向子进程要使用的地址空间：内核线程为空 `mm` 加 `boot_pgdir_pa`；`CLONE_VM` 为父进程 `mm` 且引用加一；普通 `fork` 为独占的新 `mm`，引用计数为 1。

- **Case 1 · 内核线程**　`current->mm == NULL`，`proc->mm = NULL`、`proc->pgdir = boot_pgdir_pa` 后返回 0。
- **Case 2 · `CLONE_VM`**　`mm_count_inc(oldmm)`，`proc->mm = oldmm`，`proc->pgdir = PADDR(oldmm->pgdir)`。退出时由 `mm_count` 决定谁真正释放。
- **Case 3 · 普通 `fork`**　`mm_create()` 失败返回 `-E_NO_MEM`；`setup_pgdir()` 失败先 `mm_destroy()`。成功后在 `lock_mm(oldmm)` 保护下 `dup_mmap()`。
- **Case 4 · 复制失败**　`dup_mmap()` 返回非 0 时按 `exit_mmap()` → `put_pgdir()` → `mm_destroy()` 逆序拆除，不把半成品挂到 `proc`。

**Requirements**　新建 `mm` 由子进程独占，初值 1 才能与 `do_exit()` 的 `mm_count_dec()` 配对。`proc->pgdir` 一律存物理地址（`PADDR()`），因为 `proc_run()` 直接写 `satp`。`dup_mmap()` 必须在 `lock_mm()` 保护下执行，父进程的 vma 链和页表在此期间不能变。

### `dup_mmap(struct mm_struct *to, struct mm_struct *from)`

**Pre-Condition**　`to` 已 `setup_pgdir()` 且 `mmap_list` 为空；`from` 是父进程的 `mm`，调用方已持锁。

**Post-Condition**　`to` 的 vma 链按地址升序与 `from` 一一对应，每个区间的页映射都已按 `share` 语义建立。

- **Case 1 · vma 复制**　按 `from->mmap_list` 顺序取 vma，`vma_create()` 后用 `insert_vma_struct()` 挂入 `to`。分配失败返回 `-E_NO_MEM`，已挂的 vma 由调用方的 `exit_mmap()` 统一回收。
- **Case 2 · 页复制**　对每个区间调一次 `copy_range(to->pgdir, from->pgdir, vma->vm_start, vma->vm_end, share)`，一次遍历完成整段，而不是逐页再进一次外层循环。
- **Case 3 · 空区间**　`vma->vm_start == vma->vm_end` 时 `copy_range()` 的循环不产生改动，vma 本身仍被复制。

**Requirements**　复制顺序必须是先 vma 后页，否则子进程会出现"页已建立但没有 vma"的中间态。`share` 由调用点给定，`dup_mmap()` 自身不判断要不要 COW。

### `copy_range(pde_t *to, pde_t *from, uintptr_t start, uintptr_t end, bool share)`

**Pre-Condition**　`start`、`end` 按页对齐且在用户地址空间内；`from` 是源页表根，`to` 是已建好内核高半区映射的目标页表根。

**Post-Condition**　`[start, end)` 内源页表有效的叶项在 `to` 中都有对应映射；`share=0` 时目标持有独立物理页，`share=1` 时父子指向同一页。

- **Case 1 · 缺二级页表**　`get_pte(from, start, 0)` 返回 `NULL` 表示这 4 MiB 全无映射，`start` 跳到下一个 `PTSIZE` 边界。
- **Case 2 · 叶项无效**　`*ptep` 无 `PTE_V` 时交给 `start += PGSIZE` 继续，不建映射。
- **Case 3 · 深拷贝（`share=0`）**　`perm` 从源页表项截出 `U/R/W/X/A/D`，`alloc_page()` 后 `memcpy()`，再 `page_insert(to, npage, start, perm)`。`page_insert()` 失败时 `free_page(npage)` 回滚本页。
- **Case 4 · 共享（`share=1`）**　原本可写的页需要父子同时降权，见任务五。
- **Case 5 · 分配失败**　返回 `-E_NO_MEM`，已建立的页由调用方的 `exit_mmap()` 回收。

**Requirements**　权限位只取硬件可见的 `U/R/W/X/A/D`，页表项里的软件位（如 COW 标记）不随页复制。目标映射一律走 `page_insert()`，由它维护引用计数和 TLB，不得直接写页表项。用 `make -C code` 编译 `proc.o`、`vmm.o`、`pmm.o` 三个对象；`forktest`、`forktree` 的整机验证依赖模块二合入。

<a id="cheng-cow"></a>

## 任务五：Challenge · 写时复制

[PROMPT]

**任务**　在任务四的基础上把 `fork` 改成写时复制。新增 `do_cow_pgfault()` 处理写缺页，在 `code/kern/trap/trap.c` 的 `exception_handler()` 中接入用户态和内核态的写缺页分支，并把 `copy_range()` 的共享路径接上：父子共享同一物理页、同时降为只读并打 COW 标记。

**操作要求**　必须修改工程中的实际文件。新增的 `PTE_COW` 只能占用 RSW 位，不得动硬件位。降权必须父子两侧都做。`do_cow_pgfault()` 只在能确认是 COW 页时返回 0，其余情况返回负值让原异常路径继续，不能把越权写当成可恢复缺页吞掉。改页表后必须同步 TLB。保留 `page_insert()`、`page_remove()`、`exit_mmap()` 的既有语义，回收路径不为 COW 特判。

**输出要求**　给出 COW 标记的选位理由、引用计数不变量、`ref==1` 与 `ref>1` 两种分支的处理、权限与 TLB 的一致性做法、状态转换表，以及与 Dirty COW 的关系和写保护的适用边界。

[RELY]

| 真实文件 | 当前约定 |
| --- | --- |
| `code/kern/mm/mmu.h`、`code/kern/mm/pmm.c` | `PTE_V/R/W/X/U/G/A/D` 与 `PTE_SOFT`（RSW 位 9:8 保留给软件）；`page_insert()`、`page_remove()`、`page_ref()`、`pte2page()`、`tlb_invalidate()`。 |
| `code/kern/mm/vmm.c`、`code/kern/mm/vmm.h` | `find_vma()`、`struct vma_struct` 的 `vm_flags`、`VM_WRITE`、`mm->pgdir`；`exit_mmap()` 按 vma 逐页 `page_remove()`，不区分子进程是否共享。 |
| `code/kern/trap/trap.c`、`code/kern/trap/trap.h` | `struct trapframe` 的 `cause`、`tval`、`epc`；`CAUSE_STORE_PAGE_FAULT`、`CAUSE_USER_ECALL`；`trap_in_kernel()`；原有"用户非 `ecall` 异常打印现场并 `do_exit(-E_KILLED)`"策略。 |

[GUARANTEE]

| 允许修改的文件 | 必须提供或适配的入口 |
| --- | --- |
| `code/kern/mm/mmu.h` | `#define PTE_COW`，取值落在 RSW 位。 |
| `code/kern/mm/vmm.c`、`code/kern/mm/vmm.h` | `int do_cow_pgfault(struct mm_struct *mm, uintptr_t addr)`；COW 复制计数。 |
| `code/kern/mm/pmm.c` | `copy_range()` 的 `share=1` 路径：父子同时降权。 |
| `code/kern/trap/trap.c` | `exception_handler()` 的写缺页分支，用户态放在结束进程之前，内核态放在原诊断路径之前。 |
| `code/user/cowtest.c`（新增） | 写隔离、继承可见性、跨页写入的验收程序。 |

保留 `page_insert()`、`page_remove()`、`exit_mmap()` 的既有语义：共享页的引用由 `page_insert()`/`page_remove()` 维护，`exit_mmap()` 逐页 `page_remove()` 即可，不需要为 COW 改写回收路径。保留用户态"非可恢复异常一律退出"的策略，只有 `do_cow_pgfault()` 明确返回 0 才继续执行。

[SPECIFICATION]

### `PTE_COW`

**Pre-Condition**　Sv39 页表项的 bit 8–9 是 RSW，硬件不解释。

**Post-Condition**　`PTE_COW` 取 bit 8（`0x100`），与 `PTE_SOFT`（`0x300`）掩码一致，不与 `V/R/W/X/U/G/A/D` 冲突；`copy_range()` 复制权限位时不含该位。

- **Case 1 · 与硬件位共存**　降权时 `perm = (perm & ~(PTE_W | PTE_D)) | PTE_COW`，只清写位和脏位。
- **Case 2 · 与 `page_insert()` 交互**　`page_insert()` 用 `pte_create(page2ppn(page), perm)` 重建表项，`perm` 中带上 `PTE_COW` 才能保留标记。

**Requirements**　不得占用 bit 0–7 和 bit 10 以上（PPN）。

### `copy_range()` 的共享路径

**Pre-Condition**　`share=1`，源叶项有效。

**Post-Condition**　原本可写的页在父子两侧都变成"只读 + COW"，`page_ref` 为 2；原本只读的页保持原权限，父子共读且不打 COW 标记。

- **Case 1 · 可写页降权**　先 `page_insert(from, page, start, perm)` 把父进程改只读，再 `page_insert(to, page, start, perm)` 建立子进程映射，第二次插入把引用加到 2。
- **Case 2 · 只读页共读**　`perm` 无 `PTE_W` 时不降权、不打 COW，两侧直接共享；写这种页仍按越权处理。
- **Case 3 · 降权中途失败**　父页留在"只读 COW 且引用为 1"，下一次写缺页在 `do_cow_pgfault()` 中走 `ref==1` 分支就地恢复写权限，失败可自愈。

**Requirements**　降权必须在父子两侧都做。只降一侧会让另一方直接写入共享页，写隔离失效。

### `do_cow_pgfault(struct mm_struct *mm, uintptr_t addr)`

**Pre-Condition**　`mm` 非空，`addr` 是触发写缺页的用户虚拟地址。

**Post-Condition**　返回 0 表示缺页已处理，触发指令可以重新执行；返回负值表示不是可处理的 COW 缺页，由调用方维持原策略。

- **Case 1 · 地址或 vma 不合法**　`mm`/`pgdir` 为空、`addr` 不在 `USER_ACCESS` 内、`find_vma()` 为空，或 vma 无 `VM_WRITE`，返回 `-E_INVAL`。只读区收到写请求是越权，不能顺手给一份可写副本。
- **Case 2 · 页不是 COW 页**　`get_pte(..., 0)` 为空、叶项无 `PTE_V`、无 `PTE_COW`，或已带 `PTE_W`，返回 `-E_INVAL`。已经可写还缺页说明另有原因，不能在这里吞掉。
- **Case 3 · 独占（`page_ref == 1`）**　共享对象已不存在，原地恢复 `PTE_W` 并补 `PTE_R`，清 `PTE_COW` 与 `PTE_D`，`tlb_invalidate()` 后返回 0，不分配新页。
- **Case 4 · 共享（`page_ref > 1`）**　`alloc_page()` 失败返回 `-E_NO_MEM`；成功则 `memcpy()` 整页内容，`perm = (原项 & (PTE_U | PTE_X)) | PTE_R | PTE_W`，`page_insert()` 替换映射。`page_insert()` 摘掉旧映射时把共享页引用减 1，新页引用为 1。
- **Case 5 · 引用计数异常**　`page_ref <= 0` 返回 `-E_INVAL`。

**Requirements**　每次改页表项都要 `tlb_invalidate()`，或依赖 `page_insert()` 内部的 `sfence.vma`，否则旧的可写映射可能还在 TLB 里。`do_cow_pgfault()` 只处理写缺页，取指缺页和读缺页不走这里。

### `exception_handler()` 的接入位置

**Pre-Condition**　`tf->cause` 已确定，`trap_in_kernel(tf)` 区分陷入来源。

**Post-Condition**　可恢复的 COW 写缺页被处理并在 `sret` 后重执行；其余用户异常维持"打印现场 + `do_exit(-E_KILLED)`"。

- **Case 1 · 用户态 `ecall`**　先 `tf->epc += 4` 再 `syscall()`。`fork` 会复制这个帧，子进程必须从 `ecall` 之后继续。
- **Case 2 · 用户态写缺页**　`CAUSE_STORE_PAGE_FAULT` 且 `do_cow_pgfault(current->mm, tf->tval) == 0` 时直接返回，不推进 `epc`。位置必须在"用户异常一律退出"之前。
- **Case 3 · 内核态写缺页**　`copy_to_user()` 写 COW 页会在 S 态触发同样的缺页，`current->mm` 非空时同样交给 `do_cow_pgfault()`。其余内核缺页保持原诊断路径，不掩盖真实错误。
- **Case 4 · 非 COW 缺页**　`do_cow_pgfault()` 返回负值，走原分支。

**Requirements**　用户态分支的判定顺序不能颠倒；内核态分支必须先确认 `current->mm != NULL`，内核线程没有用户地址空间。

### `user/cowtest.c`

**Pre-Condition**　内核已支持普通 `fork` 与 `waitpid`。

**Post-Condition**　子进程读到父进程 `fork` 前的数据、写入后能读回、父进程数据不变；输出 `cowtest pass.`。

- **Case 1 · 继承可见性**　`fork` 前写 `shared_value = 1111` 并填满 3 页模式 buffer，子进程校验值与模式。
- **Case 2 · 写私有化**　子进程写 `shared_value = 2222` 并 `memset` 整个 buffer，逐字节读回 `0x5a`。
- **Case 3 · 写隔离**　父进程 `waitpid` 后校验 `shared_value == 1111` 且模式未被改。

**Requirements**　用 `make run-nox-cowtest` 运行。依赖模块二提供 `load_icode()`、U 态返回和 `do_wait()`，模块二合入前无法整机执行。

<a id="yu-module2"></a>

## 模块二：创建加载第一个用户进程的六项提示词

**负责人：** 2411824-于蕾

下面保留我在实现模块二时使用的六项提示词，顺序与实验报告中的实现过程一致。“任务一已完成、其余任务尚未补齐”等描述对应当时的初始基线。后续联调增加了分配器真实统计并修正页表、COW 和 RISC-V 用例，最终代码及验证结果见 [模块二及整合验证](report.md#yu-verification) 和 [问题与修复记录](fix-record.md)。

| 顺序 | 目标文件 | 必须实现或核对的对象 |
| --- | --- | --- |
| 任务一 | `code/kern/process/proc.c` | `alloc_proc()`、`kernel_thread()`、`copy_thread()` |
| 任务二 | `code/kern/trap/trapentry.S` | `RESTORE_ALL` 的 U/S 双向恢复 |
| 任务三 | `code/kern/process/proc.c` | `load_icode()`、模块内部新增的 `validate_icode()` |
| 任务四 | `code/kern/process/proc.c` | `do_execve()`、`kernel_execve()` |
| 任务五 | `code/kern/process/proc.c` | `do_wait()` |
| 任务六 | `code/kern/process/proc.c` | `init_main()`、`user_main()` 与启动链连接 |

`copy_thread()` 与 `RESTORE_ALL` 是 B 需要衔接的上下文工作；`validate_icode()` 是本文明确要求新增的文件内部辅助函数，不是框架原有接口。

任务一在当前代码中已经完成，执行时核对并保留正确实现即可。其余任务的函数在当前基线中尚未补齐。每个任务完成后应保留前面任务的正确实现；依赖后续任务尚未具备时，不得通过空实现、固定返回值或绕过调用来伪造完整运行。

保留现有 `lab4`、`lab5 function2` 标记，不得修改其他成员的学号和注释。不新增跨文件接口，不引入新的调度、内存管理或进程登记机制。仅将本任务对应的 `function2` 标记后的 `YOUR CODE` 替换为学号 `2411824`；不要提前替换其他任务尚未实现位置的标记。


### 任务一：PCB 初始化与首次运行上下文

[PROMPT]:

**任务**：完善 `code/kern/process/proc.c` 中模块二的 PCB 初始化与首次运行上下文，涉及以下三个函数：

```c
static struct proc_struct *alloc_proc(void);
int kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags);
static void copy_thread(struct proc_struct *proc, uintptr_t esp,
                        struct trapframe *tf);
```

本任务为后续创建第一个用户进程提供进程描述符、内核线程启动帧和子进程首次运行上下文。

实现思路是：`alloc_proc()` 创建尚未登记、尚未就绪的 PCB；`kernel_thread()` 构造一个返回 S 态执行的模板 trapframe，并复用现有 `do_fork()`；`copy_thread()` 把模板现场复制到子进程自己的内核栈，设置子进程返回值和首次调度入口。新进程首次获得 CPU 后，应沿现有的 `forkret → forkrets → __trapret → sret` 路径恢复现场。

**操作要求**：

你必须在项目中修改实际文件，而不是仅展示代码。当前三个函数已有 Lab4 迁移实现，应逐项核对并补齐 Lab5 约定，已经正确的逻辑应保留，不要重复定义函数。

允许修改的范围仅限：

- `code/kern/process/proc.c` 中上述三个函数的函数体；
- 与上述函数直接相关、需要更新的注释。

禁止修改：

- `do_fork()`、`copy_mm()`、`put_mm()` 等 C 负责的实现；
- `do_exit()`、`do_yield()`、`do_kill()` 等 A 负责的实现；
- `proc_init()`、`init_main()`、`proc_run()`、进程登记和亲属链辅助函数；
- `proc.h`、`trap.h` 中已有的结构体布局和接口；
- `entry.S`、`switch.S`、`trapentry.S`；
- 测试代码、构建脚本及其他文件。

保留现有 `lab4`、`lab5 function2` 标记，不得修改其他成员的学号和注释。不新增跨文件接口，不引入新的调度、内存管理或进程登记机制。仅将本任务三个函数对应的 `function2` 标记后的 `YOUR CODE` 替换为学号 `2411824`；不要提前替换其他任务尚未实现位置的标记。

**输出要求**：

直接在真实文件中完成必要修改，提交完整可用的函数实现。最后仅简要说明修改了哪些函数；不生成报告、截图、实验问答或提交记录。

以下 `[RELY]` 均依据当前工程。若执行时工程发生变化，应先核对真实定义，不得照搬其他版本 ucore 的字段和接口。

[RELY]

**1. PCB 定义**

`code/kern/process/proc.h` 当前定义为：

```c
struct context {
    uintptr_t ra;
    uintptr_t sp;
    uintptr_t s0;
    uintptr_t s1;
    uintptr_t s2;
    uintptr_t s3;
    uintptr_t s4;
    uintptr_t s5;
    uintptr_t s6;
    uintptr_t s7;
    uintptr_t s8;
    uintptr_t s9;
    uintptr_t s10;
    uintptr_t s11;
};

struct proc_struct {
    enum proc_state state;
    int pid;
    int runs;
    uintptr_t kstack;
    volatile bool need_resched;
    struct proc_struct *parent;
    struct mm_struct *mm;
    struct context context;
    struct trapframe *tf;
    uintptr_t pgdir;
    uint32_t flags;
    char name[PROC_NAME_LEN + 1];
    list_entry_t list_link;
    list_entry_t hash_link;
    int exit_code;
    uint32_t wait_state;
    struct proc_struct *cptr, *yptr, *optr;
};
```

其中：

- `PROC_UNINIT` 表示已分配但尚未就绪；
- `PROC_NAME_LEN` 为 `15`；
- `pgdir` 保存页表根的**物理地址**；
- `cptr` 指向最新的子进程，`optr` 指向更老的兄弟，`yptr` 指向更新的兄弟；
- 当前结构体没有 `cr3`、`need_sched` 等其他版本中的字段。

**2. trapframe 定义**

`code/kern/trap/trap.h` 提供：

```c
struct trapframe {
    struct pushregs gpr;
    uintptr_t status;
    uintptr_t epc;
    uintptr_t tval;
    uintptr_t cause;
};
```

`pushregs` 按 RISC-V 的 `x0` 至 `x31` 顺序保存全部通用寄存器，其中包括：

```c
uintptr_t sp;
uintptr_t s0;
uintptr_t s1;
uintptr_t a0;
```

上述四项仅列出本任务涉及的字段，不是完整结构体定义，也不表示它们在结构体中相邻。完整布局以真实头文件为准。

当前 RV64 工程的 trapframe 占 `36 * REGBYTES`，必须沿用现有布局。

**3. 内存与基础接口**

```c
// code/kern/mm/kmalloc.h
void *kmalloc(size_t n);
void kfree(void *objp);

// code/kern/mm/pmm.h
extern uintptr_t boot_pgdir_pa;
extern pde_t *boot_pgdir_va;

// code/kern/process/proc.h
int do_fork(uint32_t clone_flags, uintptr_t stack,
            struct trapframe *tf);
```

此外已有：

- `memset()`：声明位于 `code/libs/string.h`；
- `list_init()`：位于 `code/libs/list.h`；
- `KSTACKSIZE`：定义于 `code/kern/mm/memlayout.h`，等于 `KSTACKPAGE * PGSIZE`；
- `CLONE_VM`：定义于 `code/libs/unistd.h`，表示共享地址空间；
- `read_csr(sstatus)`、`SSTATUS_SPP`、`SSTATUS_SPIE`、`SSTATUS_SIE`：由 `code/libs/riscv.h` 提供。

注意，`boot_pgdir_va` 是内核虚拟地址，不能直接赋给要求物理地址的 `proc->pgdir`。

**4. 已有创建与首次运行链路**

当前 `do_fork()` 已负责：

1. 调用 `alloc_proc()`；
2. 设置父进程；
3. 分配内核栈；
4. 调用 `copy_mm()`；
5. 调用 `copy_thread()`；
6. 分配 PID、登记进程、建立亲属链并唤醒；
7. 创建失败时回收已分配资源。

上述工作不得在本任务的三个函数中重复执行。

`proc.c` 已有：

```c
static void forkret(void) {
    forkrets(current->tf);
}
```

`code/kern/trap/trapentry.S` 已有 `forkrets`，其行为是将 `sp` 设置为传入的 trapframe 地址，再跳转到 `__trapret`。

`code/kern/process/entry.S` 中的 `kernel_thread_entry` 使用：

- `s0` 保存线程函数地址；
- `s1` 保存线程参数；
- 将 `s1` 移入 `a0` 后调用 `s0`；
- 线程函数返回后调用 `do_exit()`，返回值作为退出码。

当前 `RESTORE_ALL` 尚待后续任务补齐 U/S 双向恢复。本任务只准备与该恢复路径一致的上下文，不修改汇编入口。

[GUARANTEE]

必须核对并完善的全部接口为：

```c
static struct proc_struct *alloc_proc(void);

int kernel_thread(int (*fn)(void *), void *arg,
                  uint32_t clone_flags);

static void copy_thread(struct proc_struct *proc, uintptr_t esp,
                        struct trapframe *tf);
```

必须维持以下系统约束：

- PCB 初始化、资源分配、进程登记各自遵守现有职责，不能重复执行；
- 未完成创建的进程不能被提前标记为 `PROC_RUNNABLE`；
- 每个子进程使用自己的内核栈和 trapframe；
- trapframe 与 `context` 是不同层次的现场，二者都必须设置正确；
- `copy_thread()` 同时服务于内核线程创建和用户进程 fork，不能将所有子进程强制设置为 S 态；
- 不推进 `tf->epc`；系统调用入口已经负责推进用户 `ecall` 的返回地址；
- 不新增物理页分配、地址空间复制、引用计数调整或 PID 分配；
- 不通过修改 A、C 的函数来绕过本任务的接口约定。

[SPECIFICATION]

#### alloc_proc 函数

**Pre-Condition**：

- 内核堆分配器已初始化；
- `boot_pgdir_pa` 已由内存管理模块建立。

**Post-Condition**：

成功时返回完整初始化、尚未登记的 PCB；失败时返回 `NULL`。

**Case 1：PCB 分配成功**

必须建立以下初值：

| 字段 | 初值 |
| --- | --- |
| `state` | `PROC_UNINIT` |
| `pid` | `-1` |
| `runs` | `0` |
| `kstack` | `0` |
| `need_resched` | `0` |
| `parent` | `NULL` |
| `mm` | `NULL` |
| `context` | 所有字段为 `0` |
| `tf` | `NULL` |
| `pgdir` | `boot_pgdir_pa` |
| `flags` | `0` |
| `name` | 整个数组清零 |
| `list_link` | 独立、空的双向循环链表节点 |
| `hash_link` | 独立、空的双向循环链表节点 |
| `exit_code` | `0` |
| `wait_state` | `0` |
| `cptr`、`yptr`、`optr` | 全部为 `NULL` |

**Case 2：PCB 分配失败**

- `kmalloc()` 返回 `NULL` 时直接返回 `NULL`；
- 不解引用空指针；
- 不改变进程链表、哈希表、亲属链和进程总数。

**Requirements**：

- 使用 `kmalloc(sizeof(struct proc_struct))` 分配 PCB；
- 两个链表节点必须分别调用 `list_init()`，不能只依赖清零；
- 可以整体清零后设置特殊初值，也可以逐字段初始化，但不能遗漏字段；
- 不分配内核栈、用户地址空间或 PID；
- 不调用 `hash_proc()`、`set_links()`、`wakeup_proc()`。

#### kernel_thread 函数

**Pre-Condition**：

- `fn` 为有效的内核线程入口；
- `arg` 是传递给入口函数的参数，可以为 `NULL`；
- 当前进程和现有 `do_fork()` 创建路径已可用。

**Post-Condition**：

通过现有 `do_fork()` 创建线程，并原样返回其结果。

**Case 1：成功创建内核线程**

- 构造并完整清零局部 `struct trapframe`；
- `tf.gpr.s0` 保存 `fn`；
- `tf.gpr.s1` 保存 `arg`；
- `tf.epc` 指向现有 `kernel_thread_entry`；
- `tf.status` 以当前 `sstatus` 为基础，置位 `SSTATUS_SPP`、`SSTATUS_SPIE`，清除 `SSTATUS_SIE`；
- 调用 `do_fork(clone_flags | CLONE_VM, 0, &tf)`；
- 返回创建得到的子进程 PID。

**Case 2：底层创建失败**

- 原样返回 `do_fork()` 的负错误码；
- 不额外释放已经由 `do_fork()` 回滚的资源；
- 不把失败结果替换为成功。

**Requirements**：

- 保留调用者传入的其他 `clone_flags`，不能直接用 `CLONE_VM` 覆盖；
- 通过现有 `s0/s1` 协议传递函数和参数，不改为其他未经汇编入口支持的寄存器约定；
- 本函数不直接调用 `fn`，不直接切换上下文；
- 不在这里分配内核栈或手工登记进程；
- 设置 `SPIE` 供 `sret` 恢复中断使能，不能提前设置 `SIE`。

#### copy_thread 函数

**Pre-Condition**：

- `proc` 为有效的新建 PCB；
- `proc->kstack` 指向已成功分配的内核栈；
- 内核栈大小为 `KSTACKSIZE`；
- `tf` 指向有效的源 trapframe；
- 当前调用约定中，内核线程传入 `esp == 0`，用户进程 fork 传入需要继承的用户栈指针。

**Post-Condition**：

子进程拥有独立 trapframe，且其 `context` 能让首次调度进入现有 `forkret()`。

**Case 1：公共现场复制**

- 将目标 trapframe 放在子进程内核栈顶部：

```c
proc->tf =
    (struct trapframe *)(proc->kstack + KSTACKSIZE) - 1;
```

- 完整复制 `*tf` 到 `*proc->tf`；
- 设置 `proc->tf->gpr.a0 = 0`；
- 不修改调用者的源 trapframe；
- 不让 `proc->tf` 指向调用者的局部变量或父进程的内核栈。

**Case 2：内核线程，`esp == 0`**

- 设置 `proc->tf->gpr.sp = (uintptr_t)proc->tf`；
- 保留模板中的 `kernel_thread_entry`、`s0`、`s1` 和 S 态返回属性；
- 恢复后必须在子线程自己的内核栈中运行。

**Case 3：用户进程 fork，`esp != 0`**

- 设置 `proc->tf->gpr.sp = esp`；
- 保留源 trapframe 的用户入口、特权级和其他寄存器现场；
- 不设置 `SSTATUS_SPP`；
- 不再次推进 `epc`；
- 子进程恢复后通过 `a0 == 0` 观察到 fork 的子进程返回值。

**Case 4：首次调度上下文**

无论上述哪条路径，都必须设置：

```c
proc->context.ra = (uintptr_t)forkret;
proc->context.sp = (uintptr_t)proc->tf;
```

在设置上述两个字段前显式清零 `proc->context`，确保其余 `context` 字段为零；不要把源 trapframe 的 `s0/s1` 错放到 `context` 中，源寄存器现场仍由 trapframe 恢复。

**Requirements**：

- `context.sp` 指向内核栈中的 trapframe，不能设成用户栈指针；
- `context.ra` 指向 `forkret`，不能直接指向用户 ELF 入口或线程函数；
- 内核栈中的 trapframe 不得越界，并保持当前 RV64 调用约定要求的对齐；
- 不分配或释放资源，不修改进程状态、PID、亲属链及 `mm` 引用计数；
- 不写 `sscratch`、`satp`，不主动执行调度；这些操作由对应的切换和异常恢复路径完成。

---

### 任务二：U/S 双向异常返回

[PROMPT]:

**任务**：在 `code/kern/trap/trapentry.S` 的 `RESTORE_ALL` 宏内，完善 `#lab3：填写你在lab3中实现的代码，并进行修改补充` 标记对应的上下文恢复逻辑，使同一条 `__trapret → sret` 路径既能返回 S 态，也能返回 U 态。

关键思路是通过 trapframe 保存的 `status.SPP` 判断返回目标。返回 U 态前，`sscratch` 必须保存该进程下一次陷入内核时使用的内核栈地址；返回 S 态时，`sscratch` 必须为零。所有寄存器恢复前仍以 trapframe 地址为 `sp`，最后才恢复被中断现场的 `sp`，避免后续加载误用用户栈或其他栈地址。

**操作要求**：你必须在项目中修改实际文件，而不是仅展示代码。

仅允许修改 `code/kern/trap/trapentry.S` 中 `RESTORE_ALL` 的宏体及其直接相关注释，可以在宏内新增 `LOCAL` 标签。保留已有 `lab3` 标记和其他成员署名，在新增实现处标注 `2411824`。

禁止修改 `SAVE_ALL`、`__alltraps`、`__trapret`、`forkrets` 的现有接口和控制流；禁止修改 `trap.c`、`trap.h`、`proc.c`、`switch.S`、`entry.S`、CSR 宏定义、测试和构建文件。不得改变 trapframe 布局，不得通过关闭全部用户中断或改写异常分发掩盖恢复问题。

**输出要求**：直接写入完整宏实现，保留已存在的寄存器恢复代码和必要注释。实现应能汇编，并与任务一的首次调度上下文及后续任务构造的用户 trapframe 配套。最后仅简要列出修改位置和实际验证结果，不生成其他文档。

[RELY]

`code/kern/trap/trap.h` 中的布局为：

```c
struct trapframe {
    struct pushregs gpr; // x0 至 x31，依次占 32 个 uintptr_t
    uintptr_t status;
    uintptr_t epc;
    uintptr_t tval;
    uintptr_t cause;
};
```

当前 RV64 工程中 `REGBYTES == 8`，相关偏移为：

| 字段 | 相对 trapframe 起始地址的偏移 |
| --- | --- |
| `gpr.sp`，即 x2 | `2 * REGBYTES` |
| `status` | `32 * REGBYTES` |
| `epc` | `33 * REGBYTES` |
| `tval` | `34 * REGBYTES` |
| `cause` | `35 * REGBYTES` |
| 整个 trapframe | `36 * REGBYTES` |

`riscv.h` 已提供 `LOAD`、`STORE`、`REGBYTES`、`SSTATUS_SPP` 等宏。当前 `SAVE_ALL` 的协议是：

1. 执行 `csrrw sp, sscratch, sp`；原 `sscratch != 0` 表示从 U 态进入，交换后在内核栈保存现场。
2. 原 `sscratch == 0` 表示从 S 态进入，取回原 S 态 `sp` 并在当前内核栈保存现场。
3. 保存原现场的 `sp` 到 trapframe 的 x2 槽位。
4. 将 `sscratch` 清零，保证内核处理期间嵌套异常仍使用当前内核栈。

`__trapret` 已负责执行 `RESTORE_ALL` 后的 `sret`。`forkrets(tf)` 将 `sp` 设置为 `tf` 后跳到 `__trapret`，因此首次运行也必须适用本宏。当前 `RESTORE_ALL` 已恢复通用寄存器及 `sstatus/sepc`，缺少完整的返回模式对应的 `sscratch` 设置。

[GUARANTEE]

必须修改的对象是现有汇编宏：

```asm
.macro RESTORE_ALL
    # 完整的 U/S 双向恢复逻辑
.endm
```

必须保持的入口为现有 `__trapret`、`forkrets`；本任务不新增 C 接口、不增加 trapframe 字段、不增加全局状态。宏内可以使用尚未恢复的暂存寄存器，但必须最终恢复它们的原值。

[SPECIFICATION]

#### RESTORE_ALL 宏

**Pre-Condition**：

- 当前运行在 S 态，`sp` 指向完整、有效的 trapframe；
- 恢复期间中断保持关闭；保存的 `status` 不得要求在现场恢复中途开启 `SIE`；
- 保存的 `status.SPP`、`epc` 和 `gpr.sp` 已由陷入路径或进程创建/装载路径设置正确。

**Post-Condition**：

- `sstatus`、`sepc` 和 x1 至 x31 按 trapframe 恢复；
- x0 保持硬件零寄存器语义；
- `sscratch` 与即将返回的特权级一致；
- 随后的 `sret` 从保存的 `epc`、保存的栈指针继续运行。

**Case 1：返回 U 态，保存的 `status & SSTATUS_SPP` 为零**：

- 在 `sp` 仍指向 trapframe 时，计算 `sp + 36 * REGBYTES`；
- 将该地址写入 `sscratch`，作为下一次 U→S 陷入的内核栈锚点；
- 恢复 `sstatus` 和 `sepc`，恢复通用寄存器；
- 最后从 x2 槽位恢复用户 `sp`；
- 不把用户栈指针写入 `sscratch`。

**Case 2：返回 S 态，保存的 `status & SSTATUS_SPP` 非零**：

- 显式保证 `sscratch == 0`；
- 从同一套槽位恢复 CSR 和通用寄存器，最后恢复保存的内核 `sp`；
- 不把“trapframe 之后的地址”当作本次返回的内核 `sp`，返回栈指针必须取自 x2 槽位。

**Case 3：内核在处理用户异常期间再次陷入**：

- 内层 S 态现场恢复后，`sscratch` 仍为零；
- 外层最终返回 U 态时，再根据外层 trapframe 设置内核栈锚点；
- 不因内层异常覆盖外层保存的用户 `sp` 和返回地址。

**Case 4：新线程或首个用户程序首次返回**：

- 由 `forkrets(tf)` 直接进入的现场与普通异常返回使用相同规则；
- 不要求之前真实发生过一次用户陷入；
- 不依赖进入宏前的 `sscratch` 保存了正确内核栈地址。

**Requirements**：

- 先读取用于判断模式及设置 CSR 的帧内容，再恢复被借用的临时寄存器；
- `sp` 必须最后恢复，恢复后不得继续按旧 trapframe 基址加载；
- `tval/cause` 只是诊断记录，不需要写回只读或不适合作为返回状态的 CSR；
- 不在本宏推进 `epc`，不重设统一的 `SPP`，不强制把所有现场返回 U 态或 S 态；
- 不在宏内额外执行 `sret`，保留 `__trapret` 中唯一的返回指令。

---

### 任务三：ELF 校验、装载与用户栈建立

[PROMPT]:

**任务**：在 `code/kern/process/proc.c` 文件尾部 `//lab5 function2 YOUR CODE` 所属的模块二区域新增：

```c
static int validate_icode(const unsigned char *binary, size_t size);
static int load_icode(unsigned char *binary, size_t size);
```

`validate_icode()` 是本任务新增的文件内部辅助函数，负责在读取 ELF 各部分前完成边界和格式校验，不修改进程资源；`load_icode()` 负责新建用户地址空间，逐页装入 ELF 的可装载段，建立用户栈，设置用户 trapframe，并使当前进程切换到新页表。

装载应遵循“先校验、后建立 VMA、再分配页面、最后提交进程状态”的顺序。文件数据只复制 `p_filesz` 字节；内存中多出的 `p_memsz - p_filesz` 部分为 BSS，必须为零。ELF 段的起始地址可能不在页边界，必须按每页与段区间的交集计算复制偏移，不能把文件起始数据简单复制到整页开头。

**操作要求**：你必须在项目中修改实际文件，而不是仅展示代码。

仅允许在 `code/kern/process/proc.c` 的模块二区域新增上述两个函数、其需要的 `static` 辅助函数和局部常量，以及对应的 `static` 前置声明和必要注释。保留已完成任务及已有宏，可以添加更细的 `//lab5 function2 2411824: ...` 标记。本任务只标记自己实际实现的内容；文件尾共享占位标记可在任务六全部接通后再统一替换。

禁止修改 `setup_pgdir()`、`put_pgdir()`、`do_fork()`、`copy_mm()`、`put_mm()`、A 的退出实现、`pmm.c`、`vmm.c`、结构体和公开头文件；禁止改写已有 COW 实现、页表接口、测试和构建脚本。不得把缺失的 ELF 类型或宏错误地当作工程已有定义。

**输出要求**：直接写入完整实现，完整保留失败回滚。`validate_icode()` 必须能供下一任务的 `do_execve()` 在释放旧地址空间前调用；`load_icode()` 必须符合下面的成功提交和失败不提交约定。最后仅说明新增函数及实际验证结果。

[RELY]

`code/libs/elf.h` 已提供 ELF64 布局：

```c
struct elfhdr {
    uint32_t e_magic;
    uint8_t e_elf[12];
    uint16_t e_type, e_machine;
    uint32_t e_version;
    uint64_t e_entry, e_phoff, e_shoff;
    uint32_t e_flags;
    uint16_t e_ehsize, e_phentsize, e_phnum;
    uint16_t e_shentsize, e_shnum, e_shstrndx;
};

struct proghdr {
    uint32_t p_type, p_flags;
    uint64_t p_offset, p_va, p_pa, p_filesz, p_memsz, p_align;
};

#define ELF_MAGIC   0x464C457FU
#define ELF_PT_LOAD 1
#define ELF_PF_X    1
#define ELF_PF_W    2
#define ELF_PF_R    4
```

`e_elf[0]` 对应 ELF 文件标识的 class 字节，`e_elf[1]` 对应 data 字节，`e_elf[2]` 对应标识版本字节。工程没有定义 `ELFCLASS64`、`ELFDATA2LSB`、`EM_RISCV`；如需使用这些名称，在当前 C 文件内定义具有明确含义的局部常量，对应值分别为 `2`、`1`、`243`，不要引用不存在的宏。

`code/tools/user.ld` 指定 RISC-V、入口 `_start`，代码从 `0x800020` 附近链接；必须使用 ELF 的 `e_entry`，不能硬编码成 `UTEXT`。当前用户入口直接调用 `umain()`，没有要求构造 argc/argv。

可使用的真实接口：

```c
// proc.c 中已经存在的 static 函数
static int setup_pgdir(struct mm_struct *mm);
static void put_pgdir(struct mm_struct *mm);

// vmm.h
struct mm_struct *mm_create(void);
int mm_map(struct mm_struct *mm, uintptr_t addr, size_t len,
           uint32_t vm_flags, struct vma_struct **vma_store);
void exit_mmap(struct mm_struct *mm);
void mm_destroy(struct mm_struct *mm);
// mm_count()/mm_count_inc()/mm_count_dec() 为现有内联函数。

// pmm.h
struct Page *pgdir_alloc_page(pde_t *pgdir, uintptr_t la, uint32_t perm);
struct Page *get_page(pde_t *pgdir, uintptr_t la, pte_t **ptep_store);
int page_insert(pde_t *pgdir, struct Page *page, uintptr_t la, uint32_t perm);
// page2kva()、PADDR()、flush_tlb() 均已存在。
```

真实状态约定：

- `mm_create()` 返回的 `mm_count == 0`、`pgdir == NULL`；
- `setup_pgdir()` 分配页表根并复制 `boot_pgdir_va`，使新地址空间保留内核映射；
- `mm->pgdir` 是内核虚拟地址，`current->pgdir` 是物理地址；
- `exit_mmap()`、`mm_destroy()` 要求 `mm_count == 0`；
- `mm_destroy()` 只释放 VMA 和 mm，不能代替用户页、各级页表和页表根的回收；
- `pgdir_alloc_page()` 分配并插入一个页，但不清零页内容；
- `page_insert()` 负责映射引用计数和 TLB 同步，不自动补齐全部 `A/D` 权限状态；
- 页权限使用现有 `PTE_U/R/W/X/A/D/V`，RISC-V 的 `W=1` 必须同时有 `R=1`；
- `lsatp()` 接收页表根物理地址，写 `satp` 后还应调用 `flush_tlb()`。

真实用户栈布局：

```c
#define USERBASE 0x00200000
#define USERTOP 0x80000000
#define USTACKTOP USERTOP
#define USTACKPAGE 256
#define USTACKSIZE (USTACKPAGE * PGSIZE)
```

`VM_READ/WRITE/EXEC/STACK` 由 `vmm.h` 提供。`user_mem_check()` 拒绝写入带 `VM_STACK` 的 VMA 的最低一页；本文将其作为不可访问的栈保护页。当前异常分发没有为普通用户匿名缺页分配页面的路径，因此不能只建立 VMA 后等待第一次访问时自动分配。

`bool` 在 `defs.h` 中是整数 typedef，工程未提供 `true/false` 常量，使用 `0/1`。

[GUARANTEE]

必须实现：

```c
static int validate_icode(const unsigned char *binary, size_t size);
static int load_icode(unsigned char *binary, size_t size);
```

可新增仅供当前文件使用的校验、页装载和清理辅助函数，不新增公开接口。必须覆盖 ELF 格式校验、算术溢出校验、段区间校验、逐页复制、BSS 清零、段权限、用户栈、trapframe、页表切换和全部资源失败路径。

本任务不实现旧地址空间释放，不支持动态链接、文件系统装载、ASLR 或 argv；旧 mm 的处理由下一任务 `do_execve()` 完成。

[SPECIFICATION]

#### validate_icode 函数

**Pre-Condition**：

- `binary` 来自内核可信且稳定的缓冲区，或为 `NULL`；
- 非空时 `[binary, binary + size)` 的可读性已由调用者保证；
- 本函数仍需处理空指针、短文件及所有内部偏移非法情况。

**Post-Condition**：

- 合法时返回 `0`；非法时返回 `-E_INVAL_ELF`；
- 不分配 mm、VMA、用户页，不改变当前进程、trapframe、页表或引用计数。

**Case 1：合法的当前工程用户 ELF**：

- 文件至少包含完整 `elfhdr`，magic、64 位、little-endian、版本和 RISC-V machine 正确；
- 要求可执行文件类型，ELF 头长度和 program header 项长度匹配本工程定义；
- 完整 program header 表位于 `size` 内，至少存在一个非空可装载段；
- 每个可装载段满足 `p_filesz <= p_memsz`；
- `p_offset` 和 `p_filesz` 指定的文件区间合法；
- 非空内存区间及其向页边界取整后的区间均位于 `[USERBASE, USERTOP)` 的合法用户范围；
- 段不得侵入整个保留的用户栈范围 `[USTACKTOP - USTACKSIZE, USTACKTOP)`；
- `e_entry` 必须落入某个带执行权限的可装载段的实际内存字节区间，不能只落在其页对齐填充区。

**Case 2：整数溢出、截断或表项越界**：

- 对 `e_phoff + e_phnum * e_phentsize`、`p_offset + p_filesz`、`p_va + p_memsz` 和页对齐计算逐项防溢出；
- 使用先比较再减法、先检查乘法上界等方式，不能先溢出再比较；
- 未确认区间有效前不得读取 program header 或段内容；
- 缓冲区和表项可能未对齐，必要时先 `memcpy` 到局部结构体再解析，不能依赖非法对齐访问。

**Case 3：空段、非 LOAD 段与对齐约束**：

- 非 `ELF_PT_LOAD` 的段不装入，但 program header 表本身仍必须合法；
- `p_memsz == 0` 时仅在 `p_filesz == 0` 时跳过，不对零长段调用 `mm_map()`；
- 对有实际装载内容的段，若 `p_align > 1`，要求其为 2 的幂，并满足 ELF 对文件偏移和虚拟地址的同余要求；
- 不要求段起始地址等于页边界，必须接受本工程实际的非页对齐入口。

**Case 4：段重叠或权限不可用**：

- 当前任务采用每段独立 VMA；若两个非空 LOAD 段的页对齐区间重叠，明确返回 `-E_INVAL_ELF`，不通过断言崩溃；
- 不支持的共享边界页 ELF 按上述规则拒绝，不得悄悄覆盖前一段；
- 非空 LOAD 段不能产生没有 `R/W/X` 的无效叶项；`W` 段的最终页权限须同时包含 `R`。

**Requirements**：

- 校验规则必须集中复用，使 `do_execve()` 的预检查与真正装载使用同一规则；
- 不引用工程中不存在的 ELF 结构字段；
- 不用 `assert()` 代替对不可信 ELF 的错误返回。

#### load_icode 函数

**Pre-Condition**：

- `current`、`current->tf` 有效，`current->mm == NULL`；
- 当前使用内核页表，`current->pgdir == boot_pgdir_pa`；
- `binary` 是稳定、可由内核读取的完整 ELF 输入，在函数返回前不会被释放。

**Post-Condition**：

- 成功返回 `0`，当前进程拥有引用计数为 `1` 的新 mm、用户页表和用户 trapframe；
- 失败返回负错误码，释放本函数所有已申请资源，仍保持 `current->mm == NULL`，不留下半提交的新现场。

**Case 1：校验失败**：

- 首先调用 `validate_icode()`，失败直接返回其错误；
- 不分配或提交用户地址空间。

**Case 2：建立地址空间和装入 LOAD 段**：

- `mm_create()` 后调用 `setup_pgdir()`；
- 对每个非空 LOAD 段，先建立正确的 VMA，再逐页分配和映射；
- ELF 的 `R/W/X` 转换为 VMA 标志及 PTE 权限，用户叶项必须有 `PTE_U`；可写页同时有 `PTE_R`；
- 对新分配的整页先清零，再复制该页与 `[p_va, p_va + p_filesz)` 的交集；
- `[p_va + p_filesz, p_va + p_memsz)` 包括同一页的尾部和后续整页，全部保持为零；
- `p_filesz == 0 && p_memsz > 0` 时只建立清零的内存，不读取文件数据；
- 页面填充通过 `page2kva()` 访问，不依赖尚未切入的新用户页表；
- 设置合理的 `PTE_A`，对可写页设置 `PTE_D`，避免把 A/D 初始状态问题错误交给当前不具备的通用用户缺页处理；
- 不给代码页无条件增加写权限，不给数据和栈无条件增加执行权限，不设置 `PTE_COW`。

**Case 3：建立用户栈**：

- VMA 覆盖 `[USTACKTOP - USTACKSIZE, USTACKTOP)`，带 `VM_READ | VM_WRITE | VM_STACK`；
- 最低一页作为保护页，不建立有效用户叶映射；
- 其余 `USTACKPAGE - 1` 个可用栈页全部预先分配并清零，权限为用户可读写、不可执行；
- 用户初始 `sp = USTACKTOP`，符合 16 字节对齐；不把内核栈地址作为用户栈地址。

**Case 4：构造现场并提交**：

- 在提交前准备好新的 trapframe 内容，不提前覆盖失败时仍需保留的原帧；
- 新帧的通用寄存器、`tval`、`cause` 清零，`epc = e_entry`，`gpr.sp = USTACKTOP`；
- 以适当的现有 `sstatus` 为基础清除 `SSTATUS_SPP`、`SSTATUS_SIE`，设置 `SSTATUS_SPIE`，保留内核后续访问用户内存所需的 `SSTATUS_SUM`；
- 最后再增加新 mm 的进程引用，使 `mm_count == 1`，并设置 `current->mm`、`current->pgdir = PADDR(mm->pgdir)`；
- 在合适的关中断临界区内协调 `current` 的 mm/pgdir、实际 `satp` 以及最终 trapframe 的提交；
- 使用 `lsatp(current->pgdir)` 和 `flush_tlb()`，并在执行新装入的代码前完成必要的指令缓存同步，可在当前文件中使用带 memory clobber 的 `fence.i`；
- 返回 `0`，实际 `sret` 由调用链的统一返回路径执行。

**Case 5：任一资源分配或映射失败**：

- 返回 `-E_NO_MEM` 或底层准确的负错误码；
- 新 mm 未提交给进程，其引用计数保持为零；
- 对已建立页表的 mm，按 `exit_mmap(mm) → put_pgdir(mm) → mm_destroy(mm)` 的顺序回收；
- 若页表根尚未建立，只销毁已申请的 mm；
- 已插入页表的页由映射回收路径释放；分配但尚未成功插入的页单独释放，不能重复释放；
- 不释放调用者拥有的 ELF 输入缓冲区。

**Requirements**：

- 错误路径必须覆盖 mm、页表根、VMA、用户数据页和中间页表资源；
- 所有页都在对应 VMA 已建立后分配，以便现有 `exit_mmap()` 能找到其区间；
- 不使用 `lcr3`、`current->cr3` 等其他架构接口，不把虚拟地址传入 `lsatp()`；
- 遇到现有跨模块页表回收实现的问题时，不得擅自修改 A/C 的代码或伪造内存通过信息，应准确指出实际依赖；
- 不在本函数调用 `schedule()`、`do_exit()` 或 `forkrets()`。

---

### 任务四：exec 地址空间替换与首次进入用户态

[PROMPT]:

**任务**：在 `code/kern/process/proc.c` 的模块二区域实现：

```c
int do_execve(const char *name, size_t len,
              unsigned char *binary, size_t size);
static int kernel_execve(const char *name,
                         unsigned char *binary, size_t size);
```

`do_execve()` 同时支持用户进程通过 `sys_exec()` 替换程序、以及没有用户 mm 的过渡内核线程装入首个用户程序。先把仍依赖旧地址空间的输入保存到内核，再切离旧页表并按引用计数释放旧 mm，最后调用任务三的 `load_icode()`。

`kernel_execve()` 是首次进入用户态的桥梁：成功装载后必须调用现有 `forkrets(current->tf)` 进入 `__trapret → sret`，不能仅调用 `do_execve()` 后返回普通 C 调用链。用户进程的 exec 则沿已有系统调用异常返回，不另造第二条陷入路径。

**操作要求**：你必须在项目中修改实际文件，而不是仅展示代码。

仅允许在 `code/kern/process/proc.c` 中新增上述两个函数、它们需要的 `static` 辅助函数和必要的前置声明、模块二注释；允许调用任务三已实现的 `validate_icode()`、`load_icode()`，不改其已约定的接口与语义。

禁止修改系统调用号、`syscall()`、`sys_exec()`、`exception_handler()`、`trap()`、A 的退出实现、C 的 fork/COW 实现、页表基础接口、`proc.h` 的公开签名、测试和构建文件。不要用 S 态 `ecall`、`ebreak` 或直接跳 ELF 入口绕过 `forkrets()`。

保留 `KERNEL_EXECVE`、`KERNEL_EXECVE2`、`__KERNEL_EXECVE` 的现有符号约定与输出，不重复定义宏。在实际新增实现处添加 `//lab5 function2 2411824: ...` 标记。

**输出要求**：直接写入完整实现，包括输入暂存、引用计数配对、失败资源回收和成功返回路径。最后仅简要列出实现函数及实际验证结果，不生成报告或提交。

[RELY]

真实公开签名位于 `code/kern/process/proc.h`：

```c
int do_execve(const char *name, size_t len,
              unsigned char *binary, size_t size);
```

用户 exec ABI 已由 A 实现：`a0` 为系统调用号，`a1..a4` 分别为 `name/len/binary/size`。`sys_exec()` 先检查用户缓冲区的 VMA 可读性，然后按上述四参数调用 `do_execve()`。这些检查不代替 ELF 校验，也不能保证释放旧 mm 后原指针仍有效。

用户态 `ecall` 的 `epc` 已在 `exception_handler()` 中加 4。当前 `syscall()` 会在处理函数返回后将结果写入它最初取得的 trapframe 的 `a0`；因此用户 exec 应更新现有 `current->tf` 所指向的帧，而不是替换成另一块不会被异常返回使用的局部帧。

已有接口及本模块前置任务接口：

```c
static int validate_icode(const unsigned char *binary, size_t size);
static int load_icode(unsigned char *binary, size_t size);
static void put_pgdir(struct mm_struct *mm);
void forkrets(struct trapframe *tf);

// vmm.h
bool user_mem_check(struct mm_struct *mm, uintptr_t start,
                    size_t len, bool write);
bool copy_from_user(struct mm_struct *mm, void *dst,
                     const void *src, size_t len, bool writable);
void exit_mmap(struct mm_struct *mm);
void mm_destroy(struct mm_struct *mm);

// pmm.h
struct Page *alloc_pages(size_t n);
void free_pages(struct Page *base, size_t n);
pte_t *get_pte(pde_t *pgdir, uintptr_t la, bool create);
```

`copy_from_user()` 只是进行 `user_mem_check()` 后 `memcpy()`，不是具有任意缺页恢复能力的安全探测器；检查不可信输入时，应同时核对涉及的用户叶映射有效、具有 `PTE_U` 和读取权限。

`proc.c` 还提供 `set_proc_name()`，它固定读取 `PROC_NAME_LEN` 字节，因此必须传入至少 `PROC_NAME_LEN + 1` 字节、已补零的内核名称缓冲区，不能把长度很短的用户字符串直接传进去。

真实旧 mm 所有权约定与 A 的 `do_exit()` 一致：切换到 `boot_pgdir_pa` 并刷新 TLB，解除当前进程的 mm 引用，只有 `mm_count_dec(oldmm) == 0` 才依次调用 `exit_mmap()`、`put_pgdir()`、`mm_destroy()`。其他进程持有的共享 mm 不能销毁。COW 物理页引用由页映射回收路径维护，不由 exec 手工逐页减引用。

注意当前 `kmalloc.c` 的大块 `find_order()` 不能被假定为对任意请求长度向上取整。本文明确要求 ELF 临时镜像采用 `alloc_pages()` 分配足量连续页，并用相同页数 `free_pages()` 释放，避免直接 `kmalloc(size)` 后复制非 2 的幂大小 ELF 时越界。不修改该分配器。

`kernel_execve()` 由 `user_main()` 这样的过渡内核线程调用，要求 `current->mm == NULL`。任务一在其内核栈顶预留了 `current->tf`；线程开始时运行栈位于该预留帧下方，可使用该帧准备首次返回现场。

[GUARANTEE]

必须实现并保留真实签名：

```c
int do_execve(const char *name, size_t len,
              unsigned char *binary, size_t size);
static int kernel_execve(const char *name,
                         unsigned char *binary, size_t size);
```

允许新增当前 C 文件内的 `static` 输入检查、临时镜像分配和释放辅助函数。不得新增跨文件接口，不把内核 ELF 指针伪装成用户参数，也不要求 A 放宽 `sys_exec()` 的用户指针检查。

统一失败策略：旧 mm 尚未释放时的输入/校验/暂存失败应返回错误并保留原程序；旧 mm 已经释放后的装载失败必须清理临时资源并终止当前普通进程，不能返回到已经消失的旧用户程序。

[SPECIFICATION]

#### do_execve 函数

**Pre-Condition**：

- `current` 和 `current->tf` 有效；
- 用户调用时 `current->mm != NULL`，参数来自该进程用户地址空间；
- 内核首次加载时 `current->mm == NULL`，参数必须属于可读的内核地址范围；
- `len` 为显式名称长度，不保证用户字符串以 NUL 结尾。

**Post-Condition**：

- 成功返回 `0`，现有 trapframe 已变为新用户程序现场，进程名称更新；
- 在破坏旧地址空间前失败，返回负错误码，原 mm、trapframe 和名称保留；
- 在破坏旧地址空间后失败，清理后进入 `do_exit(error)`，不恢复执行旧程序。

**Case 1：参数不合法或暂存失败**：

- 空名称、零名称长度、空 ELF、零 ELF 长度、区间溢出等返回 `-E_INVAL`；ELF 格式错误返回 `-E_INVAL_ELF`；临时页分配失败返回 `-E_NO_MEM`；
- 根据 `current->mm` 区分用户范围与可信内核范围，禁止用户指针指向内核高地址；
- 对用户指针重新检查可读区间和所有涉及的有效用户页映射；COW 只读页是允许读取的输入，不得为读取而私有化；
- 名称缓冲区使用 `char local_name[PROC_NAME_LEN + 1]` 或等价有界存储，先全部清零，再最多复制 `PROC_NAME_LEN` 字节，明确采用超长名称截断规则；
- 使用 `len` 作为边界，不对用户名称调用无界 `strlen()`；
- 失败时释放已取得的临时镜像页，不切换页表、不减少旧 mm 引用、不修改进程名和返回现场。

**Case 2：旧 mm 存在的用户 exec**：

- 在旧地址空间仍存在且当前页表仍能访问它时，完成名称保存和完整 ELF 文件的内核暂存；
- 临时页数必须覆盖 `size`，计算向上取整前检查溢出及可分配范围，并记录实际分配页数；
- 不把 ELF 临时镜像分配在有限的内核栈上，不按段的 `p_memsz` 复制文件；
- 使用临时镜像调用 `validate_icode()`，校验成功后才允许开始旧地址空间替换；
- 若需使用 `lock_mm(oldmm)` 保护检查与复制，必须在释放或销毁 oldmm 之前解锁，不能释放锁对象后再解锁。

**Case 3：切离旧页表并按引用回收**：

- 在适当临界区协调 `current->pgdir = boot_pgdir_pa`、`lsatp(boot_pgdir_pa)`、`flush_tlb()` 和 `current->mm = NULL`；
- 确认不再使用旧页表后减少旧 mm 的进程引用；
- 引用仍大于零时保留整个旧 mm；引用为零时按规定顺序释放；
- 此后只使用内核名称和内核镜像，不再解引用任何旧用户指针；
- 不清零其他进程仍共享的 COW 页，不手工破坏 `Page.ref` 或 `PTE_COW`。

**Case 4：无旧 mm 的首次加载**：

- 检查内核输入及 ELF 格式；镜像本来就是稳定的内核嵌入数据，可以直接作为 `load_icode()` 输入，无须再复制整份文件；
- 不对 NULL mm 减引用或调用地址空间释放接口；
- 保持内核页表上下文，调用 `load_icode()` 建立首个用户 mm。

**Case 5：新程序装载成功**：

- `load_icode()` 返回 `0` 后，用补零的本地名称更新进程名；
- 释放仅用于本次输入暂存的连续页；
- 不再次分配 PID、重建 PCB、重新挂进程链表或调用 `copy_thread()`；
- 不推进新入口 `epc`，不把它重新设成旧 `ecall` 的下一条指令；
- 返回 `0`。用户 exec 由已有异常路径返回，首次启动由下面的 `kernel_execve()` 进入统一返回路径。

**Case 6：释放旧 mm 后新程序装载失败**：

- `load_icode()` 已负责清理其未提交的新 mm；本函数负责释放自己的临时镜像；
- 使用实际负错误码调用 `do_exit()`，不返回到旧用户现场；
- 无旧 mm 的首次加载失败可以把错误返回给 `kernel_execve()`，由 `user_main()` 走普通线程退出路径；
- 不用返回成功、跳过加载或重用已释放页表来兜底。

**Requirements**：

- 所有临时资源明确归属，成功、早期失败、破坏性阶段失败三条路径各释放一次；
- 名称更新放在成功装载之后；
- 不在已经销毁旧 mm 后调用 `user_mem_check(oldmm, ...)`、`unlock_mm(oldmm)` 或读取原始用户缓冲区；
- 页表切换始终使用物理地址，并配套 TLB 刷新。

#### kernel_execve 函数

**Pre-Condition**：

- 当前是有效的过渡内核线程，`current->mm == NULL`；
- 内核栈和栈顶预留的 `current->tf` 有效；
- 名称是可信的内核字符串，ELF 来自现有嵌入镜像符号。

**Post-Condition**：

- 失败返回负错误码；
- 成功后不返回 `user_main()` 的普通调用现场，通过 `sret` 开始新用户程序。

**Case 1：加载失败**：

- 以有界方式取得内核名称长度，调用 `do_execve(name, len, binary, size)`；
- 若返回负值，将错误原样返回，保留可供线程退出使用的内核执行环境。

**Case 2：加载成功**：

- 确认 `current->tf` 是当前内核栈中已保留的真实帧；
- 完成调用栈上最后的清理后，在关中断状态下调用 `forkrets(current->tf)`；
- 不在仍需使用的活动 C 栈帧上方随意构造会覆盖返回地址的 trapframe，不使用函数返回后失效的局部帧；
- `forkrets()` 成功路径不应返回，若意外返回，进入明确的 `panic()` 诊断，不假装执行成功。

**Requirements**：

- 只复用现有 `forkrets → __trapret → RESTORE_ALL → sret`；
- 调用 `do_execve()` 时不提前永久关闭普通内核执行所需的中断；实际跳入现场恢复前必须关中断，防止 `sscratch` 与栈状态切换期间再次陷入；
- 不把 `kernel_execve()` 标成整个函数 `noreturn`，因为失败路径仍需返回错误；
- 不修改 `kernel_thread_entry`、系统调用分发和异常处理来配合首次启动。

---

### 任务五：wait 阻塞、退出码写回与僵尸回收

[PROMPT]:

**任务**：在 `code/kern/process/proc.c` 的模块二区域实现：

```c
int do_wait(int pid, int *code_store);
```

使父进程能够等待指定子进程或任意子进程，在子进程退出后取得退出码，摘除其登记并最终释放 PCB 和内核栈。没有目标子进程时返回错误；目标尚未退出时进入可被 kill 中断的睡眠；唤醒后重新扫描，不能把一次唤醒当作已经回收成功。

`do_exit()` 和 `do_wait()` 的职责必须配对：A 的退出实现已释放退出进程持有的用户 mm 引用并留下僵尸 PCB，B 的 wait 只完成最后的登记、内核栈和 PCB 回收。退出码写回必须仍遵守用户写权限和 COW 隔离。

**操作要求**：你必须在项目中修改实际文件，而不是仅展示代码。

仅允许在 `code/kern/process/proc.c` 新增 `do_wait()`、其 `static` 退出码地址检查/写回辅助函数和必要注释。允许调用已有 `unhash_proc()`、`remove_links()`、`put_kstack()`，不得修改它们的实现。新增实现使用 `//lab5 function2 2411824: ...` 标记。

禁止修改 A 的 `do_exit()`、`do_kill()`、`sys_wait()`、调度器、C 的进程登记和 COW 实现、进程结构、测试和构建文件。不改变当前工程 `pid == 0` 的“等待任意子进程”语义，不套用 Linux 的 `pid == -1` 约定。

**输出要求**：直接写入完整等待循环、COW 兼容写回和回收实现。保留错误场景下可被之后重新等待的僵尸进程。最后仅简要列出修改函数及实际验证结果，不生成其他文档。

[RELY]

`proc.h` 中存在：

```c
int do_wait(int pid, int *code_store);
struct proc_struct *find_proc(int pid);
int do_exit(int error_code);

#define PF_EXITING      0x00000001
#define WT_INTERRUPTED 0x80000000
#define WT_CHILD       (0x00000001 | WT_INTERRUPTED)
```

使用现有 `PROC_SLEEPING`、`PROC_RUNNABLE`、`PROC_ZOMBIE` 状态。PCB 的亲属字段为 `parent/cptr/yptr/optr`，退出码为 `int exit_code`，等待状态为 `uint32_t wait_state`。

`proc.c` 已有可调用的文件内部函数：

```c
static void unhash_proc(struct proc_struct *proc);
static void remove_links(struct proc_struct *proc);
static void put_kstack(struct proc_struct *proc);
```

- `remove_links()` 已负责从 `proc_list` 摘除节点、修复父子兄弟链并减少 `nr_process`，不得重复减计数；
- `unhash_proc()` 只摘除 PID 哈希节点；
- `put_kstack()` 只释放进程内核栈，不释放 PCB；PCB 最后 `kfree()`；
- `schedule()`、`wakeup_proc()` 位于 `sched.h`，`wakeup_proc()` 设置就绪并清零 `wait_state`；
- 中断临界区使用 `local_intr_save(flag)`、`local_intr_restore(flag)`，必须恢复原中断状态。

A 的 `do_exit()` 已实现：

1. 切离旧页表，减少 mm 引用，归零时释放用户地址空间；
2. 写入 `exit_code` 并设置 `PROC_ZOMBIE`；
3. 唤醒正在以 `WT_CHILD` 睡眠的父进程；
4. 将子进程托管给 `initproc`；
5. 调用 `schedule()` 后不再正常运行。

A 的 `do_kill()` 通过 `PF_EXITING` 标记退出意图，并唤醒具有 `WT_INTERRUPTED` 的睡眠进程。`trap()` 只在合适的用户返回路径检查退出标记，因此 `do_wait()` 自己也必须在被唤醒后检查该标记，不能继续睡眠。

写回接口：

```c
bool user_mem_check(struct mm_struct *mm, uintptr_t start,
                    size_t len, bool write);
bool copy_to_user(struct mm_struct *mm, void *dst,
                  const void *src, size_t len);
int do_cow_pgfault(struct mm_struct *mm, uintptr_t addr);
pte_t *get_pte(pde_t *pgdir, uintptr_t la, bool create);
```

`copy_to_user()` 只检查 VMA 并 `memcpy()`，不会主动返回所有潜在页错误；S 态写 COW 的异常路径虽然已接通，但内存不足时不能保证普通 memcpy 返回可处理错误。本文要求写回前在本模块主动检查页映射并对必要的 COW 页调用现有 `do_cow_pgfault()`，随后使用原用户虚拟地址写回；不通过 `page2kva()` 直接改共享物理页。

当前 `user_mem_check(NULL, ...)` 只认可内核地址范围，可用于无用户 mm 的内核调用者；本模块内核启动链正常使用 `code_store == NULL`。

现有用户库 `wait()` 调用 `sys_wait(0, NULL)`；`tools/test_lab5.c` 明确要求 `do_wait(-1, NULL) == -E_BAD_PROC`；`user/badarg.c` 要求非法退出码指针失败后，仍能用正确指针成功等待同一子进程。

[GUARANTEE]

必须实现：

```c
int do_wait(int pid, int *code_store);
```

允许新增仅在 `proc.c` 使用的 `static` 写回辅助函数。必须覆盖指定/任意子进程、无子进程、睡眠重试、kill 中断、退出码可选、非法指针、跨页写回、COW 私有化失败和僵尸最终回收。

成功返回值为 `0`，不是被回收的 PID；无匹配子进程返回 `-E_BAD_PROC`；输出地址非法返回 `-E_INVAL`；写回所需 COW 分配失败返回 `-E_NO_MEM`。除成功回收外，不移除目标子进程、不释放其 PCB 和内核栈。

[SPECIFICATION]

#### do_wait 函数

**Pre-Condition**：

- `current` 有效，进程登记和亲属链符合当前框架约定；
- 调用者是具有独立 PCB 的进程或 init 内核线程；
- 退出子进程的 mm 资源已由 `do_exit()` 处理。

**Post-Condition**：

- 成功回收一个匹配的僵尸子进程，按需写回退出码，返回 `0`；
- 没有匹配子进程或参数错误时返回负值；
- 有匹配子进程但尚未退出时睡眠，唤醒后重查；
- 当前进程被要求退出时进入退出流程，不错误返回成功。

**Case 1：PID 不合法或指定对象不是子进程**：

- `pid < 0` 时直接返回 `-E_BAD_PROC`，不将 `-1` 当作等待任意子进程；
- `pid > 0` 时必须确认 `find_proc(pid)` 非空且 `proc->parent == current`；
- PID 不存在、指向自身或其他进程、不是直接子进程时返回 `-E_BAD_PROC`；
- 不读取其退出码、不修改它的链表和资源。

**Case 2：`pid == 0`，等待任意直接子进程**：

- 沿 `current->cptr` 和 `optr` 遍历；
- 找到任一 `PROC_ZOMBIE` 即可选择回收；
- 没有任何子进程时返回 `-E_BAD_PROC`；
- 有子进程但都未退出时进入睡眠，不忙等、不提前返回成功。

**Case 3：目标子进程仍未退出**：

- 在关中断临界区内完成“扫描确认没有可回收目标”和“把 current 设置为 `PROC_SLEEPING`、`wait_state = WT_CHILD`”；
- 协调 `schedule()` 和恢复中断的顺序，确保子进程退出不会落入扫描与睡眠之间形成丢失唤醒；
- 不持有可能被其他路径等待的 mm 锁跨越调度；
- 恢复运行后重新检查 `PF_EXITING`，再重新扫描；不能沿用调度前的子进程查找结论。

**Case 4：等待被 kill 中断**：

- 若当前进程已带 `PF_EXITING`，特别是在阻塞唤醒后，应清理本函数局部状态、恢复必要中断状态后调用 `do_exit(-E_KILLED)`；
- 不再次睡眠，不把 wakeup 当作子进程退出，不返回伪造的退出码；
- 目标子进程随后按 A 的孤儿托管逻辑交由 init 处理。

**Case 5：找到僵尸，`code_store == NULL`**：

- 不做输出地址检查或解引用，直接进入最终回收阶段；
- 不因为当前进程没有用户 mm 而拒绝 init 的合法等待。

**Case 6：找到僵尸，需要写回退出码**：

- 在真正写回前重新检查完整的 `sizeof(int)` 区间，不能只依赖可能发生在睡眠前的 `sys_wait()` 检查；
- 对地址加法溢出、越界、只读 VMA、栈保护页或缺少有效用户叶映射的情况返回 `-E_INVAL`；
- 用户 mm 非空时，所有涉及页都必须有 `PTE_V | PTE_U`，并具有可写映射或受合法可写 VMA 约束的 `PTE_COW` 映射；
- 允许 `int` 区间跨越两页，先检查整个区间，不假定输出地址总是页内对齐；
- 对其中需要私有化的 COW 页逐页调用 `do_cow_pgfault()`，失败时返回准确错误，保留僵尸以供再次等待；
- COW 私有化完成后使用 `copy_to_user(current->mm, code_store, &exit_code, sizeof(exit_code))` 或同等受检方式写回；
- 无用户 mm 的内核调用者只允许经 `user_mem_check(NULL, ...)` 验证的内核输出范围，不能接受任意地址；
- 写回完成前不得摘除子进程、释放其内核栈或 PCB。

**Case 7：完成僵尸回收**：

- 确认所选对象仍是当前进程的僵尸子进程，且不是 idle/init；
- 在适当关中断临界区调用 `unhash_proc()` 和 `remove_links()`，各调用一次；
- 之后释放子进程内核栈并 `kfree(proc)`，返回 `0`；
- 不再次减少已经在 `remove_links()` 内更新的 `nr_process`；
- 不再次回收其用户 mm、COW 页，不访问已释放的 PCB；
- 对同一指定 PID 再次等待，应返回 `-E_BAD_PROC`。

**Requirements**：

- 退出码可能是负数，应按 `int` 原值保留；
- 不把失败的用户写回隐藏成等待成功；
- 不在可能触发 COW 分配/异常的 memcpy 期间持有整个进程树的长临界区，先保留稳定的僵尸目标，写回后再短暂关中断摘除；
- 子进程只有自己的父进程负责等待回收，扫描、睡眠、写回和最终摘除需在当前单核调度模型下保持对象有效；
- 每条可返回路径恢复进入临界区前的中断状态，不无条件打开中断。

---

### 任务六：接通首个用户进程启动与 init 收尾

[PROMPT]:

**任务**：在 `code/kern/process/proc.c` 完成模块二的启动链连接：更新现有 `init_main()`，新增 `user_main()`，使系统沿下面的现有机制真正启动用户程序并等待其结束：

```text
proc_init
  → kernel_thread(init_main, ...)
  → init_main
  → kernel_thread(user_main, ...)
  → user_main
  → KERNEL_EXECVE / KERNEL_EXECVE2
  → kernel_execve
  → do_execve
  → load_icode
  → forkrets → __trapret → sret
  → 用户 _start → umain → main
```

`init_main()` 应作为所有用户进程及被托管孤儿的最终回收者，不再沿 Lab4 的打印后返回路径结束自身。`user_main()` 只承担选择嵌入 ELF 并发起 exec 的过渡工作，成功后其原内核线程执行流被用户程序替换。

**操作要求**：你必须在项目中修改实际文件，而不是仅展示代码。

仅允许修改 `code/kern/process/proc.c` 的 `init_main()`，在模块二区域新增 `user_main()`、需要的 `static` 前置声明和直接相关注释；如选择接入已有内核 monitor，可以为实际调用补充 `<kmonitor.h>` 包含。不得为了整洁重排其他成员实现。

禁止修改 `proc_init()`、`proc_run()`、`cpu_idle()`、调度器、A 的系统调用/退出函数、C 的 fork/COW、用户库、用户测试、Makefile、评分脚本和前序迁移。保留现有 exec 宏，不改变链接符号命名。

在实现完成处使用学号 `2411824` 标记。只有确认文件尾共享的 `lab5 function2 YOUR CODE` 所属模块二内容已经全部实现，才将该共享标记替换为 `lab5 function2 2411824`；其他成员署名不变。

**输出要求**：直接修改真实文件，交付可编译、可链接的模块二启动链。最后仅简要列出修改函数、实际验证结果及仍存在的跨模块代码依赖，不生成报告、截图、问答或 Git 提交。

[RELY]

当前 `proc_init()` 已实现并必须保留：

- 建立 `idleproc`，PID 为 0，使用启动栈，不挂入 `proc_list`；
- 调用 `kernel_thread(init_main, "Hello world!!", 0)` 创建 PID 为 1 的 init；
- 设置 `initproc` 指针和名称 `init`；
- `nr_process` 已包含 idle 与 init。

当前 `init_main()` 仍是打印后返回 `0` 的 Lab4 版本。A 的 `do_exit()` 明确禁止 init/idle 退出，因此必须更换该结束逻辑，否则 `kernel_thread_entry` 会试图令 init 退出并触发 panic。

前置任务提供以下真实接口，尚未执行对应任务时不能假装它们已存在：

```c
int kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags);
int do_wait(int pid, int *code_store);
static int kernel_execve(const char *name,
                         unsigned char *binary, size_t size);
```

`proc.c` 已定义：

```c
#define KERNEL_EXECVE(x) /* 使用 _binary_obj___user_##x##_out_start/size */
#define KERNEL_EXECVE2(x, xstart, xsize) /* 使用调用方指定的符号 */
```

以上代码块只是宏语义摘要，不能用摘要覆盖真实宏。`__KERNEL_EXECVE` 已输出：

```text
kernel_execve: pid = ..., name = "...".
```

现有 `Makefile` 的 `build-%` 传入：

```text
-DTEST=<程序名>
-DTESTSTART=_binary_obj___user_<程序名>_out_start
-DTESTSIZE=_binary_obj___user_<程序名>_out_size
```

因此有 `TEST` 时应使用 `KERNEL_EXECVE2(TEST, TESTSTART, TESTSIZE)`；无 `TEST` 时本文明确使用 `KERNEL_EXECVE(hello)`。镜像的 `_size` 符号值表示字节数，不是要解引用的一块整数内存。

`proc.c` 提供 `proc_list`、`nr_process`、`initproc`、`idleproc`、`find_proc()`、`set_proc_name()`。`sched.h` 提供 `schedule()`；若使用 monitor，真实接口在 `code/kern/debug/kmonitor.h`：

```c
void kmonitor(struct trapframe *tf);
```

资源观测接口：

```c
size_t nr_free_pages(void); // pmm.h
size_t kallocated(void);    // kmalloc.h
```

当前 `kallocated()` 最终固定返回 `0`，不能把它当作真实堆占用统计；SLOB 对小对象页存在缓存行为，也不能不分析缓存就认定 `nr_free_pages()` 必须与首次运行用户程序前完全相等。`tools/grade.sh` 会检查 `all user-mode processes have quit.` 和 `init check memory pass.` 等输出，但这些输出必须建立在实际检查之后，不能只为匹配评分打印。

[GUARANTEE]

必须实现或更新：

```c
static int init_main(void *arg);
static int user_main(void *arg);
```

必须连接前置任务的真实实现；允许添加仅在 `proc.c` 使用的 `static` 前置声明，避免 `user_main()` 定义在宏后而 `init_main()` 定义在宏前导致未声明调用。不新增公开头文件接口，不重复创建 init，不改变 PID 分配策略。

模块二最终交付必须同时具备：`alloc_proc()`、`kernel_thread()`、`copy_thread()`、`RESTORE_ALL`、`validate_icode()`、`load_icode()`、`do_execve()`、`kernel_execve()`、`do_wait()`、`user_main()`、`init_main()`。

[SPECIFICATION]

#### user_main 函数

**Pre-Condition**：

- 当前是由 init 新建的过渡内核线程，拥有独立 PCB、内核栈和预留 trapframe；
- `current->mm == NULL`；
- 任务二至任务四已实现，目标 ELF 已按既有链接规则嵌入内核镜像。

**Post-Condition**：

- 成功时进入用户态，不返回普通线程调用链；
- 装载失败时返回准确负错误码，由已有 `kernel_thread_entry → do_exit()` 结束这个普通子线程。

**Case 1：构建参数定义了 TEST**：

- 调用 `KERNEL_EXECVE2(TEST, TESTSTART, TESTSIZE)`；
- 不硬编码目标为 `hello`、`exit` 或其他程序；
- 保持 `TEST` 的宏展开与字符串化行为，不直接把 `TEST` 错误当作 C 字符串变量。

**Case 2：普通默认构建，没有 TEST**：

- 调用 `KERNEL_EXECVE(hello)`，使用已有的 `user/hello.c` 对应 ELF；
- 不从文件系统读取、不调用用户态 `exec()` 包装、不手工解引用 `_size` 符号。

**Case 3：exec 失败或意外返回**：

- 负返回值原样作为线程函数返回值；
- 成功路径理论上不会返回，若返回 `0`，应明确诊断为异常情况，不能继续打印用户程序通过或无限重试掩盖问题。

**Requirements**：

- 不在 user_main 中手工建立页表、用户栈或重复修改 mm 引用；
- 不直接调用 ELF 入口，必须通过已实现的内核 exec 和 trap 返回链；
- `arg` 未使用时显式忽略，不把 init 的参数误当 ELF 文件。

#### init_main 函数

**Pre-Condition**：

- `current == initproc`，PID 为 1；
- idle/init 初始化和进程登记已完成；
- `kernel_thread()`、`do_wait()` 及其他前置模块二代码已实现。

**Post-Condition**：

- 成功创建一个执行 `user_main()` 的直接子进程；
- 等待并回收用户进程树及退出后托管来的后代；
- 所有后代回收后 init 继续停留在合法的内核执行流程中，不返回触发 `do_exit()`。

**Case 1：创建首个过渡子线程**：

- 使用 `kernel_thread(user_main, NULL, 0)`；
- 检查返回值大于零，失败时给出明确的内核启动失败诊断，不能继续把不存在的进程当作已启动；
- 使用既有 `find_proc()` 取得创建结果，需要设名时遵守已有接口；
- 不手工指定 PID 为 2，不重复 hash、挂链或唤醒；正常基线的第二个非 idle 进程自然取得 PID 2。

**Case 2：等待用户进程及托管孤儿**：

- 循环调用 `do_wait(0, NULL)`；每次返回 `0` 只代表回收了一个子进程，应继续等待；
- 只有返回 `-E_BAD_PROC` 且确实没有任何直接子进程时结束等待循环；
- 不只等待最初那个 PID，否则可能遗留被托管的孤儿和僵尸；
- 本次使用 `code_store == NULL`，不假造用户 mm 或用户输出缓冲区；
- 其他错误必须按真实原因诊断，不直接当作所有用户进程已退出。

**Case 3：用户进程树回收完成**：

- 确认 `current == initproc`、`initproc->mm == NULL`、`initproc->cptr == NULL`；
- 确认 `nr_process == 2`，`proc_list` 中仅剩 init，idle 仍按既有设计不挂入该链表；
- 检查 init 的亲属链、非等待状态及用户进程资源所有权一致性；
- 实际满足全部用户进程结束条件后，输出 `all user-mode processes have quit.`；
- 资源检查通过后才输出 `init check memory pass.`；不能仅凭 `kallocated() == 0` 或无条件打印来证明内存已回收；
- 如物理页守恒检查受到已有跨模块回收错误或 SLOB 缓存影响，应保留真实结果并准确指出依赖，不修改他人代码、不删除检查、不伪造通过。

**Case 4：init 后续驻留**：

- 选择明确的驻留方式，本文要求在完成检查后进入现有 `kmonitor(NULL)`；如该函数意外返回，则循环 `schedule()`，确保 `init_main()` 不返回；
- 为该真实调用补充 `<kmonitor.h>`，不复制 monitor 实现；
- 保留中断和现有调度机制，不用全局关中断死循环阻止系统继续运行。

**Requirements**：

- 所有需要在函数定义前使用的 `static` 函数都有正确前置声明；
- 不改动其他任务已有的用户页表、COW、系统调用和退出语义；
- 最终应能完成默认 hello、按 TEST 选择的 testbss、exit、badarg、waitkill 及现有 fork/COW 用例所依赖的模块二路径；测试程序和评分输出不能通过修改测试本身获得；
- 单个对象编译成功只证明编译通过，不能报告为首个用户程序和整个模块二已经运行验证成功。
