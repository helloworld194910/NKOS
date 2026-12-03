# 操作系统实验报告

本报告按 [实验报告模板](../ref/实验报告模板.md) 组织，实验内容依据 [Lab5 手册](../ref/lab5.txt)，实现与结果结合当前代码、组员记录及保留截图说明。

## 实验基本信息

| 项目 | 内容 |
| --- | --- |
| **实验名称** | Lab5：用户进程管理 |
| **小组成员** | 2412790-杨茜茹、2411824-于蕾、2413921-程子涵 |
| **完成日期** | 2026-12-03 |

### 小组分工

| 成员 | 代码实现与验证 | 报告分工 |
| --- | --- | --- |
| 2412790-杨茜茹（A） | 迁移 Lab2–4 的共用代码；完成模块一系统调用和模块四退出、让出与终止；负责代码整合、普通 fork 与 COW 两版回归，以及退出、调度用例复验。 | 编写前序迁移、模块一和模块四；记录最终评分与 getpid 调试结果。 |
| 2411824-于蕾（B） | 完成模块二的首次用户进程启动、ELF 装载、exec、wait 和 U/S 双向恢复；与 A/C 联验等待、退出及 COW 写回。 | 编写模块二、ELF 加载时机思考题，整理双重 GDB 记录并负责全篇定稿。 |
| 2413921-程子涵（C） | 完成模块三进程复制及 COW Challenge；验证父子返回值、共享页权限、引用计数和失败回收。 | 编写模块三、COW 设计、状态转换及测试分析，协助核对调试证据。 |

分工依据为 [三人分工文档](../ref/Lab5_三人分工.md)。共同修改的 `proc.c`、`trap.c` 按函数和任务标记交接，整合时共同核对 `mm` 引用、退出码和陷入帧约定。

---

## 一、实验目的

1. 理解首个用户进程的创建过程，能够从 ELF 装载、用户页表、两套栈和陷入帧解释 CPU 如何首次进入 U 态。
2. 实现从用户库 `ecall` 到内核分发、再经 `sret` 返回的系统调用框架，核对参数、返回值和用户指针检查。
3. 掌握 `fork`、`exec`、`exit`、`wait` 的配合关系，以及主动让出、时钟调度和终止请求如何影响进程状态。
4. 实现 COW，理解逻辑地址空间独立与物理页共享如何共存，并通过写隔离、只读保护和回收检查验证正确性。
5. 学习用规格约束 AI 生成代码，用编译、QEMU 运行和 GDB 调试逐层核对实现。

---

## 二、实验环境

| 成员 | AI 编程工具 | 底层模型 | 备注 |
| --- | --- | --- | --- |
| 2412790-杨茜茹 | Codex 桌面应用 | GPT-6.1 Sol | Windows 下使用 VS Code 和 WSL Ubuntu；在 WSL 以 `riscv64-unknown-elf-gcc` 编译。 |
| 2411824-于蕾 | Codex | GPT-6 | Windows 下使用 WSL2 Ubuntu 22.04.5 LTS。 |
| 2413921-程子涵 | WorkBuddy 桌面应用 | DeepSeek | Windows 下使用 WSL Ubuntu；在 WSL 以 `riscv64-unknown-elf-gcc` 编译，在 `qemu-system-riscv64` 中运行验证。 |

---

## 三、实验整体逻辑分析

### 3.1 本章节的逻辑主线

Lab4 已经能创建内核线程并在它们之间切换，但所有线程都在 S 态执行。Lab5 围绕用户进程管理继续解决三个问题：怎样让一个程序在受限制的 U 态运行，怎样让它通过受控入口获得内核服务，以及怎样在创建、执行和结束过程中维护进程与内存资源。

首先，用户程序需要独立的 `mm`、VMA、页表和用户栈，内核还要为它保留内核栈及上下文。ELF 装载完成后，CPU 仍在执行内核代码；只有恢复入口、用户栈和特权级状态，再执行 `sret`，程序才真正开始在 U 态取指。首次启动借用的是异常返回机制，因此可以构造好陷入帧后直接进入 `forkrets → __trapret`，不必先人为触发一次异常。

程序开始运行后，用户库把调用号放入 `a0`，参数放入 `a1`–`a5`，通过 `ecall` 进入内核。硬件保存返回位置与原因，汇编切换栈并保存寄存器，C 代码再解释请求和更新进程资源。普通调用将结果写回 `a0` 后继续原程序；`fork` 为父子准备不同返回值；`exec` 将返回现场改为新程序入口；`exit` 则让当前执行流结束，不再返回用户态。

进程结束还需要等待者参与。退出者先释放自己的用户地址空间引用，保存退出码并进入僵尸态；父进程在 `wait` 中取得退出码，最后释放子进程的内核栈和 PCB。这样既能保留退出结果，也避免进程在仍使用自身内核栈时把栈释放。COW 在这一生命周期上进一步延迟物理页复制：父子保留各自的地址空间描述和页表，暂时共享数据页，发生合法写入时才分离。

```text
启动：内核初始化 → idle/init → user_main → ELF 装载 → 构造用户现场 → sret → 用户程序
服务：用户库 → ecall → 保存现场与切栈 → syscall → 内核服务 → 恢复现场 → sret
管理：fork 创建子进程 → 独立执行或 exec 换程序 → exit 留下退出状态 → wait 最终回收
```

这三条路径共用 PCB、`mm` 和陷入帧。理解它们的联系，才能解释为什么一次系统调用返回值正确，仍不足以证明页表、进程树和资源回收都正确。

### 3.2 功能的逐步实现

报告按照手册的模块顺序说明实现。开发时，首个用户进程、fork 和退出等待存在相互依赖，因此先约定接口、分别编译，再合并验证；不能把模块编号直接当成彼此完全独立的开发顺序。

1. **迁移 Lab2–4 的基础能力。** 先补齐物理页分配、Sv39 页表、Trap、PCB、内核线程、调度和上下文切换。装载、复制和回收都会调用这些接口；若页表插入或撤销本身有误，上层即使实现正确也无法可靠运行。Lab3 的返回宏还要在模块二中扩充为 U/S 双向恢复。
2. **模块一先统一系统调用入口。** 核对用户库与内核的调用号、参数位置和 RV64 位宽，在 U 态 `ecall` 分支推进 `epc` 并接上分发表。这样后续 `fork`、`exec`、`wait` 等功能就有统一入口，非法编号和用户指针也能在明确的位置检查。此时底层 `do_*` 尚未全部实现，入口对象编译通过不代表整机已经能链接运行。
3. **模块二建立首个可运行的用户进程。** 在已有内核线程创建路径上，依次准备 PCB/首次上下文、U/S 恢复、ELF 与用户栈、exec 输入处理，再把 `init_main` 和 `user_main` 接起来。这个顺序是因为 `sret` 要使用已完成的陷入帧，而构造用户帧之前必须先有合法的程序入口、页表和用户栈。`do_wait()` 同属模块二，需要与模块四共同约定退出状态和唤醒方式。
4. **模块三完成普通 fork。** 在首个用户进程能够执行后，复制它的 VMA、用户页和寄存器现场，为子进程建立独立内核栈与 PCB，再登记 PID 和亲属链。系统调用入口已推进 `epc`，子帧只需设置 `a0=0`，父进程得到子 PID。先验证深拷贝，可以把执行现场或进程登记错误与后续 COW 错误分开定位。
5. **模块四与 wait 共同完成结束和调度。** `do_exit()` 释放用户地址空间引用、发布僵尸状态并唤醒等待者；`do_wait()` 写回退出码后回收栈和 PCB。父进程提前退出时将子进程转交 init。`yield` 和时钟中断设置 `need_resched`，在返回用户态前触发调度；`kill` 设置退出标志，并唤醒可中断等待。只有这部分接好，fork 用例才能完整结束而不遗留资源。
6. **最后引入 COW，再做整合回归和调试。** 保留普通 fork 的进程创建逻辑，把页复制替换为只读共享，并在写缺页时复制或恢复独占页权限。随后复查重复 fork、内核写回、exec 和退出，因为它们都会改变共享页的引用与权限。最终结合课程评分、`cowtest` 和 GDB 的 `ecall/sret` 观察验证各模块的配合。

### 3.3 模块之间需要对齐的约定

| 连接位置 | 共同约定 | 不一致时的表现 |
| --- | --- | --- |
| 用户库与内核分发 | `a0` 为调用号及返回值，`a1`–`a5` 为参数；指针按 RV64 机器字传递。 | 调错服务、参数截断，或负错误码返回异常。 |
| 系统调用入口与 fork | `ecall` 入口只推进一次 `epc`，子帧继承该地址并将 `a0` 设为 0。 | 子进程重复执行 fork，或父子无法区分返回值。 |
| 装载与异常返回 | 用户入口、栈和 SPP/SPIE 正确；返回 U 态前设置 `sscratch`，最后恢复 sp。 | 程序装入但没有开始执行，或下一次陷入使用错误的栈。 |
| fork/COW 与 exec/exit | `mm_count` 统计共享同一 `mm` 的进程引用，`Page.ref` 统计用户物理页映射引用。 | 提前释放共享页、重复释放，或退出后泄漏。 |
| exit、wait 与 kill | 僵尸保留退出码和栈/PCB；写回成功后才回收；等待被唤醒后重新检查退出标志和子进程状态。 | 丢失唤醒、回收后无法重试写回，或被终止的进程再次睡眠。 |

这些约定也是联调检查的顺序：先核对执行入口和现场，再核对数据与权限，最后核对退出后的资源归属。

---

## 四、实验内容与实现

本章按实验手册的四个功能模块、COW Challenge 和调试分支任务展开。完整提示词集中保存在 [prompt.md](prompt.md)，各模块下保留对应规格；提示词中的基线和未完成依赖描述属于当时的开发阶段，最终运行结果统一见第五章。实现说明以当前代码为准。

### 前置工作：迁移 Lab2–4 的共用代码

**负责人：** 2412790-杨茜茹

Lab5 需要继续使用前序实验的内存、中断和内核线程能力，不能只填写本章新增的系统调用函数。我们先迁入物理页分配与页表操作、异常入口、内核线程创建、轮转调度及 `switch_to()` 上下文切换，形成提交 `6e9bc57` 的共同基线。迁移时保留 Lab5 已有的进程亲属链和公开接口，再由各模块补充本章语义。

| 基础能力 | 本章中的用途 | 需要继续核对的地方 |
| --- | --- | --- |
| 物理页与页表操作 | ELF 装载申请页面，fork 建立映射，exit/exec 撤销映射。 | 引用计数、分配失败回滚，以及同页权限更新后的 TLB 刷新。 |
| Trap 保存与恢复 | 系统调用、时钟和 COW 缺页共用异常入口。 | U/S 两种来源的栈协议；返回宏的扩充在模块二完成。 |
| PCB、内核线程与切换 | idle/init 启动、过渡线程创建、子进程首次调度。 | `context` 与完整陷入帧职责不同，用户栈不能代替内核切换栈。 |
| 调度与临界区 | 选择可运行进程，协调创建登记、等待睡眠和退出唤醒。 | 当前为单核模型，关中断区必须恢复原中断状态。 |

迁移阶段先做对象编译和接口检查。已有页表专项记录还覆盖同页重插、共享页替换、最后引用释放和分配失败回滚，验证范围见第五章。后续整合仍发现并修正了跨 VMA 的页表回收和分配器问题，说明基础接口通过局部检查后，还需要接受用户进程生命周期的验证。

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

我先从用户库和 `unistd.h` 核对调用约定。这个 Lab5 框架在 `a0` 放调用号，参数放 `a1`–`a5`，返回值仍放 `a0`。`exception_handler()` 确认是 U 态 `ecall` 后，先推进 `epc` 4 字节再分发。这样 `fork` 复制陷入帧时，子进程也从 `ecall` 的下一条指令开始；创建路径在子帧写入 0，父帧收到分发返回的子进程 PID。基础版将其他用户同步异常记录后以 `-E_KILLED` 结束进程；整合 COW 后，合法的写时复制缺页先尝试修复，成功时保留 `epc`，让触发写入的指令重新执行。

| 请求 | 我的处理 |
| --- | --- |
| `sys_exit`、`sys_yield`、`sys_kill` | 对接本人实现的三个 `do_*` 函数；`kill` 先检查 PID 的机器字位宽。 |
| `sys_fork` | 用当前陷入帧和保存的用户栈指针调用 `do_fork(0, ...)`。 |
| `sys_wait` | 退出码指针允许为空，非空时检查用户区间可写性，然后转发 `do_wait()`。 |
| `sys_exec` | 分别检查名称和 ELF 所在区间可读，再转发到 `do_execve()`。装载时要先处理这两份旧地址空间里的输入。 |
| `sys_getpid`、`sys_putc`、`sys_pgdir` | 返回当前 PID、输出低 8 位字符，或查询当前用户 VMA 的有效页并打印 `rwx` 权限。 |

`syscall()` 用完整机器字宽度检查编号，越界和空槽一律返回 `-E_INVAL`。用户库用固定参数和寄存器约束传值，内核将有符号返回值写回整个 `a0`。`print_pgdir()` 以 `create=0` 查表，查询过程不分配页表。

#### 最终提示词

[用户态系统调用完整提示词](prompt.md#功能模块一-用户态系统调用)。规格重点是把寄存器传参、内核语义与异常返回分开：`[RELY]` 列出编号、陷入帧和 `do_*` 接口，`[SPECIFICATION]` 分别约束合法调用、非法编号及指针参数。这样既能检查转发是否正确，也能防止把进程管理逻辑重复写进 `sys_*` 封装。下方保留本模块的提示词与规格。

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

- `code/kern/trap/trap.c` 提供 `void exception_handler(struct trapframe *tf)` 的用户分支，内核同步异常继续用迁入的处理逻辑。时钟调度见模块四。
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

**问题解决策略：** 核对报错符号的声明和调用参数，确认 `do_execve()`、`do_wait()` 由模块二提供。在提示词中保留公开签名和跨模块依赖，不添加固定返回值来绕过链接错误。

**阶段结果：** 提交 `1d3fe34` 的相关对象重新编译，宿主检查覆盖 `ecall` 步长、编号边界和转发；当时尚未完成整机链接。模块二合入后，hello、badarg、exit 等用例通过，`getpid` 往返的寄存器与返回位置也由 GDB 复验，见本章调试任务与第五章。

**关键改进：** 将参数槽和位宽写成明确约定，使用完整宽度校验调用号，并区分 VMA 初检与实际访问时的页映射检查。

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

[模块二六项完整提示词](prompt.md#yu-module2) 按实现顺序保留了函数签名、修改范围和各分支规格。我把大任务拆成六项，分别规定前置条件、成功状态、失败状态及资源释放责任。例如，exec 的规格区分释放旧 mm 前后两类失败，wait 的规格要求写回失败后仍保留可等待的僵尸。这样检查生成代码时，可以逐条追踪资源和执行流。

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

**问题解决策略：** 我沿页表回收和权限复制路径定位，再在临时副本验证修正。得到确认后修复了 `exit_range()` 的整个目录检查、`copy_range()` 的已有 COW 标记继承，以及分配器容量取整和实际占用统计。init 同时核对活跃堆字节与“物理空闲页 + 分配器持有页”，保留缓存的同时检查对象或页表是否泄漏。RISC-V 用例适配和控制台输入修正也记录在 [修复记录](logs/fix-record.md)。

**最终结果：** 已有整合记录中，原评分入口得到 `130/130`，其中包含修正后的基础代码及 `divzero/badsegment` 用户程序；评分脚本和标准未改。补充回归覆盖 waitkill、forktree、cowtest 和 forktest 子进程输出，详见第五章。另一次独立复验出现了字符交错，报告保留其完整行检查失败的结果。

**关键改进：** 区分装载完成和开始执行，明确 exec 的输入暂存时机、wait 的写回与回收顺序，并把堆缓存与用户页泄漏分开核算。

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

模块三要回答的问题是“一个进程怎样变成两个”。`do_fork()` 组织资源申请和失败回滚，`copy_mm()` 决定子进程共享还是新建地址空间，`dup_mmap()` 与 `copy_range()` 按“区间 → 页”两级建立映像。普通深拷贝版分配独立物理页；当前 COW 版仍有独立的 `mm`、VMA 和用户页表，但先共享物理页，写入时再分离。

- **进程层：申请与回滚。** 顺序为 PCB → 内核栈 → 地址空间 → 陷入帧 → 登记，每一步失败只回收已获得的资源。`proc->parent` 在 `copy_mm()` 之前设为当前进程，此时尚未分配 PID。`copy_thread()` 将父陷入帧复制到子进程的内核栈顶，设置 `tf->gpr.a0=0`，保留系统调用入口已经推进的 `epc`。子进程因此从同一条 `ecall` 之后继续执行，父进程则收到新 PID。
- **登记临界区。** 在同一关中断区间内复查进程数上限，再分配 PID、加入哈希表和亲属链、设置可运行状态。`set_links()` 已递增 `nr_process`，调用方不能重复计数。当前调度器没有独立的就绪队列，而是扫描 `proc_list` 选择 `PROC_RUNNABLE` 进程；`wakeup_proc()` 负责更新状态和清除等待标志。集中登记可以避免后续调度观察到未初始化完成的 PCB。
- **地址空间层：三种归属。** `copy_mm()` 按 `current->mm` 与 `clone_flags` 分流，三条路径的资源归属如下：

| 路径 | `proc->mm` | `proc->pgdir` | `mm_count` | 释放责任 |
| --- | --- | --- | --- | --- |
| 内核线程（`current->mm == NULL`） | `NULL` | `boot_pgdir_pa` | 不涉及 | 不占用用户地址空间，退出时无释放动作 |
| `CLONE_VM` | 父进程 `mm`（共享） | `PADDR(oldmm->pgdir)` | 加一 | 最后一个持有者执行 `exit_mmap` + `put_pgdir` + `mm_destroy` |
| 普通 `fork`，包括 COW 版 | 新建 `mm`（独占） | `PADDR(mm->pgdir)` | 初始为一 | 子进程 exit 或 exec 释放此 mm 引用；COW 数据页另由页引用计数管理 |

`pgdir` 一律保存物理地址，因为 `proc_run()` 直接把它写进 `satp`，中间没有再做转换的机会；这一点和 `mm->pgdir` 保存虚拟地址不同，写错在切换进程时才暴露，表现为取指失败。

- **区间层：先 vma 后页。** `dup_mmap()` 按 `from->mmap_list` 顺序取 vma，`vma_create()` 复制后立刻 `insert_vma_struct()` 挂进子进程，再对整段调一次 `copy_range()`。顺序不能反：页先建、vma 后补的写法在页复制失败时无法回滚，因为调用方的 `exit_mmap()` 是按 vma 找页的，没有 vma 的页会永久泄漏。这也是第二次迭代专门改掉的地方。
- **页表层：逐页复制与边界跳转。** `copy_range()` 用 `get_pte(from, va, 0)` 查询叶项，缺少下级页表时跳到下一个 `PTSIZE` 边界。当前 Sv39 的 `PTSIZE=4096×512=2 MiB`，不能沿用旧架构注释中的 4 MiB。叶项有效时提取 `U/R/W/X/A/D`；深拷贝分配新页、复制 4 KiB，再用 `page_insert()` 建映射。已有 COW 页需要单独处理：共享路径保留 COW 标记，深拷贝路径获得私有页后恢复读写权限并清除 COW。引用计数及相应的 TLB 同步由页表接口维护。
- **失败回收：三级逆序。** `copy_range()` 内部失败只 `free_page()` 刚分配的那一页并返回；`dup_mmap()` 失败由调用方 `exit_mmap()` → `put_pgdir()` → `mm_destroy()` 拆掉已建的一半；`do_fork()` 在登记阶段失败时多一条独有的边界——地址空间已经完整复制、但临界区内发现进程数已满，此时新增的 `put_mm()` 按 `mm_count` 判断是整份释放还是只减引用。没有 `put_mm()` 时这条路径会泄漏一整份 `mm` 和它的全部物理页。

**关键不变量：**

1. 子进程的 `mm` 在 `do_fork()` 返回前必须是"完整可用或完全不存在"，不存在"半复制"状态被挂到 PCB 上。
2. `mm_count` 与"持有该 `mm` 的进程数"严格相等；`copy_mm()` 的每条成功路径都对应一次之后必然发生的减一。
3. `proc->pgdir` 始终保存物理地址，`mm->pgdir` 保存内核可访问的虚拟地址。创建时由 `copy_mm()` 设置，exec 和 exit 还会更新当前进程的页表根。
4. 复制期间在 `lock_mm(oldmm)` 下遍历父进程的 VMA 与页表；新建的子 mm 有自己的锁。`CLONE_VM` 路径共享同一个 mm 及其锁。

#### 最终提示词

[复制用户进程完整提示词](prompt.md#功能模块三-复制用户进程)。规格按“进程创建 → mm 归属 → VMA 复制 → 页映射”分层，分别规定成功后的资源归属与失败时的释放责任。下方以基础深拷贝为主，COW 对已有标记的处理在 Challenge 中补充。

````markdown
[PROMPT]

**任务**　在 `code/kern/process/proc.c` 的 `lab5 function3` 标记中实现 `do_fork()` 和 `copy_mm()`，在 `code/kern/mm/vmm.c` 实现 `dup_mmap()`，在 `code/kern/mm/pmm.c` 实现 `copy_range()`。让用户进程经 `fork` 得到一个地址空间独立、返回值不同、并已登记到进程树和调度队列的子进程。本任务先交付逐页深拷贝的可回退基础版，写时复制留给后续 Challenge。

**操作要求**　必须修改工程中的实际文件。保留 `lab5` 标记，把本人完成处的 `YOUR CODE` 改为 `2413921:`。`copy_range()` 的 `share` 参数必须保留：`0` 走深拷贝，`1` 留给 Challenge 的共享路径，这样基础版能独立验收，也能一行退回。`copy_mm()` 用 `clone_flags` 区分普通 `fork` 与 `CLONE_VM`。失败路径按逆序回收，不能残留半登记的 PCB 或半复制的地址空间。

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

- **Case 1 · 缺少下级页表**　`get_pte(from, start, 0)` 返回 `NULL` 时跳到下一个 `PTSIZE` 边界；本工程该区间大小为 2 MiB。
- **Case 2 · 叶项无效**　`*ptep` 无 `PTE_V` 时交给 `start += PGSIZE` 继续，不建映射。
- **Case 3 · 深拷贝（`share=0`）**　`perm` 从源页表项截出 `U/R/W/X/A/D`，`alloc_page()` 后 `memcpy()`，再 `page_insert(to, npage, start, perm)`。`page_insert()` 失败时 `free_page(npage)` 回滚本页。
- **Case 4 · 共享（`share=1`）**　原本可写的页需要父子同时降权，见 COW Challenge。
- **Case 5 · 分配失败**　返回 `-E_NO_MEM`，已建立的页由调用方的 `exit_mmap()` 回收。

**Requirements**　先提取硬件权限，再处理已有 `PTE_COW`：共享时保留该标记，深拷贝为私有页时恢复原有可写语义并移除标记。目标映射使用 `page_insert()` 维护引用计数和 TLB。基础版尚未启用 COW 时只需处理硬件权限。
````

#### 实现迭代过程

##### 第一次迭代

**问题解决策略：** 我先照 Lab4 的内核线程路径把 `do_fork()` 的顺序固定下来（PCB → 内核栈 → 地址空间 → 现场 → 登记），再往 `copy_mm()` 里加用户地址空间分支。初版只写了 `mm_create()`/`setup_pgdir()`/`dup_mmap()` 的主干，失败回滚只回收了内核栈和 PCB，漏掉了"地址空间已经复制但登记失败"这条路径。

**遇到的问题：** 内核线程没有用户 mm，但仍需要有效的内核页表根；若把空 mm 误解为页表根也可为空，`proc_run()` 就会给 `satp` 传入非法值。当前 `alloc_proc()` 和 `copy_mm()` 的内核线程分支均使用 `boot_pgdir_pa`。此外，工程的 `bool` 是整数 typedef，没有 `true`/`false` 常量，`share` 实参使用 `1`/`0`。

**最终结果：** 补上 `put_mm()` 后，`do_fork()` 的四条失败路径都能回到干净状态；`copy_mm()` 三条路径各自设好 `mm` 与 `pgdir`。

##### 第二次迭代

**问题解决策略：** 早期版本的 `dup_mmap()` 是先按页复制再补 vma。改成一外层遍历 vma、每个区间调一次 `copy_range()`：vma 先建立，页复制失败时调用方的 `exit_mmap()` 才能按 vma 找到并回收这些页。

**最终结果：** `proc.c`、`vmm.c`、`pmm.c` 对象用 `zig cc` 编译通过，无新增警告。`forktest`/`forktree` 的整机运行依赖模块二的 `load_icode()`、U 态返回和 `do_wait()`，见 5.2。

##### 第三次迭代

**问题解决策略：** 将进程数上限的入口拒绝和登记前复查分别写入规格，后一分支失败时必须回收已经准备好的地址空间。入口计数为 `MAX_PROCESS-1` 时，正常创建一个子进程后恰好达到上限，并不等于触发登记失败；验证复查失败需要单独构造该阶段的计数变化或测试注入条件，不能把普通边界运行当成已覆盖这一分支。

**遇到的问题：** 入口上限检查与最终登记之间还包含资源申请和复制，所以实现还保留了登记前的临界区复查，并需要为复查失败提供完整回滚。`nr_process` 在 `set_links()` 中增加，在 `remove_links()` 中减少；`do_exit()` 只把进程变为僵尸，并不立即减计数。这条失败路径已完成地址空间复制，只回收栈和 PCB 会泄漏 mm。

**最终结果：** 上限复查改到临界区内、`get_pid()` 之前，与 `hash_proc()`/`set_links()` 共享同一段不可中断区间；失败时新增的 `put_mm()` 先按 `mm_count` 处理地址空间，再走 `put_kstack()` 和 `kfree(proc)`。四条失败路径现在都能回到"没有这个进程"的状态。

**关键改进：** 登记只做一次，VMA 先于页映射建立，未登记进程的资源也有完整回收路径。整合后的运行结果见第五章。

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

[退出、让出与终止完整提示词](prompt.md#功能模块四退出让出与终止)。规格围绕状态发布和回收时机编写：exit 要先处理用户 mm 再发布僵尸状态；kill 只提出退出请求；wait 与 Trap 返回路径负责在各自检查点响应。唤醒条件使用 PCB 状态与等待标志，避免把所有睡眠都视为可中断等待。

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

**阶段结果：** `proc.c`、`trap.c` 对象编译通过；已有宿主检查覆盖 yield、kill 的错误分支、等待唤醒、孤儿转交和 mm 引用释放。合入启动、fork 和 wait 后，exit、yield、spin 通过课程评分，waitkill 的终止与托管结果见第五章。

**关键改进：** 用 `need_resched` 统一主动让出与时钟调度请求；用 `PF_EXITING` 区分终止请求和实际退出；保持退出与最终回收的分工。

### Challenge：写时复制

**负责人：** 2413921-程子涵

启用 COW 后，`fork` 先为父子建立指向同一物理页的只读映射，写入时再按需复制。父子各有页表和 VMA，因此逻辑上仍是独立地址空间。实现需要同时维护 COW 标记、页引用计数、写权限与 TLB，并拒绝原本不允许写的访问。

#### 设计

**COW 标记。** Sv39 的 bit 8–9 是 RSW，`mmu.h` 用 `PTE_SOFT` 表示这两位。我们取 bit 8 作 `PTE_COW`（`0x100`），不占用硬件权限位。`copy_range()` 先提取硬件权限，再显式处理 COW 状态：可写页在共享时降权并加标记，已经是 COW 的页再次 fork 时保留标记，深拷贝已有 COW 页则恢复私有页的读写权限。原只读页不加标记，写入仍按权限错误处理。

**引用计数不变量。** 实现依赖三条：

1. 对本实验由页表接口管理的用户数据页，`page_ref(page)` 记录用户叶映射引用。新建映射增加引用，撤销映射减少引用；同一页在原地址重插以修改权限，净引用数不变。内核直接映射别名不计入这一用户页引用模型。
2. COW 页若 `page_ref==1`，表示只剩当前用户映射。其他共享者可能退出、exec 或已经写入分离，此时可以就地恢复写权限。
3. 同一物理页若仍被多个 COW 映射共享，这些映射都必须保持不可写。原本只读的共享页则始终只读，不经过恢复写权限的分支。

**权限与 TLB。** 共享原可写页时，父子映射都必须清除写权限。实现用 `perm = (perm & ~(PTE_W | PTE_D)) | PTE_COW` 重建表项，同时清 D 位；其中 `PTE_D` 表示脏状态，不表示页面是否私有，COW 身份必须由软件标记单独记录。原地改 PTE 后调用 `tlb_invalidate()`，通过 `page_insert()` 修改时使用其内部的 `sfence.vma`，防止处理器继续使用旧的可写转换。

**RISC‑V 的 R/W 约束。** 硬件要求 `W=1` 时 `R=1`，所以 `ref==1` 就地恢复写权限时是 `*ptep | PTE_R | PTE_W`，不能只置 `W`。

**共享建立失败后的状态。** 先修改父映射，再建立子映射。若后续失败，调用方回收已建子映射，父映射可保留只读 COW 状态。原来只有父进程持有的页会回到引用数 1，下次写时就地恢复；若还有其他共享者，则继续遵循正常 COW 分离规则。

#### 关键路径

建立共享（`copy_range()` 的 `share=1` 分支）：

```c
const uint32_t perm_mask = PTE_U | PTE_R | PTE_W | PTE_X | PTE_A | PTE_D;
uint32_t perm = *ptep & perm_mask;
if (*ptep & PTE_COW) {
    perm |= PTE_COW;                         // 已经降权的页再次 fork，必须保留标记
}

if (perm & PTE_W) {                          // 只有原本可写的页才降权
    perm = (perm & ~(PTE_W | PTE_D)) | PTE_COW;
    page_insert(from, page, start, perm);    // 父：原地降权，净引用数不变
}
page_insert(to, page, start, perm);          // 子：新增一份用户映射引用
```

上段展示成功路径，实际实现检查两次插入的返回值；`share=0` 深拷贝已有 COW 页时不带 COW 标记，而是恢复 `R/W/D` 后映射新页。处理写缺页的主要逻辑如下：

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
if (page_ref(page) == 1) {                        // 只剩当前映射
    *ptep = (*ptep | PTE_R | PTE_W) & ~(PTE_COW | PTE_D);
    tlb_invalidate(mm->pgdir, la);                // 原地改表项，必须自己刷 TLB
    ++pgfault_num;                               // 包括就地恢复，不等于复制次数
    return 0;                                     // 不分配、不复制
}
if (page_ref(page) <= 0) return -E_INVAL;
npage = alloc_page();                             // 以下为 ref > 1
if (npage == NULL) return -E_NO_MEM;
memcpy(page2kva(npage), page2kva(page), PGSIZE);
perm = (*ptep & (PTE_U | PTE_X)) | PTE_R | PTE_W;
if (page_insert(mm->pgdir, npage, la, perm) != 0) {
    free_page(npage);
    return -E_NO_MEM;
}                                               // 替换旧映射：原共享页引用减一
++pgfault_num;
return 0;
```

Trap 分支仅在 `do_cow_pgfault()` 返回 0 时恢复执行，且不推进 `epc`。`pgfault_num` 在复制和就地恢复两条成功路径中都会增加，wait 写回前主动调用修复函数也会增加它，因此它不能直接当作“实际复制物理页次数”。

#### 状态转换

下表省略 V/A/D 等位，描述从一个私有可写页开始的状态：

| 状态或转换 | 父映射 | 子映射 | 引用变化与处理 |
| --- | --- | --- | --- |
| S0：fork 前 | 原页 `R/W/U` | 无 | 原页引用为 1。 |
| S0 → S1：fork 成功 | 原页 `R/U/COW` | 原页 `R/U/COW` | 原页引用从 1 变为 2。 |
| S1 → S2：子先写 | 原页 `R/U/COW` | 新页 `R/W/U` | 子复制后，原页与新页引用各为 1。 |
| S2 → S3：父再写 | 原页 `R/W/U` | 新页 `R/W/U` | 父走 `ref==1` 就地恢复，无须再次复制；两页内容独立。 |
| S1 → S4：子先退出或 exec | 原页 `R/U/COW` | 原映射撤销 | 原页引用减到 1；父下次写就地恢复。 |
| 再次 fork | 已有 COW 标记保留 | 新映射也带 COW | 原页引用由 n 增到 n+1，任一写者仍按当前引用决定是否复制。 |
| 撤销最后一份映射 | 无 | 无 | 引用减到 0，由撤销映射路径释放物理页。 |

```mermaid
stateDiagram-v2
    [*] --> PrivateWritable
    PrivateWritable --> SharedCOW: fork 并降权
    SharedCOW --> SharedCOW: 再次 fork 并增加引用
    SharedCOW --> PrivateWritable: 当前写者复制到新页
    SharedCOW --> ExclusiveCOW: 其他共享者分离或撤销
    ExclusiveCOW --> PrivateWritable: 写入时原地恢复权限
    ExclusiveCOW --> Released: 撤销最后映射
    PrivateWritable --> Released: 撤销最后映射
    Released --> [*]
```

图中状态描述当前映射；共享页上某一方复制后，其他映射继续按原页剩余引用数保持共享或独占 COW。原本只读且无 COW 标记的页不进入这组写权限转换，始终只读共享。

#### 边界情况

| 场景 | 期望行为 | 依据 |
| --- | --- | --- |
| `fork` 后父子都不写 | 不发生任何页复制，只有页表项变成两份 | `copy_range()` 只建映射，不分配页 |
| 父先写、子后写 | 父复制后原页引用降到 1，子再写走 `ref==1` 就地恢复 | 复制时 `page_insert()` 摘掉父的旧映射 |
| 子先退出、父后写 | 子 `exit_mmap()` 逐页 `page_remove()` 后引用归 1，父不必复制 | 回收路径不为 COW 特判 |
| 同一页连续写多次 | 第一次复制，之后直接命中可写映射，`pgfault_num` 只加一 | 新页 `perm` 带 `PTE_W` |
| 一次 `memset` 跨多个页 | 每个尚未恢复可写的 COW 页分别处理 | 写保护粒度是页；具体次数还取决于对齐及此前的访问 |
| 写代码段或常量区 | `vma` 无 `VM_WRITE`，`do_cow_pgfault()` 返回 `-E_INVAL`，按越权处理 | 只读页从未打 `PTE_COW` |
| `waitpid(pid, &code)` 写回 | 当前 wait 实现预先检查并私有化所需页；一般 S 态写缺页也接入 COW | 既避免改到共享物理页，也能在分配失败时保留僵尸 |
| `fork` 后再 `fork` | 原页可由多方共享，已有 COW 标记必须继承；每个写者只分离自己的映射 | 共享复制增加引用，其余映射仍可能继续共享原页 |
| 空 mm 的内核线程 | 直接沿用内核页表，不进入 `copy_range()` | `current->mm==NULL` 优先分流 |
| 用户 mm 的 `CLONE_VM` | 共享同一个 mm 和页表，不创建 COW 隔离 | 与普通用户 fork 的 `clone_flags=0` 语义不同 |

#### 与 Dirty COW 的关系

Dirty COW（CVE-2016-5195）发生在 Linux 对私有只读映射的 COW 处理与页面失效之间的竞态。相关取页流程在重试时丢失写请求语义，可能重新取得未正确私有化的文件缓存页；历史修复用 `FOLL_COW` 记录已完成的 COW，并检查当前页表状态。依据见 [Dirty COW 项目说明](https://dirtycow.ninja/) 与 [漏洞分析及历史修复说明](https://github.com/dirtycow/dirtycow.github.io/wiki/VulnerabilityDetails)。

本实验没有文件缓存、文件映射、`madvise()` 或 `get_user_pages()`，因此未复现 Linux 原漏洞。可以对照的错误是：在临时测试版本中，让内核通过 `page2kva()` 直接改共享物理页，或只恢复写权限而不分离共享页，再检查另一进程的数据是否被改动。这属于同类隔离错误的模拟方案；现有材料没有保存该故障注入的完整执行记录，不能写成已复现 Dirty COW。实际修复原则是先检查 VMA 写权限和 COW 标记，再依据引用计数分离映射，内核代用户写回也遵守同一规则。

本实现的写保护粒度为 4 KiB。一次字节写也可能复制整页；原只读 VMA 即使独占也不能恢复写权限。文件共享映射、大页、DMA 和多核并发不在当前覆盖范围。引用计数偏小可能把共享页误判为独占，偏大则可能造成额外复制或泄漏；因此引用计数必须与映射操作配对，不能只靠一个只读 PTE 证明隔离正确。

#### 成本与取舍

COW 不是"免费"，它把成本从 `fork` 挪到了第一次写。把两条路径的开销拆开看：

| 环节 | 深拷贝（模块三基础版） | 写时复制（本任务） |
| --- | --- | --- |
| `fork` 时每页 | `alloc_page()` + `memcpy(4 KiB)` + `page_insert()` | `page_insert()` 两次（父降权、子建映射） |
| `fork` 时的页表 | 需要为目标新建二、三级页表项 | 同样需要，页表本身不能共享 |
| 父页权限 | 不变 | 变成只读带 `PTE_COW`，多一次 TLB 失效 |
| 第一次写某页 | 直接写入 | 处理 COW；引用大于 1 时分配并复制，等于 1 时原地恢复 |
| 子进程只读不写 | 仍复制全部已有用户页 | 不复制用户数据页，但仍分配子进程的页表、内核栈和元数据 |
| 子进程很快 exec | 为旧映像复制的页随后撤销 | 撤销旧映射并减少引用，可避免大部分旧数据页复制；exec 仍需建立新映像 |

两种实现都要遍历 VMA 和已有叶映射，当前 `copy_range()` 还会逐页查询；COW 的主要收益是省去 fork 时的物理数据页分配和整页复制，不能据此声称遍历复杂度已经降为常数。本实验的 forktest 是连续创建子进程后退出，forktree 是递归创建并打印，两者均不调用 exec；它们主要验证创建、调度及回收。fork 后很快 exec 是 COW 的一般受益场景，不能写成这两个用例的行为。

现有记录支持功能正确性和资源回收结论，尚无统一测量条件下的 fork 耗时或 COW 处理次数对比，因此不报告加速比。若补测，应分别记录数据页复制次数、就地恢复次数和总耗时，不能把 `pgfault_num` 直接当作复制次数。

#### 测试用例

| 用例 | 覆盖点 | 预期 |
| --- | --- | --- |
| `make run-nox-cowtest` | 继承可见性、写私有化、写隔离、跨 3 页写入 | 子进程 `value=2222`、父进程 `value=1111`，`cowtest pass.` |
| `make run-nox-forktest` | 连续 `fork` 32 次、父子返回值、`wait` 回收 | 32 行 `I am child n`，最后 `forktest pass.` |
| `make run-nox-forktree` | 多层 `fork`、进程树登记、调度 | 当前 `DEPTH=4`，含根节点共 1+2+4+8+16=31 条路径，顺序可交错 |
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

**遇到的问题：** 统一打标记会让代码段和常量区也带上 `PTE_COW`。VMA 写权限检查虽然仍能拒绝这些写入，但标记已经不能准确表示“原本可写、因 COW 暂时降权”，不同层次的权限含义出现混淆。另一个需要明确的边界是，父映射降权后若子映射建立失败，父进程仍须保留一条合法的恢复路径。

**阶段结果：** 可写页降权与原只读页共享分开处理；后续建立子映射失败时，父页仍保持合法 COW 状态。两条成功修复分支均增加 `pgfault_num`，便于观察处理是否发生；复制次数需要另行区分。此版还没有覆盖已经带 COW 标记的页再次 fork，下一轮继续修正。

##### 第三次迭代：重复 fork 的标记继承

**遇到的问题：** 已经降为只读的 COW 页再次 fork 时，硬件权限掩码会滤掉软件标记，而该页又不再带 W 位，无法重新进入可写页降权分支。新进程第一次写栈时就会被当成不可恢复缺页。相反，把已有 COW 页深拷贝为私有页时若仍只读，也会丢失原本的可写语义。

**问题解决策略：** 共享复制显式保留源 PTE 的 COW 标记；深拷贝则恢复私有页的 R/W/D 并去掉标记。规格增加“再次 fork 已有 COW 页”和“深拷贝 COW 页”两种 Case，避免只检查第一次父子共享。

**最终结果与关键改进：** 当前代码已包含这两条分支；联调修复记录保存了对应补充检查，现有 cowtest 截图展示父子写隔离。只读保护、S 态写回、再次 fork 和引用回收分别检查，`pgfault_num` 仅作为成功处理次数使用。

#### 最终提示词

[COW Challenge 完整提示词](prompt.md#challenge--写时复制)。规格以“哪些页允许恢复写权限”为起点，再规定引用为 1 和大于 1 的处理、失败后的映射状态与 TLB 更新。下方结合整合修正补充了已有 COW 标记继承的要求。

````markdown
[PROMPT]

**任务**　在模块三普通 fork 的基础上实现写时复制。新增 `do_cow_pgfault()` 处理写缺页，在 `code/kern/trap/trap.c` 的 `exception_handler()` 中接入用户态和内核态的写缺页分支，并把 `copy_range()` 的共享路径接上：父子共享同一物理页、同时降为只读并打 COW 标记。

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

**Post-Condition**　`PTE_COW` 取 bit 8（`0x100`），位于 `PTE_SOFT`（`0x300`）内，不与硬件权限冲突；复制映射时将该软件状态与硬件权限分开处理。

- **Case 1 · 与硬件位共存**　降权时 `perm = (perm & ~(PTE_W | PTE_D)) | PTE_COW`，只清写位和脏位。
- **Case 2 · 与 `page_insert()` 交互**　`page_insert()` 用 `pte_create(page2ppn(page), perm)` 重建表项，`perm` 中带上 `PTE_COW` 才能保留标记。

**Requirements**　不得占用 bit 0–7 和 bit 10 以上（PPN）。

### `copy_range()` 的共享路径

**Pre-Condition**　`share=1`，源叶项有效。

**Post-Condition**　原可写页在父子两侧都变为只读 COW，新建子映射使引用数增加一；原 COW 页继续保留标记；原只读页保持只读且不增加 COW 标记。

- **Case 1 · 可写页降权**　先修改父映射的权限，再建立子映射；前者净引用不变，后者增加一份引用。
- **Case 2 · 已有 COW 页**　源项有 `PTE_COW` 时，共享路径保留标记；深拷贝路径建立可写私有页，不继承标记。
- **Case 3 · 原只读页**　源项既无 W 也无 COW 时保持原权限，不将其变为可恢复写入的页。
- **Case 4 · 建立共享失败**　返回错误并由调用方撤销已建子映射；父页保留合法 COW 状态，下次写时依据剩余引用数决定是否复制。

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

上述首次返回数值来自已有调试记录，目前 `images/` 中没有对应截图。下方保留的两张 getpid 截图能够证明后续用户系统调用的进入与返回；它们与首次进入用户态属于不同观察点。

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

![杨茜茹观察 getpid 的 ecall 与内核分发](images/yang-getpid-ecall.png)

图　执行 `ecall` 前检查调用号，陷入后读取 `sepc` 和 `scause`，在内核分发入口核对保存的 `epc`。

![杨茜茹观察 getpid 的 sret 与用户态返回值](images/yang-getpid-sret.png)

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

当前保留的是客体单步记录和源码核对，宿主侧断点观察尚缺完整记录。此前尝试用 RISC-V 交叉 GDB 设置 `i386:x86-64` 架构时提示不支持，说明它不能替代宿主 GDB。源码目录中的 `riscv64-softmmu/qemu-system-riscv64` 带 debug_info，安装版未保留相应符号；补录时需要支持宿主架构的 GDB 和带符号的 QEMU。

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

因此，本节完成了用户系统调用的客体观察、QEMU 源码分析和宿主调试步骤整理，尚不能据此认定双重 GDB 的宿主断点部分已经完成。缺少的材料是三个运行期函数的命中记录，以及切换前后 `env->priv`、`env->sepc` 和状态位的实际值。

#### 调试中借助 AI 解决的问题

| 场景 | 排查思路与提示词调整 | 核对方式 |
| --- | --- | --- |
| 用户库断点找不到源文件，`break syscall` 却停在内核 | 先检查 GDB 已加载的符号。提示词需提供 Makefile 的嵌入规则，明确区分内核 ELF 与用户 ELF；加载 hello 符号前保存内核 syscall 地址。 | 加载用户符号后，结合反汇编定位用户 ecall，避免仅凭同名函数判断位置。 |
| 单步 ecall 后两套栈的数值看似对调 | 提示词需同时给出停止位置、PC 和寄存器，沿 `SAVE_ALL` 的 `csrrw` 逐条解释。 | 确认入口交换指令是否已经执行，再判断 sp 和 sscratch 各自保存什么。 |
| U 态读取 S 态 CSR 得到远程错误 | 区分调试器读取限制与用户程序执行错误，把 CSR 观察移到 sret 前。 | S 态检查 sepc/sscratch，U 态检查 PC、sp、a0 和程序后续输出。 |
| QEMU 翻译函数断点不一定重复命中 | 复验时应结合 TCG 翻译块区分 `trans_*` 与运行期 `helper_*`，并对照本机 4.1.1 源码。 | 源码确认两类函数的职责；实际宿主断点命中记录仍待补充。 |

表中归纳了已有问题记录、排查方向和可用于复验的提示词要点，没有补写未保存的逐字对话。

---

<a id="verification"></a>

## 五、测试与验证

验证分为基础接口检查、模块编译、整合运行和独立复验。以下结果来自已有实验记录和当前保留的截图，不表示每次整理报告都重新执行了全部测试。临时用例与原课程评分分别说明，避免把期望结果当作实测结论。

### 5.1 前序迁移与模块一、四的阶段验证

提交 `6e9bc57` 建立共用迁移基线，`1d3fe34` 接入系统调用与进程控制。阶段记录显示迁移相关的 8 个对象、新增功能相关的 6 个对象完成编译，5 组宿主检查通过；当时完整构建仍因模块二的 `do_execve()`、`do_wait()` 缺失而停在链接阶段。它证明了局部实现与调用约定，尚不能证明首个用户程序已经运行。

| 检查对象 | 已有记录中的覆盖 | 结论范围 |
| --- | --- | --- |
| 系统调用入口与分发 | ecall 的 4 字节步长、编号边界、返回值及参数转发。 | 宿主检查可核对 C 层分支；真实 U/S 切换还需 QEMU 与 GDB。 |
| 进程控制 | yield、kill 错误分支，可中断等待唤醒、孤儿转交及共享/独占 mm 引用处理。 | 需要在整合后继续验证 exit/wait 与时钟调度。 |
| 页表宿主专项 | 8/8 场景通过，覆盖同页权限更新、共享页替换、最后引用释放、重复移除和页表分配失败回滚。 | 使用宿主测试环境检查页操作约定，不能代替实际硬件地址转换。 |
| 页表 QEMU 专项 | PMM 自检、真实虚拟地址访问、共享页替换及测试资源回收通过，日志出现 `MEMBER_A_PAGE_QEMU_PASS`。 | 使用测试专用启动入口，未覆盖完整进程与调度整合。 |

页表专项的保留材料为 [宿主日志](logs/member-a-page-ops-host.log)、[QEMU 日志](logs/member-a-page-qemu.log) 和 [结果范围](logs/member-a-page-qemu-result.json)。后续仍发现跨 VMA 清理问题，说明局部接口检查与完整地址空间生命周期检查各有作用。

### 5.2 模块三与 COW 的编译及功能验证

模块分支先使用 `zig cc` 对 RISC-V 对象做交叉编译，核对 `do_fork/copy_mm`、`dup_mmap/do_cow_pgfault`、`copy_range`、Trap 写缺页分支和 `cowtest`。这一步检查类型、声明和源码语法；实际链接、特权级及写保护行为在 WSL 中使用 GNU 工具链和 QEMU 检查。

对象编译命令形式如下，在 `code/` 目录中执行，并将占位符替换为相应源文件和输出路径：

```bash
zig cc -target riscv64-freestanding -mcmodel=medany -O2 -std=gnu99 \
  -Wno-unused -fno-builtin -nostdinc \
  -Ilibs -Ikern/debug -Ikern/driver -Ikern/trap -Ikern/mm -Ikern/libs \
  -Ikern/sync -Ikern/fs -Ikern/process -Ikern/schedule -Ikern/syscall \
  -fno-stack-protector -ffunction-sections -fdata-sections -c <源文件> -o <目标>
```

早期对象编译发现 `__slob_free_pages()` 将整数地址直接传给 `kva2page(void *)` 的诊断差异。当前代码已显式转换，不能继续把它列为未修复问题。模块二合入后的整机入口为：

```bash
make -C code run-nox-forktest
make -C code run-nox-forktree
make -C code run-nox-cowtest
```

每条命令会先构建指定用户程序，再进入 QEMU；退出当前 QEMU 后才执行下一条。预期行为与已有证据如下：

| 检查 | 预期行为 | 已有结果与证据 |
| --- | --- | --- |
| forktest | 创建 32 个子进程，父进程逐一等待，最后输出 `forktest pass.`。 | 整合记录通过；独立复验另有一轮字符交错，见 5.4，不能要求所有串口行总是完整。 |
| forktree | `DEPTH=4`，共 31 条路径，含 16 个最深层分支。 | 补充回归记录通过；路径输出顺序由调度决定。 |
| cowtest | 子读到 fork 前数据，写后读回新值，父进程仍保留原值。 | 下方截图保留子值 2222、父值 1111 和通过标志。 |
| 原只读页保护、再次 fork、COW 页深拷贝 | 拒绝只读写入，继承已有标记，私有副本恢复可写。 | 历史补充检查记于 [修复记录](logs/fix-record.md)；相应用例脚本未保留在当前代码中。 |
| 资源回收 | 进程树结束后活跃堆占用与物理页归属均守恒。 | 出现 `init check memory pass.`；检查允许 SLOB 保留缓存页，不要求空闲页数单独不变。 |
| COW 处理次数与性能 | 区分实际复制、就地恢复和总耗时。 | 尚无可报告的统一测量数据，写隔离截图不能给出复制次数或加速比。 |

`cowtest` 在 fork 前填充 `shared_value` 和长度为 `3×4096` 字节的 buffer。子进程先核对继承数据，再写新模式并逐字节读回；父进程等待后核对原值和原模式。buffer 没有显式页对齐，因此覆盖的具体物理页数、以及与变量和栈相关的 COW 次数不能只由数组长度推定。该用例验证跨页处理与父子隔离，没有专门构造跨 2 MiB 边界的稀疏映射，不能据此证明 `PTSIZE` 跳转分支已被覆盖。

已有整合运行的关键输出为：

```text
kernel_execve: pid = 2, name = "cowtest".
cowtest: child value=2222, first byte=0x5a
cowtest: parent value=1111, first byte=0x00
cowtest pass.
all user-mode processes have quit.
init check memory pass.
```

![cowtest 写隔离与继承可见性验证](images/cowtest-write-isolation.png)

图中同时保留内存自检、cowtest 启动、父子读回值和最终回收检查。它验证了该用例的数据隔离与结束流程，普通深拷贝也能通过相同的数据断言；COW 的内部机制还需结合页表标记、引用变化及缺页处理分析判断。

<a id="yu-verification"></a>

### 5.3 模块二及最终整合验证

**记录人：** 2411824-于蕾

5.1、5.2 说明分支阶段的验证范围。下面保留模块二接通后记录的整合结果，包含页表、COW、分配器及用户用例适配；`130/130` 对应该轮实验代码。构建入口和原评分标准保持不变，具体修复见 [修复记录](logs/fix-record.md)。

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

整合阶段记录的评分命令为：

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

该轮核对的八组程序是 hello、testbss、divzero、badsegment、waitkill、forktest、forktree、cowtest，预期输出、进程回收和内存检查均通过。联调时还在临时源码副本中检查过容量取整边界、真正耗尽物理页后的分配回滚、部分 VMA 清理、连续 COW 复制、COW 页深拷贝及原只读页保护；历史记录给出的日志目录为 `/tmp/lab5-all-fixes-regression-final/`，当前环境已没有该目录。当时使用的补充脚本也未保留在当前仓库中，因此本节给出的复验命令全部使用现有构建目标。

对模块二而言，我主要核对 waitkill 的等待中断、forktest 中 32 个子进程逐一运行和回收，以及 cowtest 中子进程写入后父进程数据保留。cowtest 实际输出的子值为 2222、父值为 1111，末行为 `cowtest pass.`；它同时依赖 C 的 COW 处理和我的启动、等待、回收接口。


#### exec 输入和退出码写回的补充检查

联调时我还在临时副本中构造了用户 exec：无效 ELF 和溢出的表偏移应返回错误并保留当前程序；成功替换的镜像长度为 9001 字节，目标程序通过系统调用退出为 77，父进程等待到相同退出码。另将退出码输出放在跨两页的位置，核对 COW 私有化和写回，分配不足时核对 exec 的退出及父进程继续运行。

这些临时用例的输出分别包含 `B wait cross-page/COW and invalid exec: PASS`、`B staged user exec (9001 bytes): PASS` 和 `B exec out-of-memory exit and parent survival: PASS`。其中，读取无效输入失败与释放旧地址空间后装载失败采用不同处理，检查的是原进程和父进程的实际去向，而非只看 exec 的一个返回值。

上述结果来自临时联调用例的历史记录。当前仓库没有对应测试源码、完整日志或截图，不能仅凭这三条摘录独立复验；复现时需重建用户 exec 镜像、跨页写回地址与内存不足条件。它们作为补充记录，不计入原课程评分结果。

### 5.4 杨茜茹整合复验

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

![普通 fork 与 COW 两版的课程评分](images/yang-retest-a31520b-grade.png)

图　普通 `fork` 和 COW 两版的 `forktest` 均通过原评分检查，两版总分均为 `130/130`。

![COW 版 forktest 串口与内存检查](images/yang-retest-a31520b-forktest.png)

图　编号 24 的字符被其他子进程输出插开。随后 `forktest` 完成，全部用户进程退出，内存检查通过。

### 5.5 验证覆盖与材料完整性

按实验模板与手册要求，现有材料覆盖情况如下：

| 要求 | 当前材料 | 尚未覆盖的部分 |
| --- | --- | --- |
| 编译并运行用户程序 | 完整构建及 hello 的文字记录；cowtest、forktest 截图同时展示程序运行和回收检查。 | hello 默认启动未单独保留截图。 |
| 课程评分 | 两版 `130/130` 的评分截图，记录了用例适配范围。 | 截图对应所标注提交，不自动证明之后每次变更均重新评分。 |
| 系统调用进入与返回 | getpid 的 ecall、内核分发及 sret 截图；另有首次用户返回的寄存器文字记录。 | 首次用户 sret 缺独立截图。 |
| 双重 GDB 与 QEMU 处理流程 | 客体 GDB 记录、QEMU 4.1.1 源码分析及宿主断点操作方法。 | 宿主 GDB 实际命中 helper 的完整记录仍缺，不能标为全部完成。 |
| COW 设计和状态转换 | 本章设计、状态表/图、当前实现与 cowtest 写隔离截图。 | 没有 Linux Dirty COW 原漏洞复现，也没有统一条件下的性能实测。 |
| 临时边界用例 | 修复记录与输出摘要。 | 部分脚本和临时日志未保留，当前仓库不能直接运行全部历史边界用例。 |

---

## 六、实验总结与收获

### 对操作系统的理解

本实验把进程管理、虚拟内存和异常处理放在同一条执行路径中。我们认为下面这些知识点最重要：

| 实验中的知识点 | 对应 OS 原理及含义 | 联系与本实验的具体差异 |
| --- | --- | --- |
| ecall、系统调用分发表与用户库 | 系统调用提供受控的特权服务入口，ABI 规定请求与结果的表示方式。 | RISC-V 提供异常与返回机制，调用号和寄存器用途由本工程定义。本实验用 a0 传调用号，不能直接套用其他系统的调用约定。 |
| ELF 装载、BSS 和用户栈 | 程序是静态文件，进程是拥有地址空间和执行状态的运行实体；装载器把文件描述转换为内存映像。 | `p_filesz` 对应文件内容，`p_memsz` 还包含应清零的空间。本实验从内核嵌入的 ELF 主动复制页面，未实现文件支持的按需装载。 |
| 两套栈、trapframe 与 context | 特权切换需要保存被中断现场，进程切换需要保存内核调用上下文。 | trapframe 保存用户或内核异常现场，context 用于 `switch_to()` 的被调用者保存寄存器。二者不能互换，首次进入 U 态也需要完整用户帧。 |
| fork、exec 与 PCB | fork 创建新执行实体，exec 在已有进程中替换程序映像。 | fork 产生新 PCB 和 PID，父子返回值不同；exec 保留进程身份并替换 mm 和返回入口。本实验 exec 接收内存中的 ELF，不按文件路径查找程序。 |
| VMA、页表与地址空间隔离 | VMA 表示合法访问区间与策略，页表表示实际地址转换和硬件权限。 | VMA 可写不代表当前 PTE 可写或页面已存在。COW 会暂时清 PTE 的 W 位，用户输入与输出还要检查实际叶映射。 |
| COW 与页面共享 | 用写保护延迟复制，在保持私有地址空间语义的同时节省数据页复制成本。 | 父子各有 mm 和页表，物理页暂时共享；原只读页不能因写请求而获得写权限。`CLONE_VM` 则共享整个 mm，与 COW 不同。 |
| mm_count 与 Page.ref | 引用计数管理共享对象的生命周期，最后引用消失时才释放资源。 | 前者统计 mm 的进程引用，后者在用户数据页路径中统计映射引用。COW 普通 fork 可让两个 mm 各自引用数为 1，却指向同一数据页。 |
| exit、wait、僵尸与孤儿 | 退出状态需要保留给父进程；父子同步和资源释放分阶段进行。 | exit 释放用户 mm 引用并留下退出码，wait 写回成功后释放栈和 PCB；孤儿转交 init。当前 wait 用 pid=0 表示任意子进程，不能照搬 Linux 的 pid=-1。 |
| yield、时钟、kill 与调度 | 可运行状态、调度请求和实际上下文切换是不同步骤。 | `need_resched` 在用户返回检查点触发轮转，`PF_EXITING` 在检查点触发退出。调度器扫描 proc_list；运行中的进程也使用 `PROC_RUNNABLE`，没有单独的 RUNNING 枚举。 |
| 页表修改与 TLB | TLB 缓存地址转换，修改内存中的页表后需要让处理器看到新权限。 | 本实验以本 hart 的 `sfence.vma` 刷新转换，未实现跨核 shootdown。只改 PTE 而保留旧可写缓存，会破坏 COW。 |

### OS 原理中重要但本实验尚未覆盖的内容

| 知识点 | 重要性与当前范围 |
| --- | --- |
| 多核同步、内存序与原子性 | 多个 CPU 可以同时修改进程树、页表和引用计数。本实验按单核模型使用关中断区，不能直接推广到 SMP。 |
| 跨核 TLB 一致性 | 某核撤销共享地址空间的映射后，其他核也需停止使用旧转换；本实验没有 IPI 与 shootdown 协议。 |
| 普通按需分页、换页与页面回收策略 | 用缺页按需建立匿名页或调入文件页，并在内存压力下置换页面。本次主动装载段和栈，新增的可恢复用户缺页主要是 COW。 |
| 文件系统、文件描述符与动态链接 | 实际 exec 通常要经过路径查找、权限检查和共享库装载；本实验的程序预先嵌入内核，不涉及这条完整链路。 |
| 完整信号与线程语义 | 信号有投递、屏蔽、处理和默认动作，线程还涉及共享资源与同步。本实验 kill 只是设置退出标志，`CLONE_VM` 也不等于完整线程库。 |
| 调度公平性与性能评估 | 更复杂的调度需要考虑优先级、响应时间和长期公平性。本实验主要验证可运行进程能够切换，尚无工作负载统计或性能对比。 |
| 死锁、权限凭据与资源配额 | 这些机制约束复杂资源竞争和不同用户的访问。本实验没有完整实现相应检测、身份认证及隔离策略。 |

### 模块二的实现体会

**记录人：** 2411824-于蕾

首次用户进程让我把“装入程序”和“开始执行”分开理解。ELF 页、页表和栈都正确，只说明进程映像已经准备好；CPU 是否进入 U 态，还取决于陷入帧、sscratch 和 sret。单步前后观察 PC 与用户栈，才能把内存中的状态和执行流对应起来。

exec 和 wait 都有明确的先后界限。exec 的输入属于旧 mm，必须先暂存再释放；wait 的输出可能失败，必须先写回再回收僵尸。把失败后的状态写入规格后，生成代码中的悬空指针、重复回收和错误返回就更容易核对。SLOB 缓存问题也提醒我们，空闲页减少不一定是泄漏，需要同时检查活跃对象和物理页归属。

### 模块三与写时复制的体会

**记录人：** 2413921-程子涵

COW 保持的是父子私有地址空间的语义，实际共享的是暂时只读的数据页。mm 引用与页引用分开管理后，创建、写缺页、exec 和退出仍能复用页表插入/撤销接口，不必为每种生命周期操作另写一套物理页回收。

重复 fork 暴露的标记丢失说明，首次父子共享通过后，还要检查已经处于中间状态的页如何再次转换。遗漏 COW 标记会在下一次写入时变成不可恢复缺页；遗漏父映射降权则可能不报错，却让父写入影响子进程。因此测试必须同时检查写者读回值与另一侧原值，并把已存在的共享状态作为输入。

失败回收同样依赖数据结构的顺序。先建 VMA 再建页映射，`exit_mmap()` 才能在失败时按区间找到页面；随后 `put_pgdir()` 释放根页表，`mm_destroy()` 销毁 VMA 和 mm 描述。这个顺序来自各接口的职责，不能简单认为“把所有 free 都调用一遍”就完成了回滚。

### AI 协作开发的经验

我们先把仓库中的函数签名、结构体和寄存器约定放进 `[RELY]`，再用 `[GUARANTEE]` 限定修改范围，用 `[SPECIFICATION]` 写出前置条件、成功状态、失败状态和边界 Case。接口由仓库决定，不能因为模型熟悉另一个版本的 ucore，就直接使用 `cr3`、不同的 wait 语义或不存在的宏。

| 实际遇到的问题 | 对提示词和检查方式的改进 | 收获 |
| --- | --- | --- |
| 用户系统调用封装读取不足的可变参数，并用 8 字节存储写入 int | 明确五个参数槽和 RV64 位宽，改用固定参数与寄存器约束。 | “能编译”不能证明汇编操作数与 C 对象宽度正确。 |
| 模块对象编译通过，但整机缺少 exec/wait 符号 | 列明当前基线、已有依赖和未提供接口，分别记录对象、链接与运行结果。 | 多人协作要先对齐接口，再判断错误属于实现还是尚未合入的依赖。 |
| 首次用户返回、BSS 和栈映射没有同时接好 | 将模块二拆为六项任务，逐项规定陷入帧、装载偏移、清零和失败提交状态。 | 拆分依据应是可检查的状态变化，而不是只按文件长度拆任务。 |
| 已有 COW 页再次 fork 丢标记，退出码写回涉及共享页 | 增加中间状态和内核代写的 Case，检查已有权限、引用和调用路径。 | 提示词需要覆盖“再次执行”与跨模块访问，不能只列第一次成功路径。 |
| 评分通过但独立脚本认为少一行子进程输出 | 保留串口原文，对照逐字符 sys_putc 和调度分析交错。 | 先理解测试断言的含义，区分内核行为错误与文本匹配限制。 |

AI 能帮助整理接口、解释报错并提出排查方向，但最终还要逐项对照代码和运行材料。我们将编译、客体调试、源码分析及尚未补齐的宿主断点记录分别标注；结论只写到现有证据能够支持的范围。
