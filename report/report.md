# 操作系统实验报告

## 实验基本信息

| 项目 | 内容 |
| --- | --- |
| **实验名称** | Lab5：用户进程管理 |
| **小组成员** | 2412790-杨茜茹、2411824-于蕾、2413921-程子涵 |
| **完成日期** | 2026-11-30（模块二及本次整合验证） |

### 小组分工

| 成员 | 负责的练习或模块 |
| --- | --- |
| 2412790-杨茜茹 | 迁移全队需要的 Lab2–4 前置代码；完成模块一用户态系统调用、模块四退出、让出与终止；负责最终代码整合和回归。 |
| 2411824-于蕾 | 完成模块二首个用户进程的创建与加载、U/S 态返回和 `do_wait()`；负责 ELF 嵌入与加载时机问答、报告定稿和调试记录整理。 |
| 2413921-程子涵 | 完成模块三用户进程复制和 COW Challenge；负责复制、引用和回收测试及对应报告。 |

各成员撰写自己的功能、提示词和验证记录，于蕾汇总总稿。双重 GDB 展示由全组共同完成。本文先记录杨茜茹在 `lab5_yang` 上的迁移和功能实现，当前源码证据对应 `6e9bc57`、`1d3fe34`。

我在此基础上补入模块二、加载时机问答、返回路径调试和最终验证。杨茜茹、程子涵原有的分支实现及阶段测试记录保留原文，其中“待模块二合入”“链接尚未通过”描述的是当时的状态；本次整合结果集中记录在 5.5，代码修正过程另见 [问题与修复记录](fix-record.md)。

---

## 一、实验目的

1. 理解用户态如何借助 `ecall` 切到内核，掌握陷入帧中的调用号、参数、返回值和返回地址。
2. 了解第一个用户程序从 ELF 数据到用户地址空间，再经 `sret` 开始执行的过程。
3. 理解 `fork`、`exec`、`exit`、`wait` 的衔接，并能解释父子进程、地址空间、调度与资源回收之间的关系。
4. 将前序实验的页表、物理页分配、Trap 和内核线程迁到 Lab5，检查这些基础接口能否支持用户进程管理。

---

## 二、实验环境

| 成员 | AI 编程工具 | 底层模型 | 备注 |
| --- | --- | --- | --- |
| 2412790-杨茜茹 | Codex 桌面应用 | GPT-6.1 Sol | Windows 下使用 VS Code 和 WSL Ubuntu；在 WSL 以 `riscv64-unknown-elf-gcc` 编译。 |
| 2411824-于蕾 | Codex | GPT-6（具体快照未单独记录） | Windows 下使用 WSL2 Ubuntu 22.04.5 LTS；在 `/home/lenovo/OS/lab1` 编译、运行和调试。 |
| 2413921-程子涵 | WorkBuddy 桌面应用 | DeepSeek | Windows 下使用 WSL Ubuntu；在 WSL 以 `riscv64-unknown-elf-gcc` 编译，在 `qemu-system-riscv64` 中运行验证。 |

我在 WSL 的 `/home/yxqjrh/NKOS-lab5` 中执行对象编译和整合复验。图中记录的是我的环境：Ubuntu 26.04.1 LTS，WSL2 内核 `6.18.33.2-microsoft-standard-WSL2`（x86_64），SiFive RISC-V GCC 10.2.0，SiFive RISC-V GDB 10.1，QEMU 4.1.1。

![杨茜茹的 Lab5 WSL 实验环境](screenshots/yang-lab5-wsl-environment.png)

图　杨茜茹在 WSL 中核对 Lab5 使用的系统和工具版本。

我的环境为 Linux `6.6.87.2-microsoft-standard-WSL2`、`riscv64-unknown-elf-gcc 15.1.0`、RISC-V GDB `16.3.90.20250610-git`、QEMU `4.1.1`。以下新增的运行结果均来自这一环境，实验目录下的实际源码根目录是 `code/`。

【此处应放置截图：在项目根目录执行 `cat /etc/os-release`、`uname -srmo`、`riscv64-unknown-elf-gcc --version`、`riscv64-unknown-elf-gdb --version` 和 `qemu-system-riscv64 --version`，截取 Ubuntu、WSL2 内核及三项工具的版本输出。】

---

## 三、实验整体逻辑分析

### 3.1 本章节的逻辑主线

Lab4 的执行流主要在内核线程之间切换。Lab5 要先给一个进程准备用户地址空间和用户栈，再让它在 U 态执行；需要内核服务时，由 `ecall` 陷入 S 态。内核从 Trap 帧取得调用号和参数，选择对应服务，把结果写回帧，最后恢复现场。`fork` 让同一调用分出父子两条执行流，`exec` 换掉当前程序映像，`exit` 与 `wait` 分两步结束和回收进程。

### 3.2 功能的逐步实现

1. 我先迁移全队后续功能共用的物理内存、页表、启动、Trap、内核线程和调度实现，保留 Lab5 提供的进程树和用户返回相关接口。
2. 接通模块一的调用约定。用户库和内核分发在 `a0` 及 `a1`–`a5` 上对齐后，才能用同一入口验证 `getpid`、`fork`、`wait` 等服务。
3. 模块二负责装载和首次用户态返回，模块三负责用户地址空间复制和子进程登记。我的 `sys_exec()`、`sys_wait()`、`sys_fork()` 分别通过已有公开接口接到这些实现。
4. 我完成模块四的进程控制。当前进程先处理用户地址空间、留下退出码并切走，父进程之后才能回收 PCB 和内核栈。时钟和 `yield` 通过同一个调度标志让进程交出 CPU。

### 3.3 我负责部分的实现顺序

**记录人：** 2411824-于蕾

我负责的是“一个内核线程怎样变成能够执行、退出并被回收的用户进程”。A 提供的基线已经能创建内核线程，C 的 fork 路径负责申请子进程资源和登记进程关系，我在这两个接口之间接通程序装载和等待。

具体分为六步：先核对 PCB 和 `copy_thread()` 的初值，再补齐双向异常返回；随后实现 ELF 校验、段装载和用户栈，处理 exec 的旧地址空间替换，完成 wait 的阻塞和最终回收，最后把 `init_main()`、`user_main()` 与嵌入镜像连起来。这个顺序先确定了“恢复什么现场”，再准备对应的用户内存，最后让启动线程实际走到 `sret`。

---

## 四、实验内容与实现

### 功能模块：Lab2–4 前置代码迁移

**负责人：** 2412790-杨茜茹

#### 模块功能描述

**需要实现/修改的函数：**

```c
// code/kern/mm/default_pmm.c
static void best_init(void);
static void best_insert_free_block(struct Page *base, size_t n);
static void best_init_memmap(struct Page *base, size_t n);
static struct Page *best_alloc_pages(size_t n);
static void best_free_pages(struct Page *base, size_t n);
static size_t best_nr_free_pages(void);
extern const struct pmm_manager default_pmm_manager;

// code/kern/mm/pmm.c
static void page_init(void);
pte_t *get_pte(pde_t *pgdir, uintptr_t la, bool create);
int page_insert(pde_t *pgdir, struct Page *page, uintptr_t la, uint32_t perm);
void page_remove(pde_t *pgdir, uintptr_t la);
static void check_pgdir(void);
static void check_boot_pgdir(void);

// code/kern/trap/trap.c
void interrupt_handler(struct trapframe *tf);
void exception_handler(struct trapframe *tf);

// code/kern/process/proc.c
static struct proc_struct *alloc_proc(void);
int kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags);
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc);
static void copy_thread(struct proc_struct *proc, uintptr_t esp, struct trapframe *tf);
static int init_main(void *arg);
void proc_init(void);
void proc_run(struct proc_struct *proc);
void cpu_idle(void);
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf);

// code/kern/schedule/sched.c；switch_to 由 code/kern/process/switch.S 实现
void schedule(void);
void switch_to(struct context *from, struct context *to);
```

汇编还涉及 `code/kern/init/entry.S` 的 `kern_entry`、`boot_page_table_sv39`，以及 `code/kern/trap/trapentry.S` 的 `__alltraps`、`RESTORE_ALL`、`__trapret`。

**功能说明：**

我从组内 Lab4 `444c0c2` 取前序实现，按函数落到 Lab5 原始框架 `569be17`，迁移结果提交为 `6e9bc57`。此次把全队会用到的前置能力放进同一个基线，包括于蕾后续要用的线程初态和 Trap 恢复，以及程子涵做进程复制需要的页映射和引用计数。

- **物理内存与页表。** `page_init()` 读取 DTB 的 RAM 范围，初始化页描述符，并将描述符数组之后的完整空闲页登记给物理页管理器。沿用本组的 Best-Fit 策略，注册名仍是框架和评分脚本使用的 `default_pmm_manager`。映射创建和删除保留引用计数与 TLB 同步，`get_pte()` 用 `ptd_create()` 创建非叶项。原有页表检查按当前真实映射核对非叶项和启动大页。
- **启动和 Trap。** `entry.S` 开启分页时暂用恒等映射取指，跳到高地址后清除临时项。Trap 汇编继续用框架已有的 `SAVE_ALL` 保存现场；我迁入 Lab3 的调用 C 处理函数和寄存器恢复部分，给模块二的双向用户态返回留出同一帧布局。
- **内核线程和调度。** 把旧 PCB 初始化、内核线程初态、调度器和 `switch_to()` 接到 Lab5。临时的内核线程 `do_fork()` 使用 Lab5 已有的 `set_links()` 登记进程树，`copy_mm()` 此时仅支持旧的内核线程场景。`proc_run()` 在切换当前进程时更新 `satp` 并刷新 TLB。

#### 最终提示词

[前置迁移完整提示词](prompts.md#yang-prerequisites)。下方为同一份复现规格。

````markdown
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
````

#### 实现迭代过程

##### 第一次迭代

**问题解决策略：** 我先核对哪些内容能直接沿用，哪些要求按 Lab5 适配。页表检查要同时认识 4 KiB 用户页的非叶项和启动时的根级大页。进程树使用框架的 `set_links()`，这样登记子链时进程数只增加一次。首个用户进程的装载和用户 `fork` 留到对应模块接入再验证。

**最终结果：** 8 个迁移对象编译通过，提交 `6e9bc57` 已推到 `lab5_yang`。这次验证记录的是迁移对象的编译结果。

### 功能模块一：用户态系统调用

**负责人：** 2412790-杨茜茹

#### 模块功能描述

**需要实现/修改的函数：**

```c
// code/kern/trap/trap.c
void exception_handler(struct trapframe *tf);

// code/kern/syscall/syscall.c
void syscall(void);
static int sys_exit(uint64_t arg[]);
static int sys_fork(uint64_t arg[]);
static int sys_wait(uint64_t arg[]);
static int sys_exec(uint64_t arg[]);
static int sys_yield(uint64_t arg[]);
static int sys_kill(uint64_t arg[]);
static int sys_getpid(uint64_t arg[]);
static int sys_putc(uint64_t arg[]);
static int sys_pgdir(uint64_t arg[]);

// code/kern/mm/pmm.c
void print_pgdir(void);

// code/user/libs/syscall.c 和 syscall.h，另有 ulib.c/.h 的 exec()
static inline int syscall(uintptr_t num, uintptr_t arg0, uintptr_t arg1,
                          uintptr_t arg2, uintptr_t arg3, uintptr_t arg4);
int sys_exit(int64_t error_code);
int sys_fork(void);
int sys_wait(int64_t pid, int *store);
int sys_exec(const char *name, size_t len, const unsigned char *binary, size_t size);
int sys_yield(void);
int sys_kill(int64_t pid);
int sys_getpid(void);
int sys_putc(int64_t c);
int sys_pgdir(void);
int exec(const char *name, size_t len, const unsigned char *binary, size_t size);
```

**功能说明：**

我先从用户库和 `unistd.h` 核对调用约定。这个 Lab5 框架在 `a0` 放调用号，参数放 `a1`–`a5`，返回值仍放 `a0`。`exception_handler()` 确认是 U 态 `ecall` 后，先推进 `epc` 4 字节再分发。这样 `fork` 复制陷入帧时，子进程也从 `ecall` 的下一条指令开始；创建路径在子帧写入 0，父帧收到分发返回的子进程 PID。用户态其他同步异常在当前基础实现中记录现场并以 `-E_KILLED` 退出。

| 请求 | 我的处理 |
| --- | --- |
| `sys_exit`、`sys_yield`、`sys_kill` | 对接本人实现的三个 `do_*` 函数；`kill` 先检查 PID 的机器字位宽。 |
| `sys_fork` | 用当前陷入帧和保存的用户栈指针调用 `do_fork(0, ...)`。 |
| `sys_wait` | 退出码指针允许为空，非空时检查用户区间可写性，然后转发 `do_wait()`。 |
| `sys_exec` | 分别检查名称和 ELF 所在区间可读，再转发到 `do_execve()`。装载时要先处理这两份旧地址空间里的输入。 |
| `sys_getpid`、`sys_putc`、`sys_pgdir` | 返回当前 PID、输出低 8 位字符，或查询当前用户 VMA 的有效页并打印 `rwx` 权限。 |

`syscall()` 用完整机器字宽度检查编号，越界和空槽一律返回 `-E_INVAL`。用户库用固定参数和寄存器约束传值，内核将有符号返回值写回整个 `a0`。`print_pgdir()` 以 `create=0` 查表，查询过程不分配页表。

#### 最终提示词

[用户态系统调用完整提示词](prompts.md#yang-syscall)。下方为同一份复现规格。

````markdown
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
````

#### 实现迭代过程

##### 第一次迭代

**遇到的问题：** 对照框架时发现，原用户库的可变参数封装每次都读取五个参数，调用方有时并未传足。同时原汇编用 `sd` 把 `a0` 写入 `int ret`，寄存器和目标对象的宽度不一致。这两点来自源码核对。

**问题解决策略：** 在规格中明确每个参数槽的位置和宽度。用固定形参，未用的槽传 0，直接以 `a0` 读写操作数取回结果。分发表也按完整宽度检查编号，再检查表项是否为空。

##### 第二次迭代

**遇到的问题：** 在 WSL 完整构建进入 `bin/kernel` 链接时，`sys_exec()`、`sys_wait()` 分别报 `undefined reference to do_execve` 和 `undefined reference to do_wait`。

**最终结果：** 本人提交 `1d3fe34` 的相关对象已重新编译。宿主测试通过了 `ecall` 步长、编号边界和转发检查。上述两个符号由模块二提供，真实用户态 `exec`、`wait` 与整机运行留到联调。

### 功能模块二：第一个用户进程的创建与加载

**负责人：** 2411824-于蕾

#### 模块功能描述

**需要实现/修改的函数：**

```c
// code/kern/process/proc.c
static struct proc_struct *alloc_proc(void);
int kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags);
static void copy_thread(struct proc_struct *proc, uintptr_t esp,
                        struct trapframe *tf);
static int init_main(void *arg);
static int user_main(void *arg);
static int kernel_execve(const char *name, unsigned char *binary, size_t size);
int do_execve(const char *name, size_t len, unsigned char *binary, size_t size);
static int load_icode(unsigned char *binary, size_t size);
int do_wait(int pid, int *code_store);

// 本模块新增的文件内部辅助函数
static void icode_phdr(const unsigned char *binary, const struct elfhdr *elf,
                       size_t index, struct proghdr *ph);
static int validate_icode(const unsigned char *binary, size_t size);
static bool exec_mem_check(struct mm_struct *mm, uintptr_t addr,
                           size_t len, bool write);
static int wait_store_code(int *code_store, int exit_code);
```

汇编部分修改 `code/kern/trap/trapentry.S` 的 `RESTORE_ALL`，沿用已有 `SAVE_ALL`、`forkrets()` 和 `__trapret`。初始实现主要落在模块二的标记处，后续联调中涉及的 A/C 基础代码修正单独记录，不混入它们原有的功能说明。

**功能说明：**

**1. PCB 与首次调度现场。** 我核对了基线中的 `alloc_proc()` 和 `kernel_thread()`，保留原来已经正确的初始化。新 PCB 的状态是 `PROC_UNINIT`、PID 为 -1，尚未申请内核栈，也没有用户 mm；`pgdir` 初值为 `boot_pgdir_pa`。退出码、等待状态、亲属链及两个链表节点也要有确定初值。申请 PID、挂进程树和唤醒属于 `do_fork()`，不能在初始化时重复执行。

`kernel_thread()` 用清零的 trapframe 将函数和参数分别放入 `s0/s1`，入口设为 `kernel_thread_entry`。`SPP=1` 表示先回到 S 态，`SPIE=1`、`SIE=0` 保证现场恢复完成后再由 `sret` 恢复中断使能。`copy_thread()` 把这个模板复制到子进程自己的内核栈顶，并设置 `a0=0`。对于内核线程，保存的 sp 指向预留帧；对于用户 fork，sp 使用传入的用户栈指针。最后清零 `context`，让 `context.ra` 指向 `forkret`，`context.sp` 指向子帧。这里的 context 用于 `switch_to()`，完整寄存器现场仍放在 trapframe 中。

**2. 首个用户进程的启动链。**

```text
proc_init → kernel_thread(init_main) → init_main
          → kernel_thread(user_main) → user_main
          → KERNEL_EXECVE / KERNEL_EXECVE2 → kernel_execve
          → do_execve → load_icode
          → forkrets → __trapret → RESTORE_ALL → sret
          → 用户 _start → umain → main
```

`proc_init()` 已创建 PID 为 1 的 init，我在 `init_main()` 中继续创建 `user_main()`。普通构建选择 hello；定义 `TEST` 时使用 `KERNEL_EXECVE2(TEST, TESTSTART, TESTSIZE)`，因此 `build-testbss` 等构建目标能选中对应程序。`user_main()` 在 exec 成功后不再沿原内核线程调用链返回。

init 循环调用 `do_wait(0, NULL)`，直到没有子进程，既回收最初的用户进程，也接收父进程先退出后托管来的后代。收尾时检查只剩 idle/init、init 没有用户 mm 和子进程，再检查资源计数并进入 monitor。这样 init 不会沿原来的打印后返回路径调用 `do_exit()`，也就不会触发保护进程退出的 panic。

**3. ELF 校验与逐页装载。** 我把格式检查放进 `validate_icode()`。先检查完整文件头，再检查 program header 表的长度和范围，最后逐项检查 LOAD 段。表项通过 `memcpy()` 读入局部结构体，避免直接解引用可能未对齐的输入。偏移和长度的比较使用减法上界，保证加法、乘法和向上取整之前已经排除了溢出。

| 检查对象 | 我的约束 |
| --- | --- |
| 文件头 | magic、ELF64、小端、RISC-V、版本和可执行文件类型正确，头及表项长度匹配本工程定义。 |
| 文件区间 | program header 表完整，`p_filesz <= p_memsz`，`p_offset` 与 `p_filesz` 的区间不越过 size。 |
| 用户区间 | 段及其页对齐区间位于用户范围，不侵入保留的用户栈。 |
| 段重叠 | 本实现每个 LOAD 段建立独立 VMA；页对齐区间重叠时返回 `-E_INVAL_ELF`。 |
| 入口 | `e_entry` 落在可执行 LOAD 段的实际内存区间内。 |

校验后，`load_icode()` 先创建 mm 和页表根，按段建立 VMA，再申请用户物理页。每个新页先整页清零，然后只复制文件内容与该页的交集：

```c
copy_start = max(la, p_va);
copy_end   = min(la + PGSIZE, p_va + p_filesz);
```

上面是区间关系的写法，代码中用条件表达式计算，没有引入不存在的 `max/min` 接口。目标页内偏移是 `copy_start - la`，文件偏移是 `p_offset + copy_start - p_va`。这能处理段从页中间开始、文件尾和 BSS 共用一页，以及纯 BSS 段。`p_filesz` 后面的空间保持为零，不能继续从 ELF 文件里读取。

页权限按 ELF 的 R/W/X 转换，所有用户叶项带 `PTE_U`，可写页同时带 `PTE_R`；代码页、数据页和栈不统一设为 RWX。页面填充通过 `page2kva()` 完成，尚未启用的新用户虚拟地址不直接作为内核复制目标。

**4. 用户栈与新现场。** 用户栈 VMA 是 `[0x7ff00000, 0x80000000)`，带 `VM_READ | VM_WRITE | VM_STACK`。最低一页作为保护页不建立有效映射，其余 255 页预分配并清零。当前异常路径只有 COW 修复，没有普通匿名页按需分配，因此只创建栈 VMA 会使后续合法的栈访问也触发不可恢复缺页。

用户初始 sp 为 `USTACKTOP=0x80000000`，满足 16 字节对齐。新 trapframe 的 `epc` 来自 ELF 的 `e_entry`，清除 `SPP/SIE`、设置 `SPIE` 并保留 `SUM`。所有映射成功后才把新 mm 以引用计数 1 提交给 current，设置物理页表根地址，写 satp、刷新 TLB，并执行 `fence.i`。失败时保持新 mm 的引用计数为零，按 `exit_mmap → put_pgdir → mm_destroy` 回收。

**5. exec 的输入和旧地址空间。** 用户 exec 的名称与 ELF 都可能位于即将释放的旧 mm 中。我先在旧页表仍有效时检查 VMA 和每个用户叶映射，保存补零的名称，并用足量连续物理页暂存完整 ELF。名称最多保留 `PROC_NAME_LEN` 字节，不能对用户指针调用无界 strlen，也不能把短缓冲区直接交给会固定读取名称长度的 `set_proc_name()`。

预校验失败时，临时镜像释放，原 mm、进程名和现场保留。准备完成后，先切换到内核页表并刷新 TLB，再减少旧 mm 的引用；仍有 `CLONE_VM` 共享者时保留旧 mm，归零才回收。COW 页的物理引用由拆映射的接口维护。此后装载若失败，旧程序已经不存在，当前用户进程应退出；首次加载没有旧 mm，可以向 `user_main()` 返回错误。

用户 exec 更新现有的 trapframe，沿系统调用原返回路径进入新程序。首次加载则由 `kernel_execve()` 在成功后关中断，调用 `forkrets(current->tf)`。直接调用 `do_execve()` 再普通返回，只准备好了映像，还不能让 CPU 开始在 U 态取指。

**6. U/S 双向恢复。** `RESTORE_ALL` 根据保存的 `status.SPP` 分流。返回 U 态时，先把“trapframe 地址 + 帧大小”写入 `sscratch`，作为下一次用户陷入时的内核栈锚点；返回 S 态时显式把 `sscratch` 清零。恢复 CSR 和其他通用寄存器后，最后才从 x2 槽位恢复 sp。整个过程仍使用 `SAVE_ALL` 的 36 个机器字布局，不改 `epc`，也不替所有进程统一决定返回模式。

**7. wait 与最终回收。** 当前接口约定 `pid==0` 等待任意直接子进程，`pid>0` 等待指定子进程，负数返回 `-E_BAD_PROC`。查不到子进程直接返回；找到未退出的子进程时，在同一关中断区域完成扫描、设置 `PROC_SLEEPING/WT_CHILD` 和交给调度器，避免退出通知落在扫描与睡眠之间。恢复运行后先检查 `PF_EXITING`，再重新扫描。

僵尸子进程的用户 mm 已由 A 的 `do_exit()` 处理。我在写回退出码成功后，才调用 `unhash_proc()`、`remove_links()`、`put_kstack()` 和 `kfree()`。`remove_links()` 已减少进程总数，不能再次减一。输出指针错误时保留僵尸，允许之后用正确指针再等一次。

`wait_store_code()` 检查完整的 `sizeof(int)` 区间，包括跨页和栈保护页。对于合法可写 VMA 中被 COW 降权的页，先调用已有 `do_cow_pgfault()`，再通过用户虚拟地址写回；不能绕到物理页直接写。COW 分配失败返回 `-E_NO_MEM`，不提前吞掉子进程的退出状态。

#### 最终提示词

[模块二六项完整提示词](prompts.md#yu-module2) 按实现顺序保留了实际使用的函数签名、修改范围和各分支规格。我把一条大任务拆成六项，主要是为了让每一步都能说清入口、资源归属和失败后的状态。

| 任务 | Pre-Condition 的重点 | Post-Condition 与 Case 的重点 |
| --- | --- | --- |
| PCB 与首次运行上下文 | 堆和内核页表可用，copy_thread 的目标栈已分配。 | 未就绪 PCB 初值；分配失败不登记；内核/用户栈分流；子进程 a0 为零。 |
| U/S 恢复 | sp 指向有效帧，恢复期间中断关闭。 | U 态保存内核栈锚点，S 态清 sscratch；嵌套陷入及首次返回均适用。 |
| ELF 与用户栈 | 输入稳定可读，current 尚无用户 mm。 | 校验、跨页复制、BSS、权限、保护页；失败不提交，成功引用为 1。 |
| exec | current 和真实 trapframe 有效。 | 旧输入先暂存；共享 mm 只减引用；释放前失败保留原程序，释放后失败退出。 |
| wait | 亲属链与僵尸状态符合框架约定。 | 指定/任意子进程、无子进程、阻塞重试、kill 中断、可选输出、COW 和最终回收。 |
| 启动链 | 前五项已经接好，目标 ELF 已嵌入。 | 默认 hello 与 TEST 选择；init 循环回收；全部结束后驻留，不退出 init。 |

下面保留模块二整体接口的复现规格，详细到单个 Case 的提示词见上方链接。

````markdown
[PROMPT]

**任务**　在 code/kern/process/proc.c 完成 Lab5 模块二，在
code/kern/trap/trapentry.S 的 RESTORE_ALL 中补齐 U/S 双向异常恢复。
沿用 A 的前序基线及系统调用、退出接口，接通 C 的进程创建接口。

**操作要求**　必须修改工程中的实际文件。核对并保留已经正确的
alloc_proc、kernel_thread、copy_thread；新增缺失的装载、exec、wait
和启动函数。保留课程标记，把本人完成的 function2 标记署为 2411824。
初始实现限定在模块二和 RESTORE_ALL；跨模块问题另行定位、记录和修复，
不通过删检查、改评分标准或固定返回成功来完成验收。

**输出要求**　写入完整实现，说明实际改动和验证结果。每次只报告当前
已经验证到的层次，单个对象编译通过不能代替用户态执行成功。

[RELY]

- proc.h 的 PCB、context、parent/cptr/yptr/optr，及真实的四参数 do_execve。
- trap.h 的 pushregs 和 36 个机器字 trapframe；已有 forkrets 与 SAVE_ALL。
- setup_pgdir、put_pgdir、mm_create、mm_map、exit_mmap、mm_destroy。
- pgdir_alloc_page、page2kva、get_pte、page_insert、PADDR、lsatp、flush_tlb。
- ELF64 的 elfhdr/proghdr、用户范围、栈大小及 RISC-V 的 PTE/CSR 标志。
- A 已有 do_exit/sys_exec/sys_wait；C 已有 do_fork/copy_mm 和 COW 修复入口。
- user_mem_check/copy_to_user 不是任意缺页的安全探测器，仍需核对叶映射。
- 整合后的 kallocated 与 kmalloc_pages 用于 init 的真实资源守恒检查。

[GUARANTEE]

必须提供：alloc_proc、kernel_thread、copy_thread、init_main、user_main、
kernel_execve、do_execve、load_icode、do_wait 和 RESTORE_ALL。
文件内辅助接口为 icode_phdr、validate_icode、exec_mem_check、wait_store_code。
不改变原有 PCB/trapframe 布局、系统调用编号、do_execve/do_wait 公开签名。

[SPECIFICATION]

### PCB 与启动帧
Pre：kmalloc 和内核页表可用，目标内核栈已由 do_fork 分配。
Post：返回初值完整且未登记的 PCB；子帧独立，context 经 forkret 恢复。
Case：分配失败返回 NULL；esp=0 使用内核帧地址，否则继承用户 sp。
Requirements：不重复分配 PID、登记、唤醒或推进 epc；context 先清零。

### validate_icode / load_icode
Pre：输入完整可读；装载时 current->mm 为 NULL，当前使用内核页表。
Post：非法 ELF 返回 -E_INVAL_ELF；失败回收已建资源；成功提交 mm 和用户帧。
Case：非页对齐段按交集复制；纯 BSS 清零；零长段跳过；非法入口和重叠拒绝。
Requirements：先 VMA 后页；预分配可用栈；保护页不映射；不无条件设置 RWX。

### do_execve / kernel_execve
Pre：current 及其真实 trapframe 有效；区分用户输入和内核嵌入输入。
Post：成功换成新程序；释放旧 mm 前的失败保留原现场，释放后失败退出。
Case：用户 ELF 暂存足量页；内核稳定镜像可直接读取；共享 mm 只减少引用。
Requirements：输入先保存、切离页表后回收；首次成功经 forkrets 进入 sret。

### RESTORE_ALL
Pre：S 态、中断关闭、sp 指向现有布局的完整 trapframe。
Post：恢复 CSR/GPR，sscratch 与返回模式一致，sp 最后恢复。
Case：SPP=0 保存下一次陷入的内核栈锚点；SPP=1 清 sscratch。
Requirements：适用于嵌套异常与首次返回；不在宏中额外执行 sret 或推进 epc。

### do_wait
Pre：调用者有效，退出子进程的 mm 已由 do_exit 处理。
Post：成功回收一个子进程返回 0，无目标返回 -E_BAD_PROC。
Case：pid=0 任意子进程；pid>0 指定子进程；pid<0 拒绝；活子进程睡眠重查；
      PF_EXITING 进入退出；输出错误或 COW 分配失败不回收僵尸。
Requirements：写回后才摘除登记并释放栈/PCB；跨页检查；恢复原中断状态。

### init_main / user_main
Pre：前述接口可用，用户 ELF 按已有规则嵌入。
Post：用户程序实际运行，init 等到全部后代回收后继续驻留。
Case：默认 hello；定义 TEST 时使用对应镜像；exec 失败保留真实错误码。
Requirements：不硬编码 PID、不重复创建 init；资源检查真实通过后才打印 pass。
````

#### 实现迭代过程

##### 第一次迭代

**遇到的问题：** 基线已经有 PCB 和内核线程代码，但这只覆盖了 S 态线程的首次运行。即使 `proc.o` 编译通过，文件尾仍缺少 `do_execve()`、`load_icode()` 和 `do_wait()`，用户程序还没有启动入口。

**问题解决策略：** 我先确认已有字段初始化正确，补上 `copy_thread()` 的 context 显式清零，再分别处理双向恢复、装载、exec、wait 和启动链。对象编译作为接口检查，整机执行放在所有入口接通之后。

##### 第二次迭代

**遇到的问题：** 用户现场比内核线程多了一套栈。恢复时若仍只恢复寄存器而没有处理 `sscratch`，用户程序下一次 `ecall` 会在错误的栈上保存现场。ELF 段从页中间开始、BSS 跨页和栈 VMA 尚未实际分配也会分别造成内容错位、未清零或合法访问缺页。

**问题解决策略：** 我按 `SAVE_ALL` 的协议补齐 `RESTORE_ALL`，将用户 sp 和下一次内核栈地址分开；装载时逐页清零并按区间交集复制；把保护页之外的用户栈全部预分配。随后用 hello 验证首次返回，用 testbss 验证大块 BSS 读取和写入。

##### 第三次迭代

**遇到的问题：** 用户 exec 传入的数据仍属于旧地址空间；wait 输出位置可能落在 COW 页上。先释放旧 mm 再读取 ELF 会使用失效地址，直接写共享物理页又会破坏父子隔离。等待中被 kill 唤醒后，如果只重新找孩子，父进程还可能再次睡眠。

**问题解决策略：** exec 先保存名称和完整镜像，明确释放前后两类失败；wait 在实际写回时重查权限，处理涉及的 COW 页后再复制退出码，成功后才回收僵尸。等待循环每次先查 `PF_EXITING`。exit、badarg 和补充的跨页退出码测试验证了这些接口。

##### 第四次迭代

**遇到的问题：** 整合后出现 testbss 少两个空闲页、waitkill 第二次 fork 后的栈写缺页，以及 forktest 的末行通过但部分子进程没有正常输出。另有 SLOB 缓存造成的空闲页差异和 divzero 的编译器行为差异。

**问题解决策略：** 我沿页表回收和权限复制路径定位，再在临时副本验证修正。得到确认后修复了 `exit_range()` 的整个目录检查、`copy_range()` 的已有 COW 标记继承，以及分配器容量取整和真实统计。init 同时核对活跃堆字节与“物理空闲页 + 分配器持有页”，保留缓存的同时仍能发现对象或页表泄漏。RISC-V 用例适配和控制台输入修正也逐项记录在 [修复记录](fix-record.md)。

**最终结果：** 本次重新运行原评分入口得到 `130/130`，其中包含当前已修正的基础代码及 `divzero/badsegment` 用户程序；评分脚本和评分标准保持原样。补充回归中 waitkill、forktree、cowtest 均通过，forktest 的 32 个子进程输出也逐一核对，详见 5.5。

#### 思考题：用户程序何时进入内存

我把这个过程分成“ELF 文件随内核进入物理内存”和“ELF 段进入进程地址空间”两个时刻。

构建时，`tools/user.ld` 先把各用户程序链接成 `obj/__user_<name>.out`。链接内核时，Makefile 用 `--format=binary $(USER_BINS)` 把这些完整 ELF 当作二进制数据放进内核镜像，生成 `_binary_obj___user_<name>_out_start` 和 `_size` 等符号。此时只是生成磁盘上的镜像。启动 QEMU 后，`-device loader,file=bin/ucore.img,addr=0x80200000` 才把镜像内容装进模拟物理内存，用户 ELF 也随之驻留。

之后 init 创建 user_main，exec 选择其中一份镜像，`load_icode()` 才解析 LOAD 段、申请用户页并填入该进程的虚拟地址空间。用户程序从这里才具备对应的代码、数据和栈映射；完成 trapframe 设置并执行 `sret` 后才开始运行。`_size` 是链接器符号的数值，不是需要解引用的整数变量。

常用操作系统通常在 exec 时从文件系统找到可执行文件，建立文件支持的映射，并在缺页时按需调入所需页面，还可能处理共享库和动态链接。本实验没有完整的文件系统加载和普通匿名缺页分配路径，选择把程序预先嵌入镜像、执行时直接复制，可以把观察重点放在 ELF、地址空间、特权级和进程管理上。代价是所有嵌入 ELF 都占用内核镜像空间，程序集合也随镜像固定。


### 功能模块三：复制用户进程

**负责人：** 2413921-程子涵

#### 模块功能描述

**需要实现/修改的函数：**

```c
// code/kern/process/proc.c
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf);
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc);
static void put_mm(struct proc_struct *proc);          // 失败回滚辅助

// code/kern/mm/vmm.c
int dup_mmap(struct mm_struct *to, struct mm_struct *from);

// code/kern/mm/pmm.c
int copy_range(pde_t *to, pde_t *from, uintptr_t start, uintptr_t end, bool share);
```

**功能说明：**

模块三要回答的问题是"一个进程怎样变成两个"。`do_fork()` 管资源申请的先后顺序和失败回滚，`copy_mm()` 决定子进程拿到哪一类地址空间，`dup_mmap()` 与 `copy_range()` 把父进程的虚拟内存按"区间 → 页"两级复制过来。三层分工对应三种粒度：进程层管生命周期，地址空间层管 vma 元数据，页表层管物理页与映射。

- **进程层：申请顺序与可回退性。** 顺序固定为 PCB → 内核栈 → 地址空间 → 中断帧 → 登记，每一步失败只回滚已经成功的部分，撤销顺序与申请顺序相反。`proc->parent` 在 `copy_mm()` 之前设置，因为复制阶段打的诊断信息要靠它定位"是谁的孩子"——此时 pid 还没分配。`copy_thread()` 必须在地址空间就绪之后调用：它把父进程的陷入帧按值拷进子进程内核栈顶，并令子进程的 `tf->a0 = 0`、`tf->epc` 停在 `ecall` 的下一条指令，所以子进程从 `fork()` 的返回点继续执行，只是返回值不同。
- **登记临界区。** `get_pid()`、`hash_proc()`、`set_links()`、`wakeup_proc()` 压在同一段 `local_intr_save`/`local_intr_restore` 区间里。`get_pid()` 维护 `last_pid` 并在回绕到 1 前跳过已占用号，若放到临界区外，两个并发 `fork` 可能拿到同一个号，`hash_proc()` 的桶链表就会串。`set_links()` 内部会自己 `nr_process++` 并向父进程 `cptr` 链头和全局 `proc_list` 插入，所以调用处不能重复计数；`wakeup_proc()` 只改状态并入就绪队列，放在同一区间内，调度器就不会看到"已入队但 pid 还是初值"的半成品。
- **地址空间层：三种归属。** `copy_mm()` 按 `current->mm` 与 `clone_flags` 分流，三条路径的资源归属如下：

| 路径 | `proc->mm` | `proc->pgdir` | `mm_count` | 释放责任 |
| --- | --- | --- | --- | --- |
| 内核线程（`current->mm == NULL`） | `NULL` | `boot_pgdir_pa` | 不涉及 | 不占用用户地址空间，退出时无释放动作 |
| `CLONE_VM` | 父进程 `mm`（共享） | `PADDR(oldmm->pgdir)` | 加一 | 最后一个持有者执行 `exit_mmap` + `put_pgdir` + `mm_destroy` |
| 普通 `fork` | 新建 `mm`（独占） | `PADDR(mm->pgdir)` | 初始为一 | 子进程 `do_exit()` 里减到 0 时释放 |

`pgdir` 一律保存物理地址，因为 `proc_run()` 直接把它写进 `satp`，中间没有再做转换的机会；这一点和 `mm->pgdir` 保存虚拟地址不同，写错在切换进程时才暴露，表现为取指失败。

- **区间层：先 vma 后页。** `dup_mmap()` 按 `from->mmap_list` 顺序取 vma，`vma_create()` 复制后立刻 `insert_vma_struct()` 挂进子进程，再对整段调一次 `copy_range()`。顺序不能反：页先建、vma 后补的写法在页复制失败时无法回滚，因为调用方的 `exit_mmap()` 是按 vma 找页的，没有 vma 的页会永久泄漏。这也是第二次迭代专门改掉的地方。
- **页表层：逐页转换与边界跳转。** `copy_range()` 沿 `[start, end)` 逐页 `get_pte(from, va, 0)`。返回值 `NULL` 表示这一个二级页表整段未映射，直接 `start = ROUNDDOWN(start, PTSIZE) + PTSIZE` 跳过 4 MiB，避免在稀疏地址空间上逐页做四次查表。叶项有效时从源表项截出 `U/R/W/X/A/D` 硬件位作为 `perm`，深拷贝路径再 `alloc_page()` + `memcpy(PGSIZE)` + `page_insert()`。目标映射一律走 `page_insert()` 而不是直接写 `*ptep`，因为引用计数和 `sfence.vma` 都由它负责。
- **失败回收：三级逆序。** `copy_range()` 内部失败只 `free_page()` 刚分配的那一页并返回；`dup_mmap()` 失败由调用方 `exit_mmap()` → `put_pgdir()` → `mm_destroy()` 拆掉已建的一半；`do_fork()` 在登记阶段失败时多一条独有的边界——地址空间已经完整复制、但临界区内发现进程数已满，此时新增的 `put_mm()` 按 `mm_count` 判断是整份释放还是只减引用。没有 `put_mm()` 时这条路径会泄漏一整份 `mm` 和它的全部物理页。

**关键不变量：**

1. 子进程的 `mm` 在 `do_fork()` 返回前必须是"完整可用或完全不存在"，不存在"半复制"状态被挂到 PCB 上。
2. `mm_count` 与"持有该 `mm` 的进程数"严格相等；`copy_mm()` 的每条成功路径都对应一次之后必然发生的减一。
3. `proc->pgdir` 只在 `copy_mm()` 里被赋值，其它函数只读。
4. 复制期间父进程的 vma 链与页表保持稳定，由 `lock_mm()` 保证；父子 `mm` 不共用锁。

#### 最终提示词

[复制用户进程完整提示词](prompts.md#cheng-fork)。下方为同一份复现规格。

````markdown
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

**Requirements**　权限位只取硬件可见的 `U/R/W/X/A/D`，页表项里的软件位（如 COW 标记）不随页复制。目标映射一律走 `page_insert()`，由它维护引用计数和 TLB，不得直接写页表项。
````

#### 实现迭代过程

##### 第一次迭代

**问题解决策略：** 我先照 Lab4 的内核线程路径把 `do_fork()` 的顺序固定下来（PCB → 内核栈 → 地址空间 → 现场 → 登记），再往 `copy_mm()` 里加用户地址空间分支。初版只写了 `mm_create()`/`setup_pgdir()`/`dup_mmap()` 的主干，失败回滚只回收了内核栈和 PCB，漏掉了"地址空间已经复制但登记失败"这条路径。

**遇到的问题：** 内核线程路径下 `alloc_proc()` 把 `pgdir` 初始化为 `NULL`，如果 `copy_mm()` 不显式设成 `boot_pgdir_pa`，`proc_run()` 切 `satp` 时会写进非法值。另外这个工程的 `bool` 是 `typedef long long`，没有 `true`/`false` 常量，`copy_range()` 的 `share` 实参只能传 `1`/`0`。

**最终结果：** 补上 `put_mm()` 后，`do_fork()` 的四条失败路径都能回到干净状态；`copy_mm()` 三条路径各自设好 `mm` 与 `pgdir`。

##### 第二次迭代

**问题解决策略：** 早期版本的 `dup_mmap()` 是先按页复制再补 vma。改成一外层遍历 vma、每个区间调一次 `copy_range()`：vma 先建立，页复制失败时调用方的 `exit_mmap()` 才能按 vma 找到并回收这些页。

**最终结果：** `proc.c`、`vmm.c`、`pmm.c` 对象用 `zig cc` 编译通过，无新增警告。`forktest`/`forktree` 的整机运行依赖模块二的 `load_icode()`、U 态返回和 `do_wait()`，见 5.4。

##### 第三次迭代

**问题解决策略：** 前两版只把"成功路径"和"分配失败"走过一遍，剩下的边界是"地址空间复制成功、但登记阶段才发现进程数已满"。这条路径要构造 `nr_process` 恰好在 `MAX_PROCESS - 1` 的现场才会进入，平时跑不出来，所以我在宿主测试里直接把计数置到边界再调 `do_fork()`。

**遇到的问题：** 最初把上限判断只放在函数入口，认为 `set_links()` 之前的检查足以拦住超额。但 `set_links()` 自己会 `nr_process++`，入口检查通过并不等于登记后仍在限内；而且判断与写入不在同一临界区时，这两步之间可能被中断打断，计数已被别处的 `do_exit()` 改动。另外这条路径上地址空间已经完整复制，只回收内核栈和 PCB 会漏掉一整份 `mm`。

**最终结果：** 上限复查改到临界区内、`get_pid()` 之前，与 `hash_proc()`/`set_links()` 共享同一段不可中断区间；失败时新增的 `put_mm()` 先按 `mm_count` 处理地址空间，再走 `put_kstack()` 和 `kfree(proc)`。四条失败路径现在都能回到"没有这个进程"的状态。

### 功能模块四：退出、让出与终止

**负责人：** 2412790-杨茜茹

#### 模块功能描述

**需要实现/修改的函数：**

```c
// code/kern/process/proc.c
int do_exit(int error_code);
int do_yield(void);
int do_kill(int pid);

// code/kern/trap/trap.c：更新 IRQ_S_TIMER 分支
void interrupt_handler(struct trapframe *tf);
```

**功能说明：**

- **退出。** `do_exit()` 先保护 idle 和 init。若当前进程有用户 `mm`，先将页表切回 `boot_pgdir_pa`，刷新 TLB 并断开 `current->mm`。只有最后一个引用消失才先解除用户映射，再释放页表根和 `mm`。之后关中断写退出码、设为 `PROC_ZOMBIE`，唤醒正处于 `WT_CHILD` 等待的父进程。若还有子进程，则转交给 `initproc`，同时更新子链和两个兄弟方向。最后进入调度。子进程的 PCB 和仍在使用的内核栈留到 `do_wait()` 回收。
- **让出。** `do_yield()` 设置 `need_resched` 后返回。框架的 `trap()` 在返回 U 态前检查标志，由 `schedule()` 决定下一次运行谁。
- **终止。** `do_kill()` 在临界区查进程、检查状态并设置 `PF_EXITING`。对不可用目标返回 `-E_INVAL`，对已收到请求的进程返回 `-E_KILLED`。只有处于可中断等待的目标才立即唤醒，实际退出由相应检查点触发。时钟中断会重装计时并提出调度请求，给 `spin` 中不主动陷入系统调用的用户进程提供切换机会。

#### 最终提示词

[退出、让出与终止完整提示词](prompts.md#yang-process-control)。下方为同一份复现规格。

````markdown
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
````

#### 实现迭代过程

##### 第一次迭代

**问题解决策略：** 我从 `spin` 反查了调度时机。子进程的忙循环不会自己调用 `yield()`，所以将时钟重装和计数保留在中断路径，并设置 `need_resched`，实际切换沿用用户态返回前的检查。退出处理按用户地址空间处置、进程状态发布、最后回收这三个动作核对了顺序。

**最终结果：** `proc.c`、`trap.c` 对象重新编译成功；宿主测试检查了 `yield`、`kill` 的错误分支、可中断等待唤醒、孤儿转交、最后一个 `mm` 引用释放及共享 `mm` 保留。真正的 `exit` 与 `waitpid`、`spin`、`waitkill` 仍需用整合后的内核复验。

### Challenge：写时复制

**负责人：** 2413921-程子涵

`fork` 不再复制物理页，父子共享同一份只读映射，谁先写谁付复制成本。设计上要回答四个问题：怎么认出"这是 COW 页"、引用计数怎么记账、权限和 TLB 怎么保持一致、以及哪些情况不能当成 COW 处理。

#### 设计

**用什么标记 COW 页。** Sv39 的 bit 8–9 是 RSW，硬件不解释，`mmu.h` 原本就把这两位留作 `PTE_SOFT`。取 bit 8 作 `PTE_COW`（`0x100`），与 `V/R/W/X/U/G/A/D` 完全不重叠，`copy_range()` 复制权限位时也不带它。这样"共享且只读"和"本来就只读"在页表项上可以区分：代码段和常量区没有 `PTE_COW`，收到写请求就该按越权处理，而不是悄悄给一份可写副本。

**引用计数不变量。** 实现依赖三条：

1. `page_ref(page)` 等于**映射这一页的页表项数**。共享页在 `fork` 后为 2；`page_insert()` 增一、`page_remove()` 减一，`exit_mmap()` 逐页 `page_remove()` 就够，回收路径不需要为 COW 做任何特殊处理。
2. 带 `PTE_COW` 的页若 `page_ref == 1`，说明共享方已经退出，此时不必复制，把写权限直接还回去。
3. `page_ref > 1` 时，任何进程都不能拿到带 `PTE_W` 的映射。

**权限与 TLB。** 降权必须父子两侧都做——只降一侧，另一侧仍能直接写入，写隔离立刻失效。降权用 `perm = (perm & ~(PTE_W | PTE_D)) | PTE_COW` 重建表项，同时清 `PTE_D`，因为脏位代表"私有可写且已被写过"，共享只读页不该带。每次改页表项都要同步 TLB：原地改 `*ptep` 的地方显式 `tlb_invalidate()`，走 `page_insert()` 的地方由它内部的 `sfence.vma` 负责。否则旧的可写映射可能还留在 TLB 里，写缺页根本不会发生。

**RISC‑V 的 R/W 约束。** 硬件要求 `W=1` 时 `R=1`，所以 `ref==1` 就地恢复写权限时是 `*ptep | PTE_R | PTE_W`，不能只置 `W`。

**降权失败也能自愈。** 先降父进程再降子进程。中途 `page_insert()` 失败时，父页处于"带 `PTE_COW` 且 `page_ref == 1`"的状态，下一次写缺页正好命中 `ref==1` 分支就地恢复写权限，不会把父进程永久锁成只读。

#### 关键路径

建立共享（`copy_range()` 的 `share=1` 分支）：

```c
const uint32_t perm_mask = PTE_U | PTE_R | PTE_W | PTE_X | PTE_A | PTE_D;
uint32_t perm = *ptep & perm_mask;          // 只取硬件位，软件位不随页复制

if (perm & PTE_W) {                          // 只有原本可写的页才降权
    perm = (perm & ~(PTE_W | PTE_D)) | PTE_COW;
    page_insert(from, page, start, perm);    // 父：原地降权，引用仍为 1
}
page_insert(to, page, start, perm);          // 子：建立共享，引用加到 2
```

处理写缺页（`do_cow_pgfault()`，省略了返回值的错误分支）：

```c
if (mm == NULL || mm->pgdir == NULL)              return -E_INVAL;
if (!USER_ACCESS(addr, addr + 1))                 return -E_INVAL;
vma = find_vma(mm, addr);
if (vma == NULL || !(vma->vm_flags & VM_WRITE))   return -E_INVAL;  // 越权，不是 COW
la   = ROUNDDOWN(addr, PGSIZE);
ptep = get_pte(mm->pgdir, la, 0);
if (ptep == NULL || !(*ptep & PTE_V)
    || !(*ptep & PTE_COW) || (*ptep & PTE_W))     return -E_INVAL;  // 不是本函数的事

page = pte2page(*ptep);
if (page_ref(page) == 1) {                        // 共享方已退出
    *ptep = (*ptep | PTE_R | PTE_W) & ~(PTE_COW | PTE_D);
    tlb_invalidate(mm->pgdir, la);                // 原地改表项，必须自己刷 TLB
    ++pgfault_num;
    return 0;                                     // 不分配、不复制
}
npage = alloc_page();                             // 以下为 ref > 1
memcpy(page2kva(npage), page2kva(page), PGSIZE);
perm = (*ptep & (PTE_U | PTE_X)) | PTE_R | PTE_W;
page_insert(mm->pgdir, npage, la, perm);          // 摘旧映射：共享页引用减一
++pgfault_num;
return 0;
```

两段代码合起来正好回答开头那四个问题：`PTE_COW` 解决"怎么认"，`page_ref` 与 `page_insert()` 的成对调用解决"怎么记账"，降权两侧同步加 `tlb_invalidate()`/`sfence.vma` 解决"怎么保持一致"，三段前置校验（地址、vma、表项）解决"哪些不能当 COW"。

#### 状态转换

| 状态 | 父 PTE | 子 PTE | 原页 `page_ref` | 触发条件与处理 |
| --- | --- | --- | --- | --- |
| S0 私有可写 | `R\|W\|U` | 不存在 | 1 | `fork` 之前的普通用户页 |
| S1 只读共享 | `R\|U\|COW` | `R\|U\|COW` | 2 | `copy_range(share=1)` 两侧降权 |
| S2 子进程已复制 | `R\|U\|COW` | `R\|W\|U` | 1 | 子进程写缺页，`ref>1` 分支分配新页 |
| S3 父进程已复制 | `R\|W\|U` | — | 父独占 | 父进程写缺页，子已退出时走 `ref==1`，不复制 |
| S4 一方退出 | 不变 | 撤销 | 减一 | `exit_mmap()` → `page_remove()` |

只读页（代码段、常量区）不进入 S1：`copy_range()` 只对原本带 `PTE_W` 的页降权，其余保持原权限父子共读，因此它们的写请求始终是越权，不会被 COW 逻辑吞掉。

#### 边界情况

| 场景 | 期望行为 | 依据 |
| --- | --- | --- |
| `fork` 后父子都不写 | 不发生任何页复制，只有页表项变成两份 | `copy_range()` 只建映射，不分配页 |
| 父先写、子后写 | 父复制后原页引用降到 1，子再写走 `ref==1` 就地恢复 | 复制时 `page_insert()` 摘掉父的旧映射 |
| 子先退出、父后写 | 子 `exit_mmap()` 逐页 `page_remove()` 后引用归 1，父不必复制 | 回收路径不为 COW 特判 |
| 同一页连续写多次 | 第一次复制，之后直接命中可写映射，`pgfault_num` 只加一 | 新页 `perm` 带 `PTE_W` |
| 一次 `memset` 跨 3 页 | 每页各触发一次独立缺页 | 写保护粒度是页，不是区间 |
| 写代码段或常量区 | `vma` 无 `VM_WRITE`，`do_cow_pgfault()` 返回 `-E_INVAL`，按越权处理 | 只读页从未打 `PTE_COW` |
| `waitpid(&code)` 写回退出码 | S 态写缺页同样交给 `do_cow_pgfault()` | `copy_to_user()` 会写共享页 |
| `fork` 后再 `fork`（孙进程） | 同一页被三方共享，`page_ref == 3`；任一方写后各自持有独立页 | `page_insert()` 每次都累加引用 |
| 内核线程（`CLONE_VM`） | 不进入 `copy_range()`，页表仍是内核页表，没有 COW 语义 | 用户 `fork` 传 `clone_flags = 0` |

#### 与 Dirty COW 的关系

CVE-2016-5195 的成因是在 `get_user_pages()` 处理只读私有映射的 `FOLL_WRITE` 请求时，反复重试把 `PTE_W` 直接写进了已经共享的页表项，绕过了 COW 的复制判定，于是用户能改到本不该改的只读文件映射。本实验没有 page cache、没有文件映射、也没有 `get_user_pages()`，结构上不具备那条路径。但两者防的是同一件事：**写权限必须由"这一页是否被多方共享"决定，而不能由调用者的写意图决定。** 本实现在 `do_cow_pgfault()` 里先查引用计数再决定复制还是原地恢复，并且让 `copy_to_user()` 这种"内核代表用户写"的 S 态路径也走同一判断，就是为了不留"某条路径能绕过共享检查"的口子。

适用边界也要说清楚：写保护只在**页粒度**成立，同一页内的不同变量无法各自 COW，写一个字节就会复制整页；`mmap` 共享映射、大页和 DMA 缓冲都不在本实现的覆盖范围；`ref==1` 的就地恢复依赖"引用计数严格等于映射数"，一旦某条路径漏了 `page_remove()`，这里就会误判成独占并改出脏数据。

#### 成本与取舍

COW 不是"免费"，它把成本从 `fork` 挪到了第一次写。把两条路径的开销拆开看：

| 环节 | 深拷贝（任务四的基础版） | 写时复制（本任务） |
| --- | --- | --- |
| `fork` 时每页 | `alloc_page()` + `memcpy(4 KiB)` + `page_insert()` | `page_insert()` 两次（父降权、子建映射） |
| `fork` 时的页表 | 需要为目标新建二、三级页表项 | 同样需要，页表本身不能共享 |
| 父页权限 | 不变 | 变成只读带 `PTE_COW`，多一次 TLB 失效 |
| 第一次写某页 | 直接写入，无额外陷入 | 一次写缺页陷入 + `alloc_page()` + 整页 `memcpy` |
| 子进程只读不写 | 白白复制了整份地址空间 | 零复制，物理页数不增长 |
| 子进程立刻 `exec` | 复制的页全部丢弃 | 只丢弃页表，物理页从未复制 |

由此得到的取舍是：`fork` 的成本从"与地址空间大小成正比"降到"与页表大小成正比"，但有写入倾向的进程会在一段时间内连续触发缺页，把成本补回来。用户 `fork` 之后往往紧接着 `exec`（本实验的 `forktest`、`forktree` 就是"复制后立刻替换映像"或"复制后少量写"的形态），这正是 COW 获益最大的场景。本任务没有做页表共享和反向映射，`ref==1` 的判定完全依赖"引用计数等于映射数"这一条不变量，宁可多复制一次也不做模糊判断。

上表是结构上的对比，本阶段**没有实测数据**：`fork` 耗时与缺页次数要等整机可运行后，用 `forktest` 连做 32 次 `fork` 的耗时与 `pgfault_num` 增量一起记录，定稿时补进 5.4。

#### 测试用例

| 用例 | 覆盖点 | 预期 |
| --- | --- | --- |
| `make run-nox-cowtest` | 继承可见性、写私有化、写隔离、跨 3 页写入 | 子进程 `value=2222`、父进程 `value=1111`，`cowtest pass.` |
| `make run-nox-forktest` | 连续 `fork` 32 次、父子返回值、`wait` 回收 | 32 行 `I am child n`，最后 `forktest pass.` |
| `make run-nox-forktree` | 多层 `fork`、进程树登记、调度 | 打印 1+2+4+8 个进程的路径串，无 panic |
| 写代码段 | 只读区没有 `PTE_COW` | 打印现场后进程被 `-E_KILLED` 结束，内核不崩 |
| `waitpid(&code)` 写回 | 退出码写回时该页仍是共享页 | 内核写缺页被正确私有化，退出码正确 |

`cowtest` 是本次新增的用户程序，放在 `code/user/` 下，构建时被自动扫描进 `USER_BINS`，不需要改 Makefile。

#### 实现迭代过程

##### 第一次迭代

**问题解决策略：** 最初只在用户态分支接 COW，认为写缺页只可能来自用户程序。

**遇到的问题：** `copy_to_user()` 在 S 态写共享页时同样会触发写缺页，当时的代码把它当成内核缺页打印现场，用户程序的 `waitpid` 退出码写回直接失败。另外 `ref==1` 分支一开始只置了 `PTE_W`，RISC‑V 要求 `W=1` 时 `R=1`，硬件报权限错误。

**最终结果：** S 态写缺页在 `current->mm != NULL` 时也交给 `do_cow_pgfault()`，其余内核缺页保持原诊断路径；`ref==1` 分支改为 `| PTE_R | PTE_W`。三处改动都落在 `vmm.c` 和 `trap.c` 内，没有动 `page_insert()` 和 `exit_mmap()` 的语义。

##### 第二次迭代

**问题解决策略：** 第一版的降权是对区间内所有有效页统一改 `perm`，不分原本是否可写。

**遇到的问题：** 这样代码段和常量区也会带上 `PTE_COW`。当前它们在 vma 里没有 `VM_WRITE`，越权写会被前置校验拦住；但只要有别的模块把某个段错标成 `VM_WRITE`，越权写就会掉进 `do_cow_pgfault()` 变成"悄悄给一份可写副本"，错误被吞掉且很难查。第二个隐患是降权失败的处理：如果只降了父进程、`page_insert(to, ...)` 就失败，父进程会一直停在只读状态。

**最终结果：** 降权条件收紧为 `perm & PTE_W`，只读页父子共读、不打标记；降权顺序定为先父后子，中途失败时父页停在"带 `PTE_COW` 且 `page_ref == 1`"，下一次写缺页正好命中 `ref==1` 分支就地恢复写权限，失败也能自愈。另外把 `++pgfault_num` 放在两条成功分支里，便于用计数核对"同一页只复制一次"。

#### 最终提示词

[COW Challenge 完整提示词](prompts.md#cheng-cow)。下方为同一份复现规格。

````markdown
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
````

### 分支任务：双重 GDB 观察系统调用与返回

**负责人：** 2412790-杨茜茹、2411824-于蕾、2413921-程子涵

整合后共同完成。杨茜茹负责核对用户调用号、参数、`epc` 前移和 `a0` 返回值；于蕾负责归纳首次进入用户态及 `sret`，程子涵核对运行证据。于蕾把实际调试记录和 QEMU/TCG 的观察并入本节。

#### 首次进入用户态与系统调用返回

**记录人：** 2411824-于蕾

我先在客体 GDB 中核对自己负责的返回路径，再对照本机 QEMU 4.1.1 源码看模拟器如何处理这两条指令。调试目标选 hello，第一次进入用户态和后续 `getpid()` 都能在同一进程中观察。

`make gdb` 默认只加载 `bin/kernel`。用户 ELF 作为内核数据嵌入后，它自己的调试信息不会自动成为内核符号表的一部分，所以进入 U 态前需要单独执行 `add-symbol-file obj/__user_hello.out`。我先保留内核 `syscall` 的地址，再加载用户符号，避免内核和用户库中同名的 syscall 混淆。

两个终端的启动命令为：

```bash
# 终端一，在项目根目录执行；后续地址以本次编译的反汇编为准
make -C code build-hello
make -C code debug

# 终端二
make -C code gdb
```

在 GDB 中，我先排除返回 S 态的内核线程现场，只停在 PID 2 的第一次用户返回：

```gdb
set pagination off
set $kernel_syscall = (void *)syscall
break __trapret
condition 1 current->pid == 2 && (((struct trapframe *)$sp)->status & 0x100) == 0
continue
p current->pid
p/x ((struct trapframe *)$sp)->epc
p/x ((struct trapframe *)$sp)->gpr.sp
p/x ((struct trapframe *)$sp)->status
p current->mm->mm_count
disable 1
break kern/trap/trapentry.S:136
continue
info registers pc sp sstatus sepc sscratch satp
si
info registers pc sp
```

`136` 是当前文件中 `sret` 所在行。若汇编文件行号发生变化，我会用 `disassemble __trapret` 找到实际的 `sret` 再设置断点。此处的 sp 已经恢复为用户栈，不再是 trapframe 基址，因此只能在进入 `RESTORE_ALL` 前按帧布局读取字段。

| 观察位置 | 本次实际值 | 对应含义 |
| --- | --- | --- |
| 第一次用户帧 | PID 2，`mm_count=1` | 过渡线程已经获得新用户地址空间。 |
| 保存的入口和栈 | `epc=0x800020`，`sp=0x80000000` | 来自 ELF 入口和 USTACKTOP。 |
| 保存的状态 | `status=0x8000000000046020` | SPP 为 0、SPIE 为 1，恢复中途 SIE 为 0；高位 SD 不参与目标模式判断。 |
| 执行首个 sret 前 | `sepc=0x800020`，`sscratch=0xffffffffc04b8000` | 保存了下一次进入内核使用的栈地址。该地址是这次分配的结果，不写进实现。 |
| 执行首个 sret 后 | `pc=0x800020`，`sp=0x80000000` | CPU 从用户入口开始，随后能执行用户库和 main。 |

【此处应放置截图：按上述两个终端的命令启动 hello 调试，在 GDB 读取首次用户 trapframe，并停在 `sret` 前后执行寄存器查看，截取 PID 2、`mm_count=1`、入口 `0x800020`、用户栈 `0x80000000`、非零内核栈锚点及单步后 PC 到用户入口的输出。】

接着观察一次 getpid。当前 hello 的 `sys_getpid()` 中，`ecall` 位于 `0x800092`，下一条指令在 `0x800096`。这个地址可在另一个终端用 `riscv64-unknown-elf-objdump -d --disassemble=sys_getpid code/obj/__user_hello.out` 核对，不把它作为不同版本都固定不变的地址。

```gdb
disable 2
add-symbol-file obj/__user_hello.out
break *0x800092
continue
info registers pc sp a0 a1 a2 a3 a4 a5
si
info registers pc sepc scause
disable 3
break *$kernel_syscall
continue
p/x current->tf->epc
p current->tf->gpr.a0
disable 4
enable 2
continue
info registers pc sp sepc a0 sscratch
si
info registers pc sp a0
```

这次在 ecall 前看到 `a0=0x12`，即 `SYS_getpid=18`；进入内核后 `scause=8`，保存的 `sepc=0x800092`。到内核分发处，帧中的 epc 已是 `0x800096`。返回前 a0 为 2，sret 后 PC 为 `0x800096`、a0 仍为 2，与用户得到自己的 PID 一致。

调试时有两个细节容易误判。第一，单步 ecall 后，本次 GDB 停在 `__alltraps+4`，入口的第一次 `csrrw sp, sscratch, sp` 已经执行，sscratch 此时是刚保存下来的用户 sp。解释栈地址时要同时看 PC，不能把它当成尚未交换寄存器的瞬间。第二，在 U 态停止后读取部分 S 态 CSR 得到 `remote failure reply '14'`；我把 CSR 检查放到 sret 前的 S 态断点，返回后检查 PC、sp、a0 和后续输出，没有把远程寄存器读取失败当作恢复过程失败。

##### 杨茜茹的 `getpid` 往返复验

我在共享提交 `cc7a239` 的临时源码副本中构建 `hello`，用 SiFive RISC-V GDB 10.1 连接 QEMU 4.1.1。`ecall` 和 `sret` 的断点用本次编译的反汇编定位。

| 停止位置 | 本次实际结果 |
| --- | --- |
| 用户态 `ecall` 前 | `pc=0x800096`，`a0=18`，对应 `SYS_getpid`。 |
| 进入 `__alltraps` 后 | `sepc=0x800096`，`scause=8`，对应来自用户态的 `ecall`。 |
| 进入内核 `syscall()` | `current->tf->epc=0x80009a`，已经前移 4 字节。 |
| 单步执行 `sret` 后 | `pc=0x80009a`，`a0=2`，用户程序收到自己的 PID。 |

![杨茜茹观察 getpid 的 ecall 与内核分发](screenshots/yang-getpid-ecall.png)

图　执行 `ecall` 前检查调用号，陷入后读取 `sepc` 和 `scause`，在内核分发入口核对保存的 `epc`。

![杨茜茹观察 getpid 的 sret 与用户态返回值](screenshots/yang-getpid-sret.png)

图　在 `sret` 停止并单步，确认返回到 `ecall` 的下一条指令，`a0` 为 2。

#### QEMU 源码与宿主侧观察

我阅读的是本机 `/home/lenovo/qemu-4.1.1/target/riscv/` 下的源码。这个版本中，ecall 和 sret 分别经过下列路径：

| 阶段 | 源码位置 | 我核对的处理 |
| --- | --- | --- |
| ecall 翻译 | `insn_trans/trans_privileged.inc.c` 的 `trans_ecall()` | 生成异常处理代码，结束当前翻译块。 |
| 生成异常调用 | `translate.c` 的 `generate_exception()` | 保存客体 PC，生成 `helper_raise_exception` 的调用。 |
| ecall 执行 | `op_helper.c` 的 `helper_raise_exception()`、`riscv_raise_exception()` | 设置 `exception_index` 并退出当前 CPU 执行循环。 |
| 陷入 S 态 | `cpu_helper.c` 的 `riscv_cpu_do_interrupt()` | 根据原特权级修正 ecall 原因，检查委托，保存 sepc/scause，更新 SIE/SPIE/SPP，并把 PC 指向 stvec。 |
| sret 翻译 | `insn_trans/trans_privileged.inc.c` 的 `trans_sret()` | 生成 `helper_sret` 调用，结束当前翻译块。 |
| sret 执行 | `op_helper.c` 的 `helper_sret()` | 检查执行权限、读取 sepc 和 SPP、按 SPIE 恢复中断使能、改变特权级并返回目标 PC。 |

源码中的 `trans_*` 处理的是翻译阶段，`helper_*` 是生成后的代码在运行时调用的函数。TCG 将 RISC-V 客体指令翻译成宿主指令并缓存为翻译块，因此重复执行某条指令时，翻译函数的断点不一定再次触发；观察实际特权级切换应重点看运行期 helper。

上次实验关注的虚拟地址到物理地址转换属于 guest 地址空间的解释，和指令翻译有不同的输入输出。但被执行的访存指令同样经过 TCG，生成的宿主代码再结合软件 TLB/SoftMMU 完成访存。因此两次实验都涉及动态翻译，观察点分别落在访存地址解释与异常/返回语义上。

当前已经保留的是客体单步记录和源码核对。宿主侧需要能调试 x86-64 的 GDB；我当前 PATH 中只有 RISC-V 交叉 GDB，执行 `set architecture i386:x86-64` 会提示不支持。源码目录里的 `riscv64-softmmu/qemu-system-riscv64` 带 debug_info，而 `/usr/local/bin` 下安装的 QEMU 没有符号。全组补录宿主侧画面时应使用前者，下面保留操作位置，不把尚未取得的宿主断点画面写成已有结果。

宿主终端在 `code/` 下运行：

```gdb
gdb /home/lenovo/qemu-4.1.1/riscv64-softmmu/qemu-system-riscv64
set args -machine virt -nographic -bios default -device loader,file=bin/ucore.img,addr=0x80200000 -S -gdb tcp::1234
run
```

客体 GDB 仍加载 `bin/kernel` 和 hello 的符号。让客体停在 ecall 或 sret 前，再在宿主 GDB 按 Ctrl+C 设置对应断点，继续宿主，最后在客体执行 `si`：

```gdb
# ecall 的运行期观察点
break helper_raise_exception
break riscv_cpu_do_interrupt

# 客体停在 sret 前，再设置此断点，避免被更早的返回过程打断
break helper_sret
continue
```

ecall 需要核对原 `env->priv`、异常编号、委托路径及新的 PC；sret 需要核对 `env->sepc`、`env->mstatus` 的 SPP/SPIE/SIE 和调用后的 `env->priv`。翻译期则可在上述 `trans_ecall/trans_sret` 的源码行设置断点，同时检查本次执行是否命中了已有翻译块。

【此处应放置截图：在具备 x86-64 GDB 的环境按本节命令启动带符号的 QEMU；客体分别停在 ecall、sret 前，宿主命中 `helper_raise_exception`、`riscv_cpu_do_interrupt`、`helper_sret`，截取原特权级、sepc、状态位和切换后的特权级，并与客体 PC/返回值画面对照。此项补录宿主侧断点画面。】

---

<a id="verification"></a>

## 五、测试与验证

### 5.1 前置迁移与 RISC‑V 对象编译

`6e9bc57` 的迁移验收在仓库根目录执行：

```bash
make -C code \
  obj/kern/mm/default_pmm.o obj/kern/mm/pmm.o \
  obj/kern/init/entry.o obj/kern/trap/trap.o \
  obj/kern/trap/trapentry.o obj/kern/process/switch.o \
  obj/kern/schedule/sched.o obj/kern/process/proc.o
```

8 个对象通过。对后来提交到 `1d3fe34` 的功能源码，在正确的 WSL 工作区做了强制重编：

```bash
make -B -j1 -C code \
  obj/kern/trap/trap.o obj/kern/syscall/syscall.o \
  obj/kern/mm/pmm.o obj/kern/process/proc.o \
  obj/user/libs/syscall.o obj/user/libs/ulib.o
```

终端输出包含 6 条对应的 `+ cc` 记录，命令成功返回。


### 5.2 独立宿主测试

我用宿主 GCC 检验内核侧的分发、Trap 分支和进程控制函数。测试输入由陷入帧和模拟 PCB 构造，`do_fork()`、`do_wait()`、`do_execve()`、`schedule()`、页表切换等依赖用测试替身记录参数和调用顺序。5 组检查全部通过。

| 场景 | 检查内容 |
| --- | --- |
| 1. Trap 入口和分发 | `epc` 从 `0x1000` 到 `0x1004`，`getpid`、`putc`、`pgdir`，非法编号和带高位编号，`fork` 收到已推进的帧及用户栈。 |
| 2. 用户参数 | `wait` 输出地址为空、合法及不合法时的分支，PID 位宽检查；`exec` 的读取权限和四参数转发。 |
| 3. 让出、终止和时钟 | `need_resched`、无效 PID、重复终止、可中断和不可中断等待、计时重装和 `epc` 保持。 |
| 4. 退出与孤儿托管 | 退出码、最后一个 `mm` 引用的释放顺序、父进程唤醒和亲属链重挂。 |
| 5. 共享地址空间及保护进程 | 还有引用时保留 `mm`；用户非 `ecall` 异常走退出；idle 和 init 触发保护。 |

该测试没有执行 RV64 用户库的 `ecall` 或真实 `sret`，`pgdir` 场景检查的是分发调用，真实页表输出待 QEMU 验证。

### 5.3 个人阶段的完整构建

```bash
make -j1 -C code > /tmp/lab5-yang-1d3fe34-build.log 2>&1
printf 'make 退出码：%s\n' "$?"
tail -n 30 /tmp/lab5-yang-1d3fe34-build.log
```

在 `1d3fe34` 上，构建编译了内核和用户程序，执行到 `+ ld bin/kernel` 后因 `do_execve` 和 `do_wait` 未定义停止，退出码为 2。`user/testbss.c` 越界写的编译警告对应其测试异常路径，实际停止点是内核链接。此提交还没有 QEMU 串口结果或课程评分。


上面的链接错误只出现在个人阶段。共享分支已接上 `do_execve()` 和 `do_wait()`，我在整合版上的实际结果见 5.6。



### 5.4 模块三与 COW 的编译验证与用例

本模块的验证分两层：Windows 侧用 `zig cc` 做对象级交叉编译，先把"能不能编过"、头文件依赖和结构体字段这类问题暴露出来；整机构建与 QEMU 运行在 WSL Ubuntu 中用 `make -C code` 完成，流程与 5.3 一致。两层分开是因为对象级编译只能证明语法与接口对得上，证明不了链接和运行时行为。

第一层的命令，目标三元组和编译参数与 Makefile 保持一致：

```bash
zig cc -target riscv64-freestanding -mcmodel=medany -O2 -std=gnu99 \
  -Wno-unused -fno-builtin -nostdinc \
  -Ilibs -Ikern/debug -Ikern/driver -Ikern/trap -Ikern/mm -Ikern/libs \
  -Ikern/sync -Ikern/fs -Ikern/process -Ikern/schedule -Ikern/syscall \
  -fno-stack-protector -ffunction-sections -fdata-sections -c <源文件> -o <目标>
```

本人改动文件逐个复核：

| 文件 | 改动内容 | 结果 |
| --- | --- | --- |
| `code/kern/mm/vmm.c` | `dup_mmap()`、`do_cow_pgfault()` | 编译通过，无新增警告 |
| `code/kern/mm/pmm.c` | `copy_range()` 的深拷贝与共享两条路径 | 编译通过，无新增警告 |
| `code/kern/process/proc.c` | `do_fork()`、`copy_mm()`、`put_mm()` | 编译通过，无新增警告 |
| `code/kern/trap/trap.c` | `exception_handler()` 的用户态与内核态写缺页分支 | 编译通过，无新增警告 |
| `code/kern/mm/mmu.h` | `PTE_COW` 定义 | 编译通过 |
| `code/user/cowtest.c` | 新增验收程序 | 编译通过 |

全量统计：

| 范围 | 数量 | 结果 |
| --- | --- | --- |
| `code/kern/` 全部 `.c` | 19 | 全部通过 |
| `code/user/*.c` | 16 | 全部通过，含新增的 `cowtest.c` |
| `code/user/libs/*.c` | 5 | 全部通过 |

顺带发现一个基线遗留问题：`code/kern/mm/kmalloc.c` 的 `__slob_free_pages(unsigned long kva)` 把整型直接传给 `kva2page(void *)`，GCC 只告警而 Clang 视为 error。这属 Lab2 迁移代码，本人未改动。

第二层是整机，命令按 5.3 的顺序执行：

```bash
make -C code                       # 完整构建，停在链接阶段
make -C code run-nox-forktest      # 连续 fork 与 wait 回收
make -C code run-nox-forktree      # 多层 fork 与进程树
make -C code run-nox-cowtest       # COW 写隔离与继承可见性
make -C code grade                 # 课程评分脚本
```

本分支与 5.3 记录的 `1d3fe34` 同因：基线里 `do_execve()`、`do_wait()`、`load_icode()` 尚未定义，`trapentry.S` 的 `RESTORE_ALL` 也没有补返回 U 态所需的 `sscratch` 恢复，所以 `+ ld bin/kernel` 会停在 `undefined reference`，用户程序无法被装载，QEMU 里也就跑不到 `fork` 分支。这些属于模块二的交付范围，本模块不越权实现。合入模块二后的验收结果如下，本轮真实输出已贴在第五章：

| 待验证项 | 观察点 | 状态 |
| --- | --- | --- |
| 整机构建通过 | `+ ld bin/kernel` 成功，无 `undefined reference` | 通过，内核已成功加载并运行 `cowtest`，见下方截图 |
| `forktest` | 32 行 `I am child n` 顺序合理，末行 `forktest pass.` | 通过，八组回归实测输出见 5.5 |
| `forktree` | 1+2+4+8 个进程的路径串完整，无 panic | 通过，八组回归实测输出见 5.5 |
| `cowtest` | 子进程 `value=2222`、父进程 `value=1111`，`cowtest pass.` | 通过，见下方截图 |
| COW 生效证据 | 写缺页次数 `pgfault_num` 随写操作增长；不写的进程不增长 | 写隔离通过，见下方截图；`pgfault_num` 增量需由 `print_pgdir` 输出，本次截图未覆盖 |
| 越权写代码段 | 打印现场后进程被 `-E_KILLED` 结束，内核不崩 | 通过，补充回归记录见 `fix-record.md` |
| 引用计数配对 | 反复 `fork`/`exit` 后 `nr_free_pages` 回到初值 | 通过，`init check memory pass.` 见下方截图及 5.5 |

用例设计说明：`cowtest` 用 `fork` 前的 `shared_value` 和填满 3 页的 `buffer` 做三件事——继承可见（子进程读到父值）、写私有化（子进程整页 `memset` 后逐字节读回）、写隔离（父进程 `waitpid` 后原值未变）。3 页是刻意选的：1 页只能验证"复制了"，3 页能验证跨页循环、`PTSIZE` 跳转分支和每页各触发一次缺页。

整合后执行 `make -C code run-nox-cowtest` 的实际输出如下：

```text
kernel_execve: pid = 2, name = "cowtest".
cowtest: child value=2222, first byte=0x5a
cowtest: parent value=1111, first byte=0x00
cowtest pass.
all user-mode processes have quit.
init check memory pass.
```

![cowtest 写隔离与继承可见性验证](screenshots/cowtest-write-isolation.png)

截图同时保留了内存与页表自检、内核加载 `cowtest`、子进程写入后的 `value=2222`/`first byte=0x5a`、父进程未被改写的 `value=1111`/`first byte=0x00`、`cowtest pass.`、全部用户进程退出以及 `init check memory pass.`。

<a id="yu-verification"></a>

### 5.5 模块二及最终整合验证

**记录人：** 2411824-于蕾

5.1—5.4 保留了组员在各自分支的阶段证据。下面记录我补齐模块二后，在当前整合版本上的结果。构建和评分脚本没有改动；本次版本包含修复记录列出的页表、COW、分配器及用户用例适配，`130/130` 对应这一版实际代码。

#### 完整构建、默认程序和 ELF

```bash
make -C code
make -C code qemu
```

完整构建已越过此前缺少 `do_execve/do_wait` 的链接阶段，能生成 `bin/kernel` 和 `bin/ucore.img`。默认 hello 的关键输出为：

```text
kernel_execve: pid = 2, name = "hello".
Hello world!!.
I am process 2.
hello pass.
all user-mode processes have quit.
init check memory pass.
```

进入 monitor 后输入 help 能列出命令，按 Ctrl+A、松开后按 X 能正常退出。之后周期出现的 `100 ticks` 是原时钟路径每累计 100 次中断的输出，用户进程结束后内核仍在运行。


#### BSS、退出和等待

切换测试程序时，先构建对应目标，再执行 qemu。每次结束后退出 QEMU，再执行下一组：

```bash
make -C code build-testbss
make -C code qemu

make -C code build-exit
make -C code qemu

make -C code build-badarg
make -C code qemu

make -C code build-waitkill
make -C code qemu
```

| 程序 | 本次检查 | 实际结果 |
| --- | --- | --- |
| `testbss` | 4 MiB BSS 初始为零、写入后可读回，最后的越界写由异常路径处理。 | 出现 `Making sure bss works right...`、`testbss may pass.`，最终用户进程退出、资源检查通过。 |
| `exit` | 子进程退出码、父进程等待、重复等待失败。 | 出现 `waitpid ... ok.` 和 `exit pass.`。 |
| `badarg` | 非法 PID、非法退出码地址失败后仍能正常等待同一子进程。 | 出现 `fork ok.` 和 `badarg pass.`。 |
| `waitkill` | 父进程等待时被 kill，中断等待后退出，子进程被 init 托管并回收。 | 出现 `kill parent ok.`、`kill child1 ok.`，最终资源检查通过。 |

testbss 的最后一次越界写会打印故障现场，属于它主动检查的异常路径；构建时相应数组越界警告也保留。waitkill 的期望是等待中的父进程退出，不能把它原代码末尾不可达的 panic 当作通过标志。


#### 课程评分和补充回归

本次为报告重新执行了：

```bash
make -C code grade GRADE_TMP=/tmp/lab5-report-grade
```

13 个程序的 `check result` 和 `check output` 均为 OK，最终输出 `Total Score: 130/130`，make 成功返回。`GRADE_TMP` 只指定临时测试目录，不改变评分项目与标准。基础注入检查中的 `Process Create`、`Syscall`、`Process Control` 也全部通过。

`divzero.c` 原来的 C 除零表达式已改为明确的 RISC-V `divw` 并检查 -1；`badsegment.c` 改为 U 态访问 S 态 CSR。报告中的成绩包含这两项用例适配，原评分脚本未改。


对评分以外的用例，我继续使用当前工程已有的构建和运行入口，每组结束后退出 QEMU 再切换：

```bash
make -C code build-waitkill
make -C code qemu

make -C code build-forktree
make -C code qemu

make -C code build-cowtest
make -C code qemu
```

本次核对的八组程序是 hello、testbss、divzero、badsegment、waitkill、forktest、forktree、cowtest，预期输出、进程回收和内存检查均通过。联调时还在临时源码副本中检查过容量取整边界、真正耗尽物理页后的分配回滚、部分 VMA 清理、连续 COW 复制、COW 页深拷贝及原只读页保护，记录保留在 `/tmp/lab5-all-fixes-regression-final/`。当时使用的补充脚本未保留在当前仓库中，因此本节给出的复验命令全部使用现有构建目标。

对模块二而言，我主要核对 waitkill 的等待中断、forktest 中 32 个子进程逐一运行和回收，以及 cowtest 中子进程写入后父进程数据保留。cowtest 实际输出的子值为 2222、父值为 1111，末行为 `cowtest pass.`；它同时依赖 C 的 COW 处理和我的启动、等待、回收接口。


#### exec 输入和退出码写回的补充检查

联调时我还在临时副本中构造了用户 exec：无效 ELF 和溢出的表偏移应返回错误并保留当前程序；成功替换的镜像长度为 9001 字节，目标程序通过系统调用退出为 77，父进程等待到相同退出码。另将退出码输出放在跨两页的位置，核对 COW 私有化和写回，分配不足时核对 exec 的退出及父进程继续运行。

这些临时用例的输出分别包含 `B wait cross-page/COW and invalid exec: PASS`、`B staged user exec (9001 bytes): PASS` 和 `B exec out-of-memory exit and parent survival: PASS`。其中，读取无效输入失败与释放旧地址空间后装载失败采用不同处理，检查的是原进程和父进程的实际去向，而非只看 exec 的一个返回值。

【此处应放置截图：在保留本轮临时验证文件的环境执行 `cat /tmp/lab5-b-oom-bmodule.log`，截取上述三条 B 模块补充检查 PASS 和最后的内存检查通过；该文件来自联调临时副本，不是原课程评分用例。】

### 5.6 杨茜茹整合复验

**记录人：** 2412790-杨茜茹

2026-12-01，我在 WSL 用 RISC-V GCC 10.2.0 和 QEMU 4.1.1 复验共享提交 `a31520b`。COW 版用该提交的源码直接构建；普通 `fork` 对照只在临时副本中将 `dup_mmap()` 对 `copy_range()` 的 `share` 参数从 1 改成 0。两版均执行工程原有的 `make grade`，然后独立启动指定 QEMU 用例查看串口输出。

| 验证 | 实际结果 |
| --- | --- |
| 普通 `fork` 与 COW 的课程评分 | 两版均为 `130/130`，`divzero`、`exit`、`yield`、`spin` 和 `forktest` 的 `check result`、`check output` 均通过。 |
| 普通 `fork` 的独立 `forktest` | 编号 0–31 均有完整输出，随后出现 `forktest pass.`、用户进程退出和内存检查通过。 |
| COW 的独立 `forktest` | 出现 `forktest pass.`、`all user-mode processes have quit.` 和 `init check memory pass.`。串口有 31 行完整的子进程输出，编号 24 的一行被编号 23 和 22 的输出打断，见下文。脚本的完整行检查显示 `FAIL`。 |
| COW 的 `waitkill` | 两次终止请求均成功，出现 `kill parent ok.`、`kill child1 ok.`；用户进程退出后通过内存检查。 |
| COW 的 `cowtest` | 子进程读回 `2222`，父进程仍为 `1111`；`cowtest pass.` 和内存检查均出现。 |

COW 的 `forktest` 串口原文中，编号 24 的输出被拆成了两段：

```text
I am chI am child 23
I am child 22
ild 24
forktest pass.
all user-mode processes have quit.
init check memory pass.
```

我核对了用户库，`cprintf()` 经 `cputch()` 逐字符调用 `sys_putc()`，字符之间可以发生调度。这次串口记录显示子进程的输出交错，内核仍跑完了等待并通过内存检查。原评分结果与这项独立脚本的完整行检查分别保留。

![普通 fork 与 COW 两版的课程评分](screenshots/yang-retest-a31520b-grade.png)

图　普通 `fork` 和 COW 两版的 `forktest` 均通过原评分检查，两版总分均为 `130/130`。

![COW 版 forktest 串口与内存检查](screenshots/yang-retest-a31520b-forktest.png)

图　编号 24 的字符被其他子进程输出插开。随后 `forktest` 完成，全部用户进程退出，内存检查通过。

---

## 六、实验总结与收获

### 对操作系统的理解

| 本实验知识点 | 与操作系统原理的对应 |
| --- | --- |
| 从 `ecall` 到内核分发 | 特权级转换是硬件提供的入口，调用约定由操作系统定义。处理器借助 CSR 和 Trap 保存返回位置，内核用帧中的寄存器解释编号、参数与结果。 |
| `exit`／`wait` 分两步回收 | 用户地址空间和代表进程身份、退出码的 PCB 生命周期不同。退出者仍占用当前内核栈，要先切走，由等待者在安全时机完成最后回收。 |
| `yield`、时钟中断与调度 | 设置 `need_resched` 表达调度意图。可运行状态、何时真正切换和切换到谁，分别由进程状态、检查点和调度算法决定。 |
| 地址空间引用与切换 | `mm_count` 管理地址空间共享者的生命周期，物理页引用计数管理实际页。释放最后一份 `mm` 前要切离它的页表，避免仍从待回收页表取地址转换。 |

本阶段的实现和验收没有涉及多核调度中的跨核抢占，也没有测量真实工作负载下的调度公平性。全组知识点汇总和双重 GDB 的运行观察待最终记录合入。

### 模块二的实现体会

**记录人：** 2411824-于蕾

我最开始把“装入程序”和“开始执行”放在一起理解，接上首次返回后才把两件事分清。ELF 页和用户栈都正确，只能说明进程映像已经准备好；CPU 是否进入 U 态，还取决于真实 trapframe、sscratch、sp 和 sret。GDB 中看到 `sepc=0x800020`，单步后 PC 才真正到 `0x800020`，这一步把代码中的状态设置和实际执行接了起来。

exec 和 wait 的共同点是资源处理有明确的先后界限。exec 的输入在旧地址空间中，必须先保存；wait 的输出可能失败，必须先写回再回收。把这些顺序写进规格后，错误分支的返回值和资源归属就容易检查得多。后面联调发现的 COW 和页表问题也说明，打印一行 pass 的证据不够，我还需要看每个子进程是否运行、另一侧的数据是否保持，以及资源计数能否解释清楚。

| 实验中的具体实现 | 对应原理 | 本实验中的范围 |
| --- | --- | --- |
| ELF LOAD 段、文件长度与 BSS | 可执行文件装载和进程映像建立 | 从嵌入镜像复制，尚未覆盖动态链接和文件支持的按需调页。 |
| SPP/SPIE、sscratch 与两套栈 | 特权级切换和上下文保存 | 使用 RISC-V U/S 模式，内核与用户通过 trapframe 衔接。 |
| mm_count 与物理页引用 | 共享资源生命周期 | mm 的共享者和映射某页的引用分别计数，exec/exit 减少自己的引用。 |
| 僵尸态、睡眠唤醒和退出码 | 进程同步与分阶段回收 | wait 使用亲属链和关中断临界区，避免丢失唤醒。 |
| 栈保护页、用户权限检查 | 地址空间隔离和受控内核访问 | 检查用户范围、VMA、PTE 与 COW 写权限，不接受任意用户指针。 |
| 活跃堆占用与物理页归属 | 内存分配和资源核算 | 允许分配器缓存，仍验证 PCB/VMA、用户页与页表得到正确处理。 |

OS 原理中还有本次没有对应实现的内容：多核条件下的锁与内存序、跨核 TLB shootdown、文件系统 exec 与动态链接、普通缺页按需调入和换页策略、公平性更强的调度算法，以及完整的文件描述符和信号语义。当前单核关中断临界区能满足实验中的状态更新，但不能直接替代多核同步。

在提示词使用上，我把接口、前置条件和失败后的状态先写清，再逐个核对生成代码。第一次只看到对象编译成功时，还不能解释首个用户进程为什么没有运行；后来把 ELF 内容、页表、trapframe、硬件返回四层分开验证，排查才有了具体落点。最终报告也分别保留分支阶段结果和整合后的实测，便于对照每次修改解决了什么问题。

### 模块三与写时复制的体会

**地址空间的"所有权"有三种形态，而回收路径只有一条。** 内核线程没有用户地址空间，`CLONE_VM` 是元数据共享，普通 `fork` 是独占，COW 是"名义独占、物理共享"。看起来要写四套清理逻辑，实际只需要一条不变量：物理页的引用计数等于映射它的页表项数。`copy_range()` 用 `page_insert()` 建映射、`do_cow_pgfault()` 也用 `page_insert()` 换映射、`exit_mmap()` 用 `page_remove()` 拆映射，三个动作自动把计数调整正确，回收路径因此不需要为 COW 写任何特判。这一点比多加一个标志位重要得多——每加一条"特殊情况特殊处理"，就多一处可能漏掉的分支。

**延迟复制把错误从"立刻崩"变成"下次写才崩"。** 深拷贝版本里，如果 `copy_range()` 漏了某页，子进程一访问就是空映射，现场立刻能定位。COW 版本里，漏了降权不会报错，而是悄悄共享；漏了 `PTE_COW` 也不报错，而是写的时候直接改到共享页。这类错误只有写隔离用例才能发现，`cowtest` 里"父进程校验原值未变"那一行不是补充，而是唯一的证据。这也说明为什么 COW 的验收必须包含"写后检查另一侧"，只打印自己的值会全部通过。

**改页表就必须管 TLB。** 页表项和 TLB 是两份状态，`sfence.vma` 是唯一的同步手段。走 `page_insert()` 的地方由它内部负责，原地改 `*ptep` 的地方（`ref==1` 分支）必须自己 `tlb_invalidate()`。少一次刷新，表现是"代码看起来对、行为随机对"：旧的可写映射可能还留在 TLB 里，写缺页根本不触发，于是共享页被直接改掉，而且只在特定调度顺序下复现。

**失败路径占了一半工作量。** 模块三的四条失败路径（进程数满、PCB 或内核栈失败、地址空间复制失败、登记阶段失败）和 COW 的三处异常（父页降权失败、`page_insert()` 失败、分配新页失败）加起来，代码量与成功路径相当。写的时候才体会到"回滚顺序必须与申请顺序相反"不是口号：`exit_mmap()` 依赖 vma 存在，所以 vma 必须先于页建立；`mm_destroy()` 依赖页表还在，所以 `put_pgdir()` 必须在它之前。顺序错一步，回滚路径本身就会崩。

### AI 协作开发的经验

我先把寄存器 ABI、源码路径和已经存在的函数列进提示词，再对照生成代码检查参数位置和返回值宽度。原用户库的可变参数读取和 `sd` 的宽度问题都是从代码里核对出来的。测试时先看当前阶段能验证到哪一层：对象编译成功后，整机仍可能在链接阶段缺接口。把源码判断、宿主结果和真实运行日志分开，合并后才能知道还要补哪一项验证。
