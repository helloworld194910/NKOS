# 操作系统实验报告

## 实验基本信息

| 项目 | 内容 |
|------|------|
| **实验名称** | Lab6 进程调度 |
| **小组成员** | 2412790-杨茜茹、2413921-程子涵、2411824-于蕾 |
| **完成日期** | 2026-12-21 |

### 小组分工

**练习分工：**

| 成员 | 负责的练习/模块 |
|------|----------------|
| 2412790-杨茜茹 | Lab2–5 公共依赖迁移、功能模块一（`alloc_proc` 与时钟节拍更新、调度框架六问）、框架独立验证 |
| 2413921-程子涵 | 功能模块二 Round Robin、功能模块三 Stride Scheduling 及策略切换验证 |
| 2411824-于蕾 | Challenge 1（FIFO、SJF 与长短任务定量对照）、最终集成与调试、报告汇总与评分复测 |

**实验报告分工：**

| 成员 | 撰写的报告内容 |
|------|----------------|
| 2412790-杨茜茹 | 第三章整体逻辑分析、功能模块一及调度框架六问、5.1 调度框架验证、总结中个人体会 |
| 2413921-程子涵 | 功能模块二、功能模块三及其完整提示词说明、5.2/5.3 运行验证与课程评分、总结中个人体会 |
| 2411824-于蕾 | Challenge 1 实验设计与结果分析、5.4/5.5 对照实验与集成验证、实验知识点总结、全文整合与提交 |

---

## 一、实验目的

本实验的主要目的是：

1. 理解操作系统的进程调度管理机制，掌握进程状态、就绪队列、时间片与重新调度标志之间的协作关系，能够跟踪“时钟中断 → 调度请求 → `schedule()` → 进程切换”的完整路径。
2. 熟悉 ucore 基于 `struct sched_class` 与 `struct run_queue` 的调度器框架，理解“机制与策略分离”的设计思想，并实现缺省的时间片轮转（Round Robin）调度算法。
3. 基于同一调度器框架实现 Stride Scheduling 调度算法，理解进程优先级、步长与 CPU 时间份额之间的关系，并正确处理 32 位无符号整数回绕。
4. 在统一接口下扩展 FIFO、SJF 等调度策略，设计可重复的计时负载，定量比较不同算法在首次响应时间、周转时间等指标上的差异。
5. 学会先写清需求和提示词，再让 AI 生成代码，最后用测试和实际运行结果检查。

---

## 二、实验环境

| 成员 | AI 编程工具 | 底层模型 | 备注 |
|------|------------|---------|------|
| 2412790-杨茜茹 | Codex | GPT-6.3 Astra（轻度） | WSL、Make、QEMU virt |
| 2413921-程子涵 | Codex | GPT-6 | WSL Ubuntu、RISC-V GCC 14.2.0、QEMU 4.1.1、GDB 17.1 |
| 2411824-于蕾 | Codex | GPT-6 | WSL Ubuntu、RISC-V GCC 15.1.0、QEMU 4.1.1、RISC-V GDB 16.3.90 |

**说明：**

- 三人的实验均基于 ucore RISC-V 分支，在 WSL Ubuntu 下使用 `make`、RISC-V GCC、QEMU `virt` 机器与 GDB 完成构建、运行和调试。
- 本机工具链处理 `fence.i` 指令时需要显式带上 `zifencei` 扩展，后面的命令统一使用 `CC=riscv64-unknown-elf-gcc -march=rv64gc_zicsr_zifencei`；不同成员的工具链版本与路径差异已在第五章相应验证步骤中说明。
- 计时口径以内核 `ticks` 为准，原工程 `sys_gettime()` 按每 tick 10 ms 换算；QEMU 日志与宿主机单元测试分别用于验证调度接口和真实进程调度行为。

---

## 三、实验整体逻辑分析

### 3.1 本章节的逻辑主线

Lab5 已经能够创建、装载、运行和回收用户进程，但调度逻辑直接嵌在公共流程中，所有的调度需求都围绕“从全局进程链表中找一个可运行进程”展开。Lab6 的核心变化是把“哪些进程可以运行”和“下一次选择谁运行”拆成两个层次：前者由调度器框架维护的就绪运行队列表示，后者由可插拔的调度类实现。

为了实现这一点，本章在进程控制块中增加了 `need_resched`、`rq`、`run_link`、`time_slice`、`lab6_run_pool`、`lab6_stride`、`lab6_priority` 等字段；定义了 `struct sched_class` 函数指针表与 `struct run_queue` 运行队列；并在 `kern/schedule/sched.c` 中实现通用的 `sched_init()`、`wakeup_proc()`、`schedule()` 和 `sched_class_proc_tick()`。调度的大致过程是：进程就绪时入队，时钟节拍到来时由当前调度类更新 `time_slice` 并在必要时设置 `need_resched`，用户态陷入返回前或主动让出、阻塞、退出时进入 `schedule()`，由调度类完成下一进程选择，最后通过 `proc_run()` 切换上下文。

这样，RR、Stride、FIFO、SJF 只要实现同一组 `sched_class` 回调，就能共用进程管理、中断处理和上下文切换代码。框架不关心具体策略，具体策略也不用改通用调度流程，这就是本章所说的“机制与策略分离”。

### 3.2 功能的逐步实现

整个实验的大致顺序是：先把前几章的代码补回来让系统能跑用户程序，再接通调度框架，然后实现 RR 和 Stride，最后扩展其他策略并做集成验证。

1. **补回前几章的代码。** 我先以 Lab6 的代码为底稿，补回 Lab2–5 的物理页管理、页表与虚拟内存、Trap 与系统调用、用户进程创建回收、地址空间复制和上下文切换，并核对 `gettime_msec`、`lab6_setpriority` 等系统调用路径。只有调度器能够运行真实的用户进程，后续的时间片和优先级验证才有意义。
2. **完成 Lab6 初始化和节拍入口。** 在 `alloc_proc()` 中初始化新增调度字段，保证 PCB 在入队前处于确定状态；在 `interrupt_handler()` 的 `IRQ_S_TIMER` 分支重设下次时钟、递增 `ticks` 并调用 `sched_class_proc_tick(current)`，把时钟节拍交给调度框架，而不是在中断中写死某个策略。
3. **实现通用调度流程并接入 RR。** 按 Lab6 的入队、选取、出队接口实现 `schedule()`，排除 `idleproc` 并处理空队列回退；随后在 `default_sched.c` 中实现 `RR_init`、`RR_enqueue`、`RR_dequeue`、`RR_pick_next`、`RR_proc_tick`，注册 `default_sched_class`。通过 QEMU 中的进程轮转、GDB 切换记录和宿主机边界测试验证时间片轮转。
4. **切换并实现 Stride。** 在 `default_sched_stride.c` 中基于斜堆 `libs/skew_heap.h` 实现 Stride 的六个回调，处理权重、步长、32 位无符号回绕和重新入队保留累计 stride 等细节；在 `sched_init()` 中把绑定切换到 `stride_sched_class`，用 `priority` 负载和长程选取测试验证份额与权重的关系。
5. **扩展其他策略并定量比较。** 在统一接口下新增 FIFO 与 SJF，设计长任务 4,800 万次循环、短任务各 480 万次循环的基准负载，在长任务先创建和短任务先创建两组顺序下比较首次响应时间与周转时间，说明不同算法的适用范围及非抢占语义。
6. **最终集成与回归验收。** 把补回的前几章代码和 RR、Stride、Challenge 1 合到一起，分别启动各策略核对启动绑定、原版 `priority` 行为、进程退出和内存回收；最后在不启用基准和策略宏的配置下运行课程 `make grade`，同时回归 RR 与 Stride 两个调度类的接口测试。

---

## 四、实验内容与实现

### 功能模块一：调度器框架准备、代码更新与理解

**负责人：** 2412790-杨茜茹

#### 模块功能描述

**需要实现/修改的函数：**

```c
static struct proc_struct *alloc_proc(void);        // kern/process/proc.c
void interrupt_handler(struct trapframe *tf);       // kern/trap/trap.c
void schedule(void);                                // kern/schedule/sched.c
```

**功能说明：**

我先以 Lab6 的代码为底稿，补回了前几章的物理页、页表、COW、进程创建与回收、Trap 和上下文切换等功能。迁移时也核对了 `gettime_msec` 和 `lab6_setpriority` 到系统调用表的路径：前者让子进程能够获取运行时间，后者用来设置进程的调度权重。调度类封装和 `priority` 用户程序保持 Lab6 原样。

`alloc_proc()` 在保留原有 PCB 字段初始化的基础上，将 `rq` 置空，分别用 `list_init()` 和 `skew_heap_init()` 初始化 `run_link` 与 `lab6_run_pool`，把 `time_slice`、`lab6_stride` 置零，并将 `lab6_priority` 设为 1。分配 PCB 时进程尚处于 `PROC_UNINIT` 状态，还未就绪，因此这里只初始化节点而不把进程加入运行队列；等 `wakeup_proc()` 修改状态后才有机会入队。`lab6_set_priority()` 会把传入的 0 改为 1，策略代码里也要处理直接传入零权重的测试 PCB。

`interrupt_handler()` 的 `IRQ_S_TIMER` 分支需要重新设置下一次时钟事件、递增 `ticks`，并在 `current` 有效时调用 `sched_class_proc_tick(current)`，由当前调度类决定何时消耗时间片和设置重新调度请求。如果把每次时钟中断都直接设为需要重新调度，调度类就无法控制进程连续运行的时间片长度，也就无法区分轮转和不同粒度的调度策略。

`schedule()` 是通用调度流程的核心：它在关闭本地中断保护下清除当前进程的 `need_resched`，按当前状态决定是否重新入队，调用调度类选取下一进程并摘除，队列为空时回退到 `idleproc`，最后仅在 `next != current` 时调用 `proc_run()` 切换上下文。这样，调度类只需要实现队列维护和选择策略，进程切换与中断保护仍由框架统一负责。

#### Spec 与最终提示词

这三个任务的提示词都是先写清规格，再让 AI 生成代码，完整内容见[调度框架提示词](prompt.md#功能模块一-调度框架)。每份提示词分为四部分：

- **[PROMPT]** 明确任务目标、允许修改的唯一文件与函数范围、必须保留的课程标记，以及把 `YOUR CODE` 替换为学号 `2412790` 的要求，并要求输出修改点、验证命令、结果和仍需队友接入的依赖。
- **[RELY]** 列出已存在的依赖，例如 `proc.h` 的六个调度字段、`list_init()`/`skew_heap_init()`、`lab6_set_priority()` 的零值处理、`sched_class_proc_tick()` 对 idle 的特判以及 trap 返回路径。
- **[GUARANTEE]** 规定必须保持的不变量与禁止事项：保留前序 PCB 初始化、创建阶段不提前入队；每次定时器中断只重设时钟并转发一次节拍；`schedule()` 必须保存并还原本地中断状态、不重复入队或摘除、正确处理空队列与 `idleproc`。
- **[SPECIFICATION]** 用前置条件、后置条件和具体测试场景描述边界，例如分配失败不得解引用空指针、`current` 为空时只维护时钟、当前进程仍可运行时重新参与选择、睡眠和僵尸进程不入队等。

范围和条件写清楚之后，AI 不容易改错地方，也不会动到评分脚本、Makefile 或其他成员的代码。

#### 实现迭代过程

框架接入前后改了两轮：

##### 第一次迭代：修复补丁拼接导致的语法错误

**遇到的问题：**

- 第一次构建在 `sched.c` 第 88 行的左花括号处报错。检查补丁发现原文件末尾以单行注释结束，缺少换行，拼接后紧随其后的函数声明也被注释掉。错误表面上是语法问题，实际原因是生成补丁时没有保留文件末尾的换行符。

**问题解决策略：**

- 将函数声明移到独立一行并补齐换行，重新构建后通过编译。由此也确定了后续合并时的检查习惯：补丁应用成功并不代表代码语义正确，必须重新编译并结合实际调用点检查。

##### 第二次迭代：验证框架路径并分离策略实现

**遇到的问题：**

- 链接阶段只报告 `default_sched_class` 未定义，此时正式 RR 调度类尚未接入；这说明公共框架已经能编译到链接阶段，但缺少策略符号，无法直接运行用户程序验证框架。

**问题解决策略：**

- 在临时副本中接入一个仅用于验证调用路径的简化调度类，检查用户程序能否运行到退出和内存回收结束，并保留正式策略的份额和时间片检查到集成阶段。验证日志显示时钟回调 `A: tick reached scheduler` 被触发，`priority` 的五个子进程正常返回，累计工作量依次为 408000、408000、412000、408000、400000，父进程时间均为 2020 ms，最后输出 `all user-mode processes have quit.` 和 `init check memory pass.`。这说明初始化、时钟节拍、调度框架和回收路径已经接通，而具体的 RR/Stride 正确性由后续模块独立验证。

**最终结果：**

- 前几章的源文件编译通过，`make -B -k -j1 -C code` 能完成框架构建；
- 临时调度类在 QEMU 中完成独立验证：内存自检、时钟回调、`priority` 五个子进程运行、退出和内存回收全部通过（见 [5.1](#51-调度框架独立验证)）；
- 我补的 `alloc_proc()`、`interrupt_handler()`、`schedule()` 在接入 RR/Stride 后通过了课程 `make grade`，得分 60/60。

**关键改进点总结：**

1. **明确初始化边界**：创建 PCB 时只初始化调度节点和默认值，不提前入队；入队时机统一交给 `wakeup_proc()` 和 `schedule()`。
2. **统一节拍入口**：时钟中断只调用 `sched_class_proc_tick()`，把时间片策略留给调度类，避免在中断处理中写死算法。
3. **在提示词中写清不变量和边界条件**：将文件范围、保留标记、空队列、失败回滚、中断开关状态等要求写入 `[GUARANTEE]` 与 `[SPECIFICATION]`，减少生成代码对框架状态的破坏。

---

### 练习：调度器框架六问

**负责人：** 2412790-杨茜茹

**1. 调度类结构体 `struct sched_class` 中每个函数指针的作用和调用时机是什么？为什么使用函数指针而不是直接实现固定的调度函数？**

`struct sched_class` 包含 `name` 和五个函数指针：

- `const char *name`：调度类的名称。`sched_init()` 通过 `cprintf("sched class: %s\n", sched_class->name)` 输出实际绑定的策略，从启动日志可以直接看出当前内核用的是哪种算法。
- `void (*init)(struct run_queue *rq)`：在调度类绑定之后调用，负责初始化运行队列的容器状态。RR 用它初始化 `run_list` 循环链表并把 `proc_num` 清零，Stride 用它把堆根 `lab6_run_pool` 置空并清零计数；两者都需要显式设置 `max_time_slice`。
- `void (*enqueue)(struct run_queue *rq, struct proc_struct *proc)`：在进程变为 `PROC_RUNNABLE` 需要进入就绪集合时调用，主要入口是 `wakeup_proc()` 和 `schedule()` 中当前进程仍可运行时的重新入队。调度类负责检查重复入队、更新队列归属、维护就绪节点以及必要的时间片初始化。
- `void (*dequeue)(struct run_queue *rq, struct proc_struct *proc)`：框架在选中下一进程之后调用 `sched_class_dequeue(next)` 摘除候选者，或者在进程离开就绪状态时维护队列。它负责从容器中移除节点、清理节点链接、将 `proc->rq` 置空并递减 `proc_num`。
- `struct proc_struct *(*pick_next)(struct run_queue *rq)`：在 `schedule()` 中调用，返回下一个要运行的进程候选；队列为空时返回 `NULL`。RR 取链表队首，Stride 取斜堆堆顶中 `lab6_stride` 最小的进程，并在这里推进选中进程的 stride。
- `void (*proc_tick)(struct run_queue *rq, struct proc_struct *proc)`：每次时钟中断通过 `sched_class_proc_tick(current)` 进入，普通进程由当前调度类的 `proc_tick` 处理，用于消耗 `time_slice` 并在耗尽时设置 `need_resched = 1`。

用函数指针的主要目的，是把调度机制和具体策略分开，也相当于用 C 语言模拟面向对象的接口多态：通用的 `sched_init()`、`wakeup_proc()`、`schedule()` 和 `sched_class_proc_tick()` 只依赖这组统一的函数签名，不关心队列是链表还是斜堆、选择规则是 FIFO 还是最小 stride。新增算法只需实现同一个结构体并替换 `sched_class` 指针，不需要修改进程管理、中断处理或上下文切换代码，便于扩展 RR、Stride、FIFO、SJF 等策略，也便于将通用调度流程与评分测试解耦。

**2. 比较 lab5 和 lab6 中 `struct run_queue` 的差异，说明为什么 lab6 的运行队列需要同时支持链表和斜堆两种数据结构。**

Lab5 中没有独立的调度类和运行队列抽象，`schedule()` 直接沿着全局进程链表 `proc_list` 逐个检查进程状态，寻找 `PROC_RUNNABLE` 的进程。全局进程表同时包含睡眠、僵尸以及内核线程等所有进程，调度器每次都要遍历整张表；选择顺序又取决于进程在全局链表中的位置，既不好直接表示“就绪队列”，也不方便扩展优先级或虚拟时间策略。

Lab6 新增了 `struct run_queue`：

```c
struct run_queue {
    list_entry_t run_list;            // 就绪进程的循环双向链表
    unsigned int proc_num;            // 就绪进程数量
    int max_time_slice;               // 最大时间片
    skew_heap_entry_t *lab6_run_pool; // Stride 使用的斜堆根指针
};
```

对应的 `struct proc_struct` 增加了 `rq`、`run_link`、`time_slice`、`lab6_run_pool`、`lab6_stride`、`lab6_priority` 等字段。运行时 `rq` 只把已经处于可运行状态的进程作为成员，睡眠和僵尸进程不会出现在就绪队列中；`proc_num` 记录队列长度，`max_time_slice` 统一记录时间片上限。

需要同时支持链表和斜堆，是因为两种策略对容器的操作需求不同：

- RR 需要按入队顺序轮转：入队在队尾、选择在队首、出队在队首，使用侵入式循环双向链表 `run_list` 可以在常数时间内完成，并且天然支持“当前进程时间片用完或主动让出后重新排到队尾”。
- Stride 需要每次选出最小 `lab6_stride` 的进程，并在入队、出队时动态维护顺序。`libs/skew_heap.h` 提供的斜堆是一种自调整优先队列，插入和删除均摊 O(log n)，堆根就是最小 stride 的进程；相比每次线性扫描优先队列，更适合进程数量较大的场景。

两种数据结构放在同一个 `run_queue` 和同一个 `sched_class` 接口下，进程 PCB 同时预留了链表节点 `run_link` 和斜堆节点 `lab6_run_pool`，但同一时刻只有当前绑定的策略使用其中一种节点。这样不同算法共享同一套框架和测试入口，`idleproc` 则由 `sched_class_enqueue()` 统一排除，不进入普通就绪队列。

**3. 分析 `sched_init()`、`wakeup_proc()` 和 `schedule()` 在 lab6 中的实现变化，说明这些函数如何与具体调度算法解耦。**

- **`sched_init()`**：Lab6 中它不再承担具体调度算法的实现，而是先初始化 `timer_list`，选择并绑定 `sched_class`，再让全局 `rq` 指向静态队列 `__rq`，设置 `rq->max_time_slice = MAX_TIME_SLICE`，调用 `sched_class->init(rq)` 初始化具体容器，最后打印调度类名称。还没接入 Stride 时这里绑定 `default_sched_class`；最后整合时改成按编译宏选择：默认绑定 `stride_sched_class`，定义 `LAB6_SCHED_RR` 时绑定 `default_sched_class`，定义 `LAB6_SCHED_FIFO` 或 `LAB6_SCHED_SJF` 时绑定对应策略，并检查互斥的宏组合。
- **`wakeup_proc()`**：首先断言进程不是僵尸，再用 `local_intr_save()` 关闭本地中断保护队列操作。只有进程当前不是 `PROC_RUNNABLE` 时才把它置为可运行、清除 `wait_state`，并在 `proc != current` 时调用 `sched_class_enqueue(proc)`；如果唤醒了已经可运行的进程，只打印告警而不重复入队。非当前进程（例如父进程唤醒子进程、等待事件完成唤醒睡眠进程）在这里进入对应调度类的队列；当前进程不需要入队，因为它会在后续 `schedule()` 中作为 `current` 按状态处理。最后恢复中断状态。
- **`schedule()`**：先保存并关闭本地中断，清除当前进程的 `need_resched`；如果当前进程仍是 `PROC_RUNNABLE`，调用 `sched_class_enqueue(current)` 把它重新放回就绪队伍（RR 会排到队尾，Stride 会把其累计 stride 继续放入斜堆）。随后调用 `sched_class_pick_next()` 得到候选者，候选非空时再由框架调用 `sched_class_dequeue(next)` 摘除；候选为空时回退到 `idleproc`。接着递增 `next->runs`，只有 `next != current` 时才调用 `proc_run(next)` 做上下文切换，恢复执行流后再还原本地中断状态。

三个函数都与具体策略解耦：`sched_init()` 只负责“选类并初始化”，`wakeup_proc()` 只负责“把非当前就绪进程交给入队接口”，`schedule()` 只负责“重新入队当前可运行进程 → 选取 → 摘除 → 切换”的固定流程。这些函数里没有针对 RR 或 Stride 的队列操作，具体入队尾、比较 stride、更新时间片等细节都封装在 `sched_class` 回调和 `sched_class_proc_tick()` 中，因此框架可以同时服务多种调度算法。

**4. 描述从内核启动到调度器初始化完成的完整流程，并分析 `default_sched_class` 如何与调度器框架建立关联。**

启动流程如下：

1. `kern_entry` 进入 `kern_init()`，先清空内核数据段 `edata` 到 `end`，再初始化控制台 `cons_init()`、打印内核信息并初始化设备树 `dtb_init()`。
2. 依次调用 `pmm_init()` 初始化物理内存管理、`pic_init()` 与 `idt_init()` 初始化中断控制器和中断描述符表、`vmm_init()` 初始化虚拟内存管理。
3. 调用 `sched_init()`：初始化 `timer_list`，选择并绑定调度类指针 `sched_class`，令 `rq` 指向静态运行队列 `__rq`，设置 `max_time_slice = MAX_TIME_SLICE`（即 5），调用 `sched_class->init(rq)`，并打印 `sched class: %s`。
4. 调用 `proc_init()`：创建 `idleproc` 和 `initproc` 等初始进程并完成 PCB 与初始状态设置，使系统具备可调度的基本执行流。
5. 调用 `clock_init()` 设置并启动时钟中断，`intr_enable()` 开启全局中断，最后进入 `cpu_idle()`，在空闲循环中检查 `need_resched` 并按需调用 `schedule()`。

以 `default_sched_class` 为例，它通过下面几步和调度框架连起来：

- 在 `kern/schedule/default_sched.c` 中定义全局对象 `struct sched_class default_sched_class = { .name = "RR_scheduler", .init = RR_init, ... };`，各函数指针指向 RR 的五个实现；
- 在 `kern/schedule/default_sched.h` 中用 `extern struct sched_class default_sched_class;`（以及 `stride_sched_class`、`fifo_sched_class`、`sjf_sched_class`）对外声明；
- `kern/schedule/sched.c` 包含 `<default_sched.h>`，在 `sched_init()` 中让 `static struct sched_class *sched_class` 指向对应调度类对象（最初指向 `&default_sched_class`，整合后默认指向 `&stride_sched_class`）；
- 框架后续通过 `sched_class->init/enqueue/dequeue/pick_next/proc_tick` 间接调用这些函数，`sched_class->name` 则通过启动打印确认实际绑定结果。

**5. 绘制完整的进程调度流程图，包括时钟中断触发、`proc_tick` 被调用、`schedule()` 执行以及调度类各接口的调用顺序，并解释 `need_resched` 标志在调度过程中的作用。**

`need_resched` 是“已有待处理的调度请求”的标志。时钟中断到来时，若当前进程是 `idleproc`，`sched_class_proc_tick()` 直接将其 `need_resched` 置 1；普通进程由当前调度类的 `proc_tick()` 递减 `time_slice`，耗尽时置 1。用户态陷入返回前，trap 路径在检查 `PF_EXITING` 之后检查 `need_resched`，为真时显式调用 `schedule()`；内核态中断返回不检查该标志，因为本实验的内核线程不可抢占；`cpu_idle()` 则在循环中检查该标志。此外，进程主动调用 `do_yield()` 也会设置 `need_resched`，等待、退出和睡眠路径则会直接进入 `schedule()`。因此 `need_resched` 把“触发调度请求的时机”和“真正执行调度切换的时机”解耦，避免在中断上下文中直接切换进程。

```mermaid
flowchart TD
    A["时钟中断 IRQ_S_TIMER"] --> B["clock_set_next_event()<br/>++ticks"]
    B --> C{"current != NULL?"}
    C -->|否| Z["返回原执行流"]
    C -->|是| D["sched_class_proc_tick(current)"]
    D --> E{"current == idleproc?"}
    E -->|是| F["current->need_resched = 1"]
    E -->|否| G["sched_class->proc_tick(rq, current)"]
    G --> H{"time_slice 减为 0?"}
    H -->|否| Z
    H -->|是| F
    F --> I{"trap 是否从用户态陷入?"}
    I -->|否| J["返回内核；idle 在 cpu_idle 中检查 need_resched"]
    I -->|是| K{"PF_EXITING 置位?"}
    K -->|是| L["do_exit() 后进入 schedule"]
    K -->|否| M{"need_resched?"}
    M -->|否| Z
    M -->|是| N["schedule()"]
    J -->|idle 有请求| N
    L --> N
    N --> O["保存并关闭本地中断<br/>need_resched = 0"]
    O --> P{"current 仍为 PROC_RUNNABLE?"}
    P -->|是| Q["sched_class_enqueue(current)"]
    P -->|否| R["sched_class_pick_next()"]
    Q --> R
    R --> S{"next != NULL?"}
    S -->|是| T["sched_class_dequeue(next)"]
    S -->|否| U["next = idleproc"]
    T --> V["next->runs++"]
    U --> V
    V --> W{"next != current?"}
    W -->|是| X["proc_run(next) 切换上下文"]
    W -->|否| Y["恢复本地中断状态"]
    X -->|原执行流恢复后| Y
```

**6. 分析添加新的调度算法（如 Stride）时需要修改哪些代码，并说明当前的框架设计为什么便于切换调度算法。**

以添加 Stride 为例，需要完成以下步骤：

1. 在策略源文件（如 `default_sched_stride.c`）中实现 `sched_class` 规定的接口：`proc_stride_comp_f`、`stride_init`、`stride_enqueue`、`stride_dequeue`、`stride_pick_next`、`stride_proc_tick`；
2. 定义 `struct sched_class stride_sched_class`，填写类名 `stride_scheduler` 和五个函数指针；
3. 在 `default_sched.h` 中声明 `extern struct sched_class stride_sched_class;`，供 `sched.c` 引用；
4. 在 `sched_init()` 的绑定点选择该调度类（本项目采用编译期选择：默认 `stride_sched_class`，`LAB6_SCHED_RR` 选择 `default_sched_class`，扩展策略宏选择 FIFO 或 SJF）；
5. 清理旧产物后重新构建，通过启动时的 `sched class: ...` 打印确认实际绑定，再用 `priority`、宿主测试和课程 `make grade` 验证行为。

这样看，新增算法不需要修改 `schedule()`、`wakeup_proc()`、`sched_class_proc_tick()`，也不需要改动 `alloc_proc()`、Trap、系统调用或上下文切换代码。框架把策略差异全部收敛到 `sched_class` 接口与 `run_queue` 容器中，切换算法只需改变 `sched_class` 指针，因此既方便开发新策略，也便于在一个内核里保留多种策略供评分或对照实验使用。

---

### 功能模块二：Round Robin 调度算法

**负责人：** 2413921-程子涵

#### 模块功能描述

**需要实现/修改的函数：**

```c
static void RR_init(struct run_queue *rq);
static void RR_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void RR_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *RR_pick_next(struct run_queue *rq);
static void RR_proc_tick(struct run_queue *rq, struct proc_struct *proc);
```

**功能说明：**

我在 `code/kern/schedule/default_sched.c` 中实现时间片轮转调度，并注册 `default_sched_class`，类名为 `RR_scheduler`。

- `RR_init()` 使用 `list_init()` 初始化循环双向链表的哨兵节点 `rq->run_list`，清零 `proc_num`，并显式设置 `max_time_slice = MAX_TIME_SLICE`。课程测试会用全零的运行队列调用初始化，所以不能依赖框架事先写入时间片上限；初始化后立即调用 `RR_pick_next()` 应返回 `NULL`。
- `RR_enqueue()` 先根据 `proc->rq != NULL` 防止同一进程重复入队，并断言 `proc->run_link` 是独立节点；然后用 `list_add_before(&rq->run_list, &proc->run_link)` 将进程插在哨兵之前，即队尾。剩余时间片在 `(0, max_time_slice]` 范围内时原样保留，为 0、负数或超过上限时重置为上限。最后设置 `proc->rq = rq` 并递增 `rq->proc_num`。
- `RR_dequeue()` 先断言进程属于传入队列、节点已挂接且队列计数大于 0，再用 `list_del_init()` 摘除并重新初始化该节点，清空 `proc->rq` 并递减 `proc_num`。这样被摘除的进程之后可以合法地再次入队。
- `RR_pick_next()` 在队列为空时返回 `NULL`，否则用 `list_next(&rq->run_list)` 取队首节点，再通过 `le2proc(..., run_link)` 还原 PCB。它只返回候选，不在此处摘除节点，摘除工作由框架在 `schedule()` 中紧接着调用 `RR_dequeue()` 完成。
- `RR_proc_tick()` 每个时钟节拍最多将 `time_slice` 减 1，减到 0 时设置 `proc->need_resched = 1`；已经为 0 时保持 0 并继续请求调度。它不直接调用 `schedule()`，切换时机仍由框架控制。
- `default_sched_class` 将上述五个函数与名称 `RR_scheduler` 绑定，供 `sched_init()` 和课程评分代码调用。

框架方面，`idleproc` 由 `sched_class_enqueue()` 等封装排除在普通队列之外，队列为空时由 `schedule()` 选择 `idleproc`；按当前时钟设置，每个时间片 5 tick 约对应 50 ms 的内核计时。这样 RR 只需要关心链表队列和时间片，不重复实现上下文切换和中断保护。

#### Spec 与最终提示词

完整提示词见 [Round Robin 提示词](prompt.md#功能模块二-round-robin)。提示词先给出任务目标：“等待运行的进程按进入就绪队列的顺序获得 CPU，用完时间片后由公共框架重新入队，轮到下一名就绪进程”，然后限定只修改 `default_sched.c` 的 `lab6 function2` 区域、保留课程标记并把 `YOUR CODE` 替换为学号 `2413921`。`[RELY]` 列出 `sched.h` 的接口与 `run_queue`、`proc.h` 的 PCB 字段、`list.h` 的链表操作以及框架调用顺序；`[GUARANTEE]` 明确五个函数签名和“每个 PCB 至多属于一个队列、节点数/`proc_num`/归属一致”的不变量；`[SPECIFICATION]` 分别对五个函数给出前置/后置条件和边界用例，包括：

- 全零队列初始化后 `pick_next()` 返回 `NULL`；
- 剩余时间片为 3 时保留，为 0、负数或超过 5 时补到 5；
- 重复入队直接返回且不改变队列；
- 出队后节点初始化、`rq` 清空、计数减一；
- 队列为空时 `pick_next()` 返回 `NULL`；
- 时间片从 1 减到 0 时置位 `need_resched`，从 0 继续收到节拍时仍保持 0 并保持请求。

提示词还要求输出实际修改的接口、测试命令和结果，并分别指出队列轮转和 QEMU 启动分别由哪条输出验证。最终生成的实现满足这些要求，并在独立宿主机测试中补齐 `code/kern/mm` 头文件搜索路径后通过。

#### 实现迭代过程

##### 第一次迭代：解决工具链扩展与构建环境问题

**遇到的问题：**

- 我先按框架中 `pick_next()`/`dequeue()` 的调用顺序实现了五个接口，首次整机编译时，`fence.i` 汇编报缺少 `zifencei` 扩展；截图复测时，交互终端的 `PATH` 优先选中了旧版 SiFive 工具链，汇编器也无法处理显式的架构扩展选项。
- 独立宿主机测试最初因 PCB 依赖的头文件搜索路径不完整而无法编译。

**问题解决策略：**

- 固定使用 `/usr/bin` 下的 RISC-V GCC 14.2.0 及其配套工具，并在 `-march` 中显式传入 `-march=rv64gc_zicsr_zifencei`，重新清理构建后 RR 与 Stride 两种策略均成功链接并启动。
- 宿主机测试命令补充 `code/kern/mm` 等头文件搜索路径，随后编译通过并运行边界用例。

##### 第二次迭代：在 QEMU、GDB 与课程评分中核对行为

**遇到的问题：**

- 仅凭启动成功不能证明时间片轮转真正按 5 tick 发生，也不能证明调度类被评分代码正确调用；需要同时观察进程输出、GDB 切换轨迹和课程测试结果。
- 课程评分脚本首次运行时需要适配本机 GDB 与 QEMU 的目标寄存器协议，直接连接曾出现 `Truncated register 37 in remote 'g' packet`。

**问题解决策略：**

- 用 `timeout 15s` 运行 QEMU 并截取从 `sched class:` 到 `init check memory pass.` 的串口输出，确认启动打印 `RR_scheduler`、五个 `priority` 子进程累计工作量接近、输出 `sched result: 1 1 1 1 1` 且内存回收通过。
- 用 GDB 脚本在 `schedule()` 切换点打点，记录每 5 tick 的进程切换顺序。
- 使用适配脚本显式设置 `set architecture riscv:rv64` 并加载 `bin/kernel` 后再执行原评分 GDB 命令，最终两条策略测试均通过，得分 60/60。

**最终结果：**

- 编译通过，QEMU 启动打印 `sched class: RR_scheduler`；
- 原版 `priority` 正常轮转并退出，GDB 记录前三轮 `3 → 4 → 5 → 6 → 7` 每 5 tick 切换一次；
- 宿主机边界测试覆盖空队列、双进程轮转、重复入队、队列归属、合法剩余时间片保留、耗尽重调度和超限重置；
- 课程评分 `[Test RR Scheduler] PASS`，总分 60/60。

**关键改进点总结：**

1. 在 `RR_init()` 中显式设置 `max_time_slice`，兼容评分测试用全零运行队列调用初始化的场景；
2. 入队前检查 `proc->rq`，出队时用 `list_del_init()` 并校验归属与计数，保证链表节点、`proc_num` 和 PCB 归属三者一致；
3. 将“设置 `need_resched`”和“调用 `schedule()`”分开，使 RR 接口只处理时间片状态，不破坏框架的调度时机控制。

#### 练习与分析

**对照 Lab5 与 Lab6 的 `schedule()`：为什么这一改动是必要的？**

Lab5 的 `schedule()` 从当前进程所在位置开始沿全局 `proc_list` 查找 `PROC_RUNNABLE` 进程，选取顺序取决于全局进程链表的插入位置；睡眠进程、僵尸进程和各类内核线程都挂在同一张表里。Lab6 的 `schedule()` 则先判断当前进程是否仍为 `PROC_RUNNABLE`，若是则通过当前调度类重新入队，再调用 `pick_next()` 选择候选并由框架 `dequeue()` 摘除，最后按需调用 `proc_run()`。这样，队列维护和下一进程选择都交给调度类，框架只负责统一的保护与切换流程。

如果直接照搬 Lab5 的遍历算法，RR 的队首选择和 Stride 的斜堆最小 stride 选择都会被绕过；同时 Lab5 不维护 PCB 的 `rq` 归属和 `run_link` 状态，可能造成节点重复挂接、`proc_num` 与真实队列不一致，`wakeup_proc()` 入队和 `schedule()` 出队也无法正确配对。因此必须改为 Lab6 的入队—选取—出队接口流程。

**提示词生成的 RR 模块如何实现各项接口，关键链表操作和边界情况如何处理？**

实现主要围绕 `struct sched_class` 的五个回调展开：

- 运行队列使用 `rq->run_list` 作为循环双向链表哨兵，进程通过 PCB 内嵌的 `run_link` 挂接，不需要额外分配节点。
- 入队使用 `list_add_before(&rq->run_list, &proc->run_link)`，将新进程放在哨兵之前即队尾，使先入队者先获得 CPU；同时检查 `proc->rq != NULL` 防止重复入队，检查 `list_empty(&proc->run_link)` 确认节点独立。
- `RR_pick_next()` 使用 `list_next(&rq->run_list)` 和 `le2proc()` 取得队首 PCB，空链表返回 `NULL`，不改动队列状态；框架随后调用 `RR_dequeue()` 用 `list_del_init()` 摘除并复位节点，将 `proc->rq` 置空、`proc_num` 减一。
- 时间片只在 `(0, max_time_slice]` 内保留，防止刚唤醒或刚初始化的时间片为 0、负数或异常大；`RR_proc_tick()` 仅递减时间片并在耗尽时置位 `need_resched`，空闲进程由 `sched_class_proc_tick()` 单独处理，队列为空由 `schedule()` 回退到 `idleproc`。

**`make grade` 输出与 QEMU 中观察到的调度现象**

课程评分在临时副本中注入 RR 与 Stride 两组测试，在最终适配后的运行中得到：

```text
[Test RR Scheduler] PASS
[Test Stride Scheduler] PASS
Total Score: 60/60
```

完整评分记录见 [5.3](#53-stride-运行验证) 与[独立复测评分输出](logs/cheng-lab6-grade.txt)。

在 QEMU 中，启动日志打印 `sched class: RR_scheduler`。运行原版 `priority` 时，五个设置了 1～5 不同优先级的子进程在 RR 下获得的累计工作量集中在 82.4 万至 84.4 万次之间（截图数据为 836000、828000、824000、844000、828000），输出 `sched result: 1 1 1 1 1`，说明 RR 不按优先级分配份额，而是让可运行的同类进程大致均等运行。GDB 跟踪记录显示前三轮每次都是在 5 tick 时切换：tick 0 选 PID 3，tick 5 选 PID 4，tick 10 选 PID 5，tick 15 选 PID 6，tick 20 选 PID 7，之后每 5 tick 循环一轮（见[切换记录](logs/cheng-lab6-rr-trace.txt)）。

**Round Robin 调度算法的优缺点，以及时间片大小对系统性能的影响**

优点：

- 实现简单，只需维护 FIFO 就绪队列和剩余时间片；
- 对持续就绪的同类任务提供较好的公平性，每个任务在一个轮转周期内都能获得 CPU；
- 响应时间有上界：当有 `N` 个任务持续就绪且都以完整时间片执行时，一个任务最多等待其余 `N−1` 个时间片即可再次运行，适合交互式和多任务分时场景；
- 与具体进程优先级无关时行为可预测，不会出现高优先级任务长期饿死低优先级任务的情况（但也因此无法体现权重差异）。

缺点：

- 不考虑进程优先级和实际计算量，优先级不同的任务也获得近似相同的 CPU 份额；
- 对长短混合负载，队首长任务会按时间片轮转，虽然改善了短任务的首次响应，但所有任务的总周转时间不一定优于非抢占策略；
- 时间片切换带来上下文切换、缓存和 TLB 失效等开销，任务越多、时间片越短，开销占比越高；
- 在五个 `priority` 子进程的实验中，不同优先级的子进程工作量仍集中在 82.4 万至 84.4 万次，说明 RR 无法实现按权重分配 CPU。

时间片大小的影响：缩小时间片可以缩短其他任务等待轮转的最长时间，提高交互响应性，但会增加调度和上下文切换频率，降低有效吞吐；加大时间片可以减少切换开销，但会让排在长任务之后的任务首次响应变差，交互体验下降，极端情况下退化为接近 FIFO 的行为。本实验用 `MAX_TIME_SLICE = 5`、每 tick 约 10 ms 的默认配置得到约 50 ms 的片长，GDB 也验证了每 5 tick 触发一次切换；一次实测比较了相同时间片下的任务工作量，时间片敏感性另外结合调度规则分析。

**拓展思考：如果要让 AI 生成支持优先级的 RR 调度器，提示词应如何修改？当前实现是否支持多核调度？**

支持优先级的 RR 提示词应增加以下要求：

1. **数据结构与优先级映射**：明确每个优先级对应一个就绪队列，或使用能按优先级排序的队列结构，说明 `lab6_priority`（以及 0 值归为 1）到队列索引的映射和优先级范围；要求高优先级队列先于低优先级队列被选择。
2. **同级轮转规则**：同一优先级内仍保持队尾入队、队首选取和出队后重新入队；不同优先级之间要说明低优先级何时才能获得 CPU（例如严格优先级可能饿死，需要加入老化或时间片配额规则）。
3. **抢占与状态迁移**：明确高优先级任务被 `wakeup_proc()` 唤醒时是否立即抢占当前低优先级进程、如何设置 `need_resched`；当前进程剩余时间片是否保留；动态修改优先级时如何把进程从一个优先级队列迁移到另一个队列，并同步更新 `run_link`、`rq`、`proc_num`。
4. **边界与验收**：覆盖空队列、重复入队、单队列多进程、跨优先级唤醒、同级轮转、低优先级长期可运行时的防饿死策略，并输出不同优先级任务实际获得的 CPU 时间来验证比例或顺序。

当前实现**不支持多核调度**。它只有一个全局 `run_queue` 和全局 `sched_class` 指针，调度操作仅用 `local_intr_save()` 关闭本核中断保护，没有队列锁、每 CPU 运行队列、CPU 亲和性、负载均衡或跨核进程迁移机制；PCB 也没有记录当前所在 CPU。如果提示词要扩展到多核，需要补充：

- 每个 CPU 拥有独立的运行队列和当前进程指针，并用自旋锁保护共享队列，明确加锁边界和关中断/加锁的顺序；
- `proc_run()` 与上下文切换前后的锁释放规则，防止持锁切换；
- 跨核唤醒时选择目标 CPU 的策略、重调度通知（IPI）以及唤醒函数的锁顺序；
- 进程迁移时的取锁顺序、防止同一 PCB 同时挂在两个队列或两颗 CPU 上的不变量、亲和性约束和负载均衡策略；
- 验收场景包括并发唤醒、跨核迁移、负载均衡、各核 idle 回退以及锁竞争下的正确性。

---

### 功能模块三：Stride Scheduling 调度算法

**负责人：** 2413921-程子涵

#### 模块功能描述

**需要实现/修改的函数：**

```c
static int proc_stride_comp_f(void *a, void *b);
static void stride_init(struct run_queue *rq);
static void stride_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void stride_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *stride_pick_next(struct run_queue *rq);
static void stride_proc_tick(struct run_queue *rq, struct proc_struct *proc);
void sched_init(void);   // 切换默认绑定策略
```

**功能说明：**

我在 `code/kern/schedule/default_sched_stride.c` 中基于斜堆实现 Stride Scheduling，并注册 `stride_sched_class`，类名为 `stride_scheduler`。

- `proc_stride_comp_f()` 从两个斜堆节点通过 `le2proc(..., lab6_run_pool)` 取得 PCB，用 32 位无符号减法计算 `left->lab6_stride - right->lab6_stride` 并解释为模空间中的有向差：差为 0 表示相等，最高位为 1 表示左侧理论 stride 更小，返回 `-1`，否则返回 `1`。它只按差异方向比较，不直接比较两个无符号存储值，从而处理 32 位回绕。
- `stride_init()` 将 `rq->lab6_run_pool` 置空、`proc_num` 清零，并设置 `max_time_slice = MAX_TIME_SLICE`。
- `stride_enqueue()` 在进程已属于某个队列时直接返回，防止重复插入；否则调用 `skew_heap_insert(rq->lab6_run_pool, &proc->lab6_run_pool, proc_stride_comp_f)` 并把返回的新堆根保存回 `rq->lab6_run_pool`。剩余时间片在 `(0, max_time_slice]` 内保留，否则重置为上限；随后设置 `proc->rq = rq`、递增 `proc_num`。重新入队的进程保留已累计的 `lab6_stride`。
- `stride_dequeue()` 断言进程属于该队列且计数为正，调用 `skew_heap_remove()` 删除节点并保存新根，用 `skew_heap_init(&proc->lab6_run_pool)` 清空被删节点的父、左、右链接，清空 `proc->rq` 并递减 `proc_num`。这样既能处理删除堆根，也能处理删除非根节点。
- `stride_pick_next()` 在堆为空时返回 `NULL`；否则取堆根对应的进程，按 `priority = (proc->lab6_priority == 0 ? 1 : proc->lab6_priority)` 计算有效权重，步长为 `BIG_STRIDE / priority`（当极高权重使整数商为 0 时钳制为 1），并将该步长加到进程的 `lab6_stride` 上。`schedule()` 在选中后立即调用 `dequeue()` 摘除根节点，因此堆内其他节点的键保持原值，删除操作随后合并原根的两棵子堆。
- `stride_proc_tick()` 与 RR 类似：每个节拍最多扣减一个时间片，减到 0 时设置 `need_resched = 1`，空闲进程仍由通用封装处理。
- `sched_init()` 在最终整合版默认绑定 `stride_sched_class`；定义 `LAB6_SCHED_RR` 时绑定 `default_sched_class`，定义 `LAB6_SCHED_FIFO` 或 `LAB6_SCHED_SJF` 时选择对应策略。切换构建配置前需执行 `make -C code clean`，避免旧目标文件影响绑定结果。两个策略对象同时保留给评分代码和小组集成使用。

#### Spec 与最终提示词

完整提示词见 [Stride Scheduling 提示词](prompt.md#功能模块三-stride-scheduling)，以及策略切换部分[接入启动策略并验证实际绑定](prompt.md#2-接入启动策略并验证实际绑定)。提示词里对 Stride 写了下面几部分要求：

1. **调度规则**：为每个进程维护累计虚拟进度 `lab6_stride`，每次从斜堆选择 stride 最小的进程，按权重推进选中进程的 stride（步长 `pass = BIG_STRIDE / priority`，`BIG_STRIDE = 0x7fffffffU`），高优先级进程步长更小、获得更多次选取，从而在持续竞争时按权重分配 CPU。
2. **运行队列数据结构**：明确使用 `libs/skew_heap.h` 的斜堆，`rq->lab6_run_pool` 是堆根，进程的 `lab6_run_pool` 是内嵌节点；要求每次插入和删除后把返回值写回堆根，并同步维护 `proc_num`、PCB 的 `rq` 归属，入队保留累计 stride，出队重置被删节点链接。
3. **溢出处理**：要求比较器不能直接按无符号存储值排序，而要用 32 位模空间差值；规定步长范围 `[1, 0x7fffffffU]`，比较只在理论 stride 差绝对值小于 `2^31` 时有明确顺序；同时要求解释 16 位例子和 32 位 `BIG_STRIDE` 的选取依据。
4. **调度框架接口**：给出六个函数签名和 `stride_sched_class` 注册要求，列明依赖 `sched.h`、`proc.h`、`skew_heap.h` 的接口，禁止修改通用调度流程；要求处理等价键、空堆、重复入队、非根删除、零优先级、极大权重和时间片耗尽等边界情况。

**生成结果与要求的对照：**

- 生成的比较器先计算无符号差值，再按零值和最高位返回 `-1/0/1`，配合 `skew_heap_merge()` 只在比较结果等于 `-1` 时选择第一个节点的语义，实现了跨 32 位边界的正确排序；
- `stride_enqueue`/`stride_dequeue` 正确保存和更新堆根，出队时用 `skew_heap_init()` 复位三个链接，并在重新入队时保留 `lab6_stride`，对应提示词中的容器不变量；
- `stride_pick_next` 对空堆返回 `NULL`，对零权重按 1 处理，对整数商为 0 的极大权重钳制为 1，并在选中时只推进一次 stride；
- `stride_proc_tick` 只递减时间片和设置 `need_resched`，不直接切换进程；
- 注册 `stride_sched_class` 并在 `sched_init()` 中提供绑定切换，满足框架接口要求；
- 宿主机测试覆盖 32 位回绕、非根节点删除、零优先级和极大权重，固定竞争集合的 15,000 次 `pick_next → dequeue → enqueue` 得到权重 1～5 对应 `1000 2000 3000 4000 5000` 次选取，满足设计目标。

另外要注意，比较器能给出正确顺序，是因为待比较的两个进程理论 stride 相差小于 `2^31`。如果进程睡了很久才唤醒，或者很晚才加入竞争，它的理论 stride 可能和当前进程差得太大，这时需要额外的虚拟时间基准来修正加入位置。本实验沿用课程给出的累计 stride 字段和重新入队时的处理，验收测试也都从同一窗口的初值开始，所以这个前提是满足的。

#### 实现迭代过程

##### 第一次迭代：核对比较器语义与回绕测试

**遇到的问题：**

- 斜堆的 `skew_heap_merge()` 只在比较结果精确等于 `-1` 时选择第一个节点，比较器必须明确返回 `-1`、`0` 或 `1`，不能只返回布尔结果；否则等价键或跨边界比较的正确顺序无法保证。
- 常规初值（较小 stride）用例下，直接比较无符号存储值不容易暴露回绕错误。

**问题解决策略：**

- 核对 `skew_heap_merge()` 的比较分支后实现模空间比较器。
- 用跨回绕边界的选取测试检查斜堆根：取 `0xfffffffe` 与 `0xffffffff`，先选前者并加 100 回绕为 98 后，下一次必须选后者；再用 15,000 次选取复核固定竞争集合的权重关系（1000/2000/3000/4000/5000）。

##### 第二次迭代：复测评分环境与长窗口验证

**遇到的问题：**

- 课程评分首次运行时没有获得串口日志，且本机 GDB 17.1 直接连接 QEMU 4.1.1 时报告 `Truncated register 37 in remote 'g' packet`，评分脚本还通过 `print-qemu` 读取小写变量 `qemu`。
- 原版 `priority` 的短窗口受首片执行和权重设置时刻影响，2 秒内的工作量比例与理想 1:2:3:4:5 存在偏差，需要判断这是测量窗口问题还是调度错误。

**问题解决策略：**

- 按 5.3 的命令补齐 `qemu=qemu-system-riscv64`、`-march` 中的 `zifencei` 以及显式加载 RISC-V ELF 的 GDB 适配脚本，重新执行课程评分，确认串口中出现两条 `PASS` 并记录 `60/60`。
- 我在临时副本里把 `priority` 的测量时长从 2,000 ms 延长到 12,000 ms，PID 3～7 的累计 `acc` 变为 `1,824,000`、`3,468,000`、`5,168,000`、`6,868,000`、`8,436,000`，比例为 `1.00 : 1.90 : 2.83 : 3.77 : 4.63`，输出 `sched result: 1 2 3 4 5`，说明短窗口偏差主要来自初始权重设置时机和测量长度，长期份额趋于权重比例。临时副本只调整测量时长，正式提交仍使用课程原版 `priority.c`。

**最终结果：**

- 编译通过，QEMU 启动打印 `sched class: stride_scheduler`；
- 原版 `priority` 正常运行并退出，所有子进程通过内存回收检查；
- 宿主机测试通过 32 位回绕、非根删除、零优先级、极大权重和 15,000 次权重选取测试；
- 长窗口验证得到 `1.00 : 1.90 : 2.83 : 3.77 : 4.63` 的份额比例；
- 课程评分 `[Test Stride Scheduler] PASS`，总分 60/60。

**关键改进点总结：**

1. 采用模空间有向差比较并限制 `BIG_STRIDE` 在 `2^31−1` 以内，避免无符号回绕造成错误排序；
2. 入队保留累计 stride、出队重置节点，保证进程反复运行和重新入队时虚拟进度连续；
3. 通过“短窗口用户程序 + 固定集合长程选取 + 临时延长窗口”三种证据分别解释测量波动和长期份额规律。

#### 练习与分析

**Stride 调度规则、运行队列数据结构、stride 溢出处理和调度框架接口在提示词中的描述，以及生成结果分析**

提示词把这部分内容写成了四方面要求：调度规则上要求“每轮选择最小 stride 的进程，并按 `BIG_STRIDE / priority` 推进该进程的 stride”，明确“持续竞争时选取次数与优先级成正比”；数据结构上要求使用斜堆并维护堆根、节点归属、`proc_num`、累计 stride 和剩余时间片，覆盖重复入队、非根删除、空堆、零权重和极大权重；溢出处理上要求比较器按 32 位模空间差值工作，解释 16 位回绕例子并给出 32 位 `BIG_STRIDE` 的依据；框架接口上限定函数签名、类注册和依赖文件，要求保留通用流程且不直接切换进程。把生成代码逐项对照上述要求后，调度规则、斜堆维护、溢出处理和框架接口都已经覆盖，宿主机测试和 QEMU 输出也能对应上。

**16 位补图与 32 位比较规则（对应实验手册提问）**

手册里的 16 位例子可以这样看：假设队列中有两个进程 A、B，初始 `A = 65534`，`B = 65535`，当前应选择 stride 更小的 A。A 获得调度后增加步长 100，理论值变为 `65634`，在 16 位无符号存储中回绕为 `65634 − 65536 = 98`。此时若直接按存储值比较，会认为 `98 < 65535` 而再次选择 A，这是错误的；按模 `65536` 的有向差计算：

```text
98 − 65535 = −65437 ≡ 99 (mod 65536)
```

差值解释为正的 99，说明 A 的理论 stride 仍比 B 大 99，下一轮应选择 B。对于工程中使用的 32 位无符号 `lab6_stride`，令 `delta = a − b` 按 `uint32_t` 自动模 `2^32` 计算：`delta == 0` 表示相等；`delta` 最高位为 1 时视为负数（左侧理论值更小）；其余非零值视为正数（左侧理论值更大）。这一比较规则只有在真实差值绝对值严格小于 `2^31` 时才无歧义；恰好相差半圈（`2^31`）时两个存储值无法判断方向。

**提问 1：证明 `STRIDE_MAX − STRIDE_MIN <= PASS_MAX`**

设当前持续竞争集合中各进程的理论 stride 最大值为 `STRIDE_MAX`，最小值为 `STRIDE_MIN`，集合中最大步长为 `PASS_MAX`。假设进入当前竞争窗口时满足初始条件：初始最大与最小 stride 之差不超过 `PASS_MAX`（全部从 0 出发时显然满足），且每个进程的步长在 `[1, PASS_MAX]` 之间（本实现中步长被限制在 `[1, BIG_STRIDE]`，取 `PASS_MAX <= BIG_STRIDE`）。

归纳证明：假设某次调度前有 `STRIDE_MAX − STRIDE_MIN <= PASS_MAX`。调度器选择当前 stride 最小的进程 `m`（即 `STRIDE_MIN`），其步长为 `p`，满足 `0 < p <= PASS_MAX`。推进后该进程的新 stride 为 `m + p`，位于区间 `[m, m + PASS_MAX]` 内；其他进程的 stride 不变，也都位于 `[m, m + PASS_MAX]` 内（因为原来最大值不超过 `m + PASS_MAX`）。因此推进后所有进程的 stride 仍落在宽度不超过 `PASS_MAX` 的区间内，最大值与最小值之差仍不超过 `PASS_MAX`。初始条件成立，由归纳法得证。直观上，这个结论说明只要每个进程每次只在成为最小值时增加不超过最大步长的量，所有进程的理论 stride 就不会彼此拉开超过一个最大步长。

**提问 2：在 ucore 中 Stride 使用 32 位无符号整数，`BIG_STRIDE` 应取多少才能保证比较正确？**

由提问 1 的结论，`STRIDE_MAX − STRIDE_MIN <= PASS_MAX`。要让任意两个进程的真实 stride 差落在 32 位有符号可表示的范围 `[−2^31 + 1, 2^31 − 1]` 内（严格小于 `2^31`），需要 `PASS_MAX <= 2^31 − 1`。而在本实验里 `pass = BIG_STRIDE / priority`，`priority >= 1`，所以 `PASS_MAX <= BIG_STRIDE`。因此取

```c
#define BIG_STRIDE 0x7fffffffU   // 2^31 − 1
```

即可保证任意两个进程的真实 stride 差绝对值小于 `2^31`，用无符号差值再按最高位解释符号的比较规则始终正确。优先级为 1 时步长最大为 `0x7fffffffU`；优先级为 0 时按 1 处理；当优先级极大导致整除商为 0 时，实现将步长钳制为 1，避免进程永远不前进。

**32 位回绕测试与 `BIG_STRIDE` 的验证**

宿主测试使用 `0xfffffffe` 和 `0xffffffff` 作为两个键：初始选 `0xfffffffe`，给它加 100 后回绕为 98，随后比较器确认应选择 `0xffffffff`；测试输出为 `Stride wrap: (0xfffffffe, 0xffffffff) -> pick A, A = 98 -> pick B: PASS`。这与 16 位示例在模空间中的推理一致。测试还验证了非根节点删除、零优先级、极大权重以及固定竞争集合的长期权重关系。

**为什么经过足够多时间片后，每个进程分配到的时间片数目和优先级成正比？**

设进程 `i` 的固定步长为 `d_i`（同一优先级下保持不变），在一段长时间内被选取了 `n_i` 次，其累计 stride 为 `s_i(0) + n_i d_i`。由前面的结论，任何时刻所有进程的 stride 都落在宽度不超过 `PASS_MAX`（实际不超过 `BIG_STRIDE`）的窗口内，因此任意两个进程的 stride 之差始终有界。经过足够多轮调度后，各进程的累计 stride 都随同一个“虚拟时间进度”增长，选取次数与步长近似成反比：

```text
n_i * d_i ≈ n_j * d_j   ⇒   n_i / n_j ≈ d_j / d_i
```

当权重处于整数除法误差较小的范围内时，`d_i ≈ BIG_STRIDE / priority_i`，于是

```text
n_i / n_j ≈ priority_i / priority_j
```

即选取次数比例接近优先级比例。每次被选中后运行的时间片上限相同（受 `max_time_slice` 控制），所以获得的 CPU 时间也近似与优先级成正比。不过，`lab6_priority` 的初始值都是 1，用户程序在进程运行后才通过系统调用设置目标权重，因此短窗口 `priority` 测量中首个时间片和设置时刻会带来偏差；固定竞争集合的长程选取测试（15,000 次得到 `1000 2000 3000 4000 5000`）和延长窗口实验（12,000 ms 得到 `1.00 : 1.90 : 2.83 : 3.77 : 4.63`）分别从调度次数和用户态累计工作量两个角度验证了长期份额趋势。

---

### Challenge 1：实现 FIFO 和 SJF 调度算法

**负责人：** 2411824-于蕾

#### 模块功能描述

**需要实现/修改的核心函数：**

```c
/* fifo_sched.c */
static void fifo_init(struct run_queue *rq);
static void fifo_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void fifo_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *fifo_pick_next(struct run_queue *rq);
static void fifo_proc_tick(struct run_queue *rq, struct proc_struct *proc);
extern struct sched_class fifo_sched_class;

/* sjf_sched.c */
static void sjf_init(struct run_queue *rq);
static void sjf_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void sjf_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *sjf_pick_next(struct run_queue *rq);
static void sjf_proc_tick(struct run_queue *rq, struct proc_struct *proc);
extern struct sched_class sjf_sched_class;

/* sched_bench.c */
void sched_bench_begin(int parent_pid);
void sched_bench_on_ready(const struct proc_struct *proc);
void sched_bench_on_dispatch(const struct proc_struct *proc);
void sched_bench_on_exit(const struct proc_struct *proc);
void sched_bench_report(void);
uint32_t sched_bench_estimate(const struct proc_struct *proc);

/* 编译期绑定、进程事件采样与用户负载入口 */
void sched_init(void);
void schedule(void);
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf);
int do_exit(int error_code);
static int init_main(void *arg);
static int user_main(void *arg);
static inline uint32_t sched_bench_work(size_t job);
int main(void);
```

**功能说明：**

我先在 `fifo_sched.c` 中接好 FIFO 的五个回调，注册 `fifo_sched_class`，类名为 `FIFO_scheduler`。就绪进程用 `list_add_before(&rq->run_list, &proc->run_link)` 从链表尾进入，`fifo_pick_next()` 用 `list_next()` 和 `le2proc()` 取队首候选，框架随后调用 `fifo_dequeue()`。出队时用 `list_del_init()` 复位节点，并同步更新 `proc->rq` 和 `rq->proc_num`，这样主动 `yield()` 的进程就能重新排到队尾。FIFO 的 `proc_tick` 保留原来的 `need_resched` 和 `time_slice`，时钟继续计时但不会触发抢占，普通进程可以一直运行到主动让出、阻塞或退出，符合非抢占式 FCFS 语义。

SJF 复用 FIFO 的链表维护、队列归属检查和节拍处理，在 `sjf_pick_next()` 中每逢调度遍历当前就绪队列，选择估计工作量最小的进程；只在找到严格更短的候选时更新结果，因此同样短的任务仍按到达先后运行。基准子进程通过共享的 `sched_bench_work(job)` 使用预设循环次数作为先验估计；普通进程（未登记基准任务）统一按本组最大工作量处理，估计相同时退化为 FIFO 顺序。这是已知任务规模的实验设置，真实系统需要另行估计 CPU burst。FIFO 取队首为 O(1)，SJF 遍历候选为 O(n)。

我在 `sched_init()` 中增加编译期选择：默认仍为 Stride，传入 `LAB6_SCHED_RR`、`LAB6_SCHED_FIFO` 或 `LAB6_SCHED_SJF` 可分别启用对应策略；同时定义多个策略宏会触发 `#error` 编译错误。基准测试使用独立的 `LAB6_SCHED_BENCH` 开关，原有 `TEST` 用户程序选择仍有优先权，基准关闭时不进入采样逻辑，保证普通启动和课程评分不受影响。

#### Spec 与最终提示词

完整提示词见 [Challenge 1 提示词](prompt.md#challenge-1)，分为三个任务：

- **任务一（FIFO）**：限定新建 `fifo_sched.c`、在 `default_sched.h` 声明并在 `sched_init()` 接入编译期选择；`[SPECIFICATION]` 对 `fifo_init`、`fifo_enqueue`、`fifo_dequeue`、`fifo_pick_next`、`fifo_proc_tick` 和注册分别给出前置/后置条件与用例，强调 FIFO 时钟回调不减时间片、不抢占，只保留已有重调度请求。
- **任务二（基准负载与计时）**：要求在 `user_main()`、`do_fork()`、`do_exit()`、`init_main()`、`schedule()` 中加入受 `LAB6_SCHED_BENCH` 控制的采样点，固定 4,800 万/480 万次循环负载，在子进程唤醒前记录 `ready_tick`、首次切换前记录 `first_run_tick`、转为僵尸时记录 `exit_tick`；输出编号、PID、原始 tick 和退出状态，并分别支持长任务先创建与短任务先创建两组顺序。
- **任务三（SJF）**：要求实现独立的 `sjf_sched_class`，在 `sjf_pick_next()` 中按估计工作量选择最小者，等值按入队顺序；明确非抢占语义、估计值来源、未知估计退化和复杂度要求，并禁止用实际退出耗时或未来信息做调度决策。

提示词还要求保留原有 PCB、系统调用、评分脚本和调度策略，只改允许的文件范围，并用宿主机白盒测试、QEMU 启动类名和原始串口输出共同验收。

#### 实现迭代过程

##### 第一次迭代：调整基准负载规模

**遇到的问题：**

- 我先用 2,400 万次循环试跑长任务，在 FIFO 下测到约 100 ms，仅大于 RR 一个时间片的约 50 ms；长任务跨过的时间片数量不够多，RR 的抢占效果和周转差异不够明显。

**问题解决策略：**

- 为了让长任务跨过更多时间片，正式对照将长、短任务固定在 4,800 万和 480 万次循环，两者相差 10 倍。此后的各组实验都使用同一个计算循环，组间只切换调度策略或父进程的创建顺序，保证比较口径一致。

##### 第二次迭代：修复编译告警并补充语义测试

**遇到的问题：**

- 宿主机测试用 `-Werror` 编译时，任务表的索引检查报了 `-Wsign-compare`；非抢占语义还需要单独验证长任务已经开始运行后短任务到达不会被抢占。

**问题解决策略：**

- 先验证 PID 大于 0，再转成无符号数检查上界，重新编译通过。补充宿主机测试覆盖 FIFO 的重复入队、出队再入队和节拍行为，SJF 的估计并列、未知估计和短任务晚到用例，以及长任务已派发、短任务随后入队后经过多个时钟节拍长任务 `need_resched` 仍为 0 的非抢占场景。

**最终结果：**

- FIFO 与 SJF 通过宿主机接口和语义测试，策略宏冲突和 `TEST=hello` 启动检查通过；
- 四种策略均能在 QEMU 中启动并打印对应类名，原版 `priority` 确认兼容性；
- 完成 24 轮长短任务对照实验，得到首次响应时间和周转时间的对比数据；
- 最终集成后课程评分 60/60，RR 与 Stride 测试均通过。

#### 练习与分析

**FIFO、RR、SJF 的适用范围与实验结论**

- **FIFO（FCFS）** 适合到达顺序有明确意义、任务耗时相近的批处理场景，实现简单且切换开销低。但它是非抢占的，长任务先到达时，排在后面的短任务必须等待长任务释放 CPU。本实验长任务先创建的组中，FIFO 的短任务首次响应分别为 190 ms 和 210 ms，均值 133.3 ms。长任务先创建、短任务后到达时，短任务没有机会插队，因此 FIFO 不适合对交互响应敏感或长短混合明显的负载。
- **RR** 适合需要尽快让多个交互任务获得运行机会的分时场景。时间片轮转让短任务不必等长任务结束就能得到 CPU：长任务先创建时，RR 下短任务在 tick 5 和 tick 6 就被调度，首次响应均值从 FIFO 的 133.3 ms 降到 36.7 ms。但较短的量子会增加切换频率和缓存开销，同一批任务的最后完成时间未必下降；在本实验中 RR 的总周转时间均值为 123.3 ms，反而高于 SJF 的 96.7 ms，说明“首次响应更快”与“总周转更短”并不等价，RR 不适合以最小平均周转为目标、且能预知任务长度的批处理。
- **SJF** 适合能够提前估计计算量的作业队列。队列里同时有长短任务时，SJF 先运行短任务，可以明显降低平均等待时间和周转时间；本实验长任务先创建的组中，SJF 的首次响应均值为 20.0 ms、周转均值为 96.7 ms，均优于 FIFO 和 RR。但持续到来的短任务可能拉长长任务的等待时间，估计不准时也会改变选择结果；本实现采用非抢占式语义，长任务开始运行后到达的短任务要等到下一次调度才能参与选择，且实际系统中需要额外的 CPU burst 预测机制。

Challenge 2（Linux CFS，自愿选做且不计成绩）本组未实现，重心放在完成 Challenge 1 的 FIFO/SJF 与定量对照实验。从设计上看，CFS 同样可以挂在 `struct sched_class` 下，用虚拟运行时间 `vruntime` 和红黑树组织可运行进程，与 Stride 的 stride/斜堆思想相近，但还需处理 sleeper fairness、权重到 CPU 份额的非线性映射以及更精细的时间记账。

---

## 五、测试与验证

这一章把三类结果放在一起：宿主机测试用来检查调度类回调的状态维护，QEMU 串口和 GDB 用来确认真实内核里的策略绑定和进程行为，课程 `make grade` 用来检查注入的 RR 与 Stride 调度类接口。各项验证的结果如下：

| 验证项 | 验证方式 | 结果 |
|--------|----------|------|
| 调度框架与前序代码 | 编译、临时调度类 QEMU 运行 | 编译通过；内存自检、时钟回调、5 个子进程和回收通过 |
| RR 调度类 | 宿主机边界测试、QEMU 运行、GDB 切换轨迹 | 边界测试通过；`RR_scheduler` 轮转；每 5 tick 切换 |
| Stride 调度类 | 宿主机回绕与权重测试、QEMU `priority`、长窗口验证 | 回绕/删除/极端权重通过；权重份额符合长期比例 |
| Challenge 1 对照 | 4 策略 × 2 创建顺序 × 3 轮 QEMU 基准 | 24 轮原始记录与首次响应/周转统计完成 |
| 课程评分 | 关闭基准与策略宏后的 `make grade` | 60/60，RR 与 Stride 测试均 PASS |

### 5.1 调度框架独立验证与集成复验

**负责人：** 2412790-杨茜茹

我执行了 `make -B -k -j1 -C code`。补回的前几章源文件能够通过编译，正式链接还需要 `default_sched_class`。我随后运行 `python3 check_runtime.py`，在临时工程中用每个节拍请求调度的测试类运行 `priority`。测试类会断言入队进程为普通可运行进程、节点未重复挂接，出队时检查队列归属。

![杨茜茹的调度框架独立验证截图](images/yang-lab6-framework-qemu.png)

图　[独立验证日志摘要](logs/yang-lab6-framework.txt)。时钟回调打印 `A: tick reached scheduler`。父进程收到了 PID 3～7 的五份计算结果，累计工作量依次为 408000、408000、412000、408000、400000。父进程打印的时间均为 2020 ms。随后观察到 `all user-mode processes have quit` 和 `init check memory pass`。测试类没有按优先级分配时间，`1 1 1 1 1` 只描述本次负载结果。

#### 接入正式调度类后的复验

我从同一份整合代码分别构建了两个内核。RR 构建时传入 `DEFS=-DLAB6_SCHED_RR`，Stride 使用默认配置。两次都在 QEMU 中运行 `priority`，先根据启动日志确认实际调度类，再核对 PID 3～7 的累计工作量、父进程等待结果和内存回收情况。

![RR 调度框架复验](images/yang-lab6-final-rr.png)

图　RR 下五个子进程的累计工作量介于 544000 和 576000 之间，程序输出 `1 1 1 1 1`。在这次持续计算的负载下，五个进程完成的工作量接近。

![Stride 调度框架复验](images/yang-lab6-final-stride.png)

图　Stride 下，按优先级从 1 到 5 排列，累计工作量依次为 276000、436000、568000、688000 和 836000，程序输出 `1 2 2 2 3`。工作量随优先级上升。这里的整数结果由程序根据累计工作量换算，短时间运行的结果会有波动。

两次运行均通过内存和页表自检，父进程收齐五个子进程的结果，最终均打印 `all user-mode processes have quit.` 和 `init check memory pass.`。两种策略都能通过公共框架完成进程运行、退出和回收。策略专项验证见 5.2 和 5.3。

### 5.2 RR 运行验证

**负责人：** 2413921-程子涵

截图时使用的是 `/usr/bin` 中的 RISC-V GCC 14.2.0。以下复现命令使用当前 `PATH` 中的 RISC-V 工具链。测试结束后 QEMU 会进入监视器，`timeout` 会在 15 秒时结束它。截图末尾的 `Terminated` 出现在内存回收检查通过之后。

```sh
lab6_tools=('CC=riscv64-unknown-elf-gcc -march=rv64gc_zicsr_zifencei')
make -C code clean &&
make -C code -j4 "${lab6_tools[@]}" DEFS=-DLAB6_SCHED_RR &&
timeout 15s make -C code "${lab6_tools[@]}" DEFS=-DLAB6_SCHED_RR qemu 2>&1 |
    sed -u -n '/^sched class:/,/^init check memory pass\./p'
```

![程子涵的 RR 启动与 priority 运行截图](images/cheng-lab6-rr-qemu.png)

图　程子涵的 WSL 终端截图。启动打印 `RR_scheduler`，PID 3～7 的 `acc` 依次为 `836000 828000 824000 844000 828000`，程序输出 `sched result: 1 1 1 1 1`。子进程全部退出并通过内存回收检查。[独立复测的串口记录](logs/cheng-lab6-rr.txt)

GDB 共记录前三轮 `3 → 4 → 5 → 6 → 7`，从 tick 0 到 tick 70，每隔 5 tick 切换一次。复现时先构建上述 RR 内核，再从仓库根目录运行以下两条命令，分别放在两个终端，后者会在 `readline` 停止。随后可关闭 QEMU。[完整切换记录](logs/cheng-lab6-rr-trace.txt)

```sh
qemu-system-riscv64 -machine virt -nographic -bios default -monitor none \
    -serial file:/tmp/cheng-rr-serial.txt \
    -device loader,file=code/bin/ucore.img,addr=0x80200000 -S -gdb tcp::12346
gdb-multiarch -batch -nx -x report/tests/cheng-rr-trace.gdb
```

宿主机测试直接链接两个策略，通过 RR 空队列、双进程轮转、重复入队、队列归属、合法剩余时间片保留、耗尽重调度和时间片超限重置用例。框架的 idle 排除由 `sched_class_enqueue()` 保证。[测试源码](tests/cheng-sched.c) · [编译命令与实测输出](logs/cheng-lab6-host.txt)

### 5.3 Stride 运行验证

**负责人：** 2413921-程子涵

沿用 5.2 设置的 `lab6_tools`，清理 RR 产物，重新构建默认的 Stride 内核，使用课程原版 `priority`。

```sh
make -C code clean &&
make -C code -j4 "${lab6_tools[@]}" &&
timeout 15s make -C code "${lab6_tools[@]}" qemu 2>&1 |
    sed -u -n '/^sched class:/,/^init check memory pass\./p'
```

![程子涵的 Stride 启动与 priority 运行截图](images/cheng-lab6-stride-qemu.png)

图　程子涵的 WSL 终端截图。启动打印 `stride_scheduler`，进程正常退出并通过内存回收检查。下表按截图中的 PID 顺序列出累计工作量。[独立复测的串口记录](logs/cheng-lab6-stride.txt)

| 子进程 PID | 优先级 | 累计 `acc` | 相对最低权重的工作量 | 理论比 |
|---:|---:|---:|---:|---:|
| 3 | 1 | 384,000 | 1.00 | 1 |
| 4 | 2 | 576,000 | 1.50 | 2 |
| 5 | 3 | 768,000 | 2.00 | 3 |
| 6 | 4 | 956,000 | 2.49 | 4 |
| 7 | 5 | 1,156,000 | 3.01 | 5 |

本次程序打印 `sched result: 1 2 2 2 3`，这是将工作量比四舍五入后的输出。约 2 秒的运行结果呈现权重顺序，和理想比例存在明显偏差。所有子进程从默认权重 1 出发，到第一次得到 CPU 才设置目标权重。`acc` 以每 4,000 次循环检查一次全局时钟，包含各自的首片和停止时刻差异。独立测试从权重已生效的固定集合开始，进行 15,000 次 `pick_next → dequeue → enqueue`，五个进程分别被选中 `1000 2000 3000 4000 5000` 次。该测试也验证了 32 位回绕、非根节点删除、零优先级和极大权重。[独立测试输出](logs/cheng-lab6-host.txt)

**延长测量验证**　我在临时副本里把 `priority` 的测量时长从 2,000 ms 改到 12,000 ms。PID 3～7 的 `acc` 分别为 `1,824,000`、`3,468,000`、`5,168,000`、`6,868,000`、`8,436,000`，比例为 `1.00 : 1.90 : 2.83 : 3.77 : 4.63`，输出 `sched result: 1 2 3 4 5`。五个子进程均在全局内核计时 12,010 ms 结束，内存回收通过。临时副本只调整测量时长，正式提交使用课程原版 `priority.c`。[长窗口命令与串口记录](logs/cheng-lab6-stride-long.txt)

**课程评分**　原版脚本在临时副本注入两组策略测试。本机 GCC 需要显式 ISA 参数，脚本以 `print-qemu` 读取小写变量 `qemu`。GDB 17.1 直接连接 QEMU 4.1.1 时曾报 `Truncated register 37 in remote 'g' packet`。适配脚本先指定 `riscv:rv64` 并加载 `bin/kernel`，再执行原评分脚本的 GDB 命令。最终两条策略测试均为 `PASS`，得分 `60/60`。[独立复测评分输出](logs/cheng-lab6-grade.txt) · [独立复测串口记录](logs/cheng-lab6-grade-serial.txt)

```sh
export LAB6_GRADE_SERIAL_PATH=/tmp/cheng-lab6-grade-serial.txt
make -C code "${lab6_tools[@]}" \
    "GDB=sh $PWD/report/tests/cheng-grade-gdb.sh" qemu=qemu-system-riscv64 grade
grep -E '\[Test (RR|Stride) Scheduler\] PASS' "$LAB6_GRADE_SERIAL_PATH"
```

![程子涵的课程评分截图](images/cheng-lab6-grade.png)

图　程子涵的 WSL 终端截图，记录 `Total Score: 60/60`、`[Test RR Scheduler] PASS` 和 `[Test Stride Scheduler] PASS`。

### 5.4 Challenge 1 对照实验

**负责人：** 2411824-于蕾

我在同一台机器上用 QEMU 4.1.1 的单核 `virt` 和 RISC-V GCC 15.1.0（`-O2`）对比四种策略。每轮冷启动，先后创建三项 CPU 密集任务，长任务 4,800 万次循环，短任务各 480 万次循环。每个策略下的长任务先创建、短任务先创建两组各运行三次，共 24 轮。Stride 组沿用新进程默认权重 1。

我在 `do_fork()` 即将唤醒子进程时取 `ready_tick`，在 `schedule()` 首次切换到该子进程前取 `first_run_tick`，在 `do_exit()` 将其置为僵尸时取 `exit_tick`。首次响应为 `first_run_tick - ready_tick`，周转为 `exit_tick - ready_tick`，按当前内核的口径每 tick 为 10 ms。首次响应采用调度器派发时刻，父进程的回收顺序不参与计算。各子进程由三次独立的 `fork()` 释放，这批记录的 `ready_tick` 恰好都为 0，只能确定它们在同一个节拍内就绪。

从仓库根目录执行以下命令。脚本会分别清理、构建内核并保存每轮原始串口输出。

```sh
cd "$(git rev-parse --show-toplevel)"
for policy in fifo rr sjf stride; do
    sh report/tests/sched-bench.sh "$policy" long-first 3
    sh report/tests/sched-bench.sh "$policy" short-first 3
done
```

![FIFO 与 RR 长短任务对照的实测输出](images/challenge1.png)

![RR 与 SJF 长短任务对照的后续实测输出](images/challenge2.png)

![Stride 长短任务对照的实测输出](images/challenge3.png)

以上三张截图来自同条件复测。第一张同时显示长任务先创建时 FIFO 和 RR 的汇总值，平均首次响应时间从 133.3 ms 降至 36.7 ms。下表按归档日志的 24 轮结果统计，复测中个别任务的周转时间有约一个 tick 的波动。

本次每组的三轮任务时间一致。表中任务按创建顺序编号，各任务单元格为“响应 / 周转”，右侧两列统计该组 9 个任务的“均值 / 最大值”，单位均为 ms。

| 策略 | 创建顺序 | 任务 0 | 任务 1 | 任务 2 | 响应均值 / 最大值 | 周转均值 / 最大值 |
|------|---------|-------:|-------:|-------:|------------------:|------------------:|
| FIFO | 长、短、短 | 0 / 190 | 190 / 210 | 210 / 230 | 133.3 / 210 | 210.0 / 230 |
| RR | 长、短、短 | 0 / 230 | 50 / 60 | 60 / 80 | 36.7 / 60 | 123.3 / 230 |
| SJF | 长、短、短 | 40 / 230 | 0 / 20 | 20 / 40 | 20.0 / 40 | 96.7 / 230 |
| Stride | 长、短、短 | 40 / 230 | 20 / 40 | 0 / 20 | 20.0 / 40 | 96.7 / 230 |
| FIFO | 短、短、长 | 0 / 20 | 20 / 40 | 40 / 230 | 20.0 / 40 | 96.7 / 230 |
| RR | 短、短、长 | 0 / 20 | 20 / 40 | 40 / 230 | 20.0 / 40 | 96.7 / 230 |
| SJF | 短、短、长 | 0 / 20 | 20 / 40 | 40 / 230 | 20.0 / 40 | 96.7 / 230 |
| Stride | 短、短、长 | 60 / 80 | 50 / 60 | 0 / 230 | 36.7 / 60 | 123.3 / 230 |

长任务先创建时，FIFO 的长任务从 tick 0 运行到 tick 19，短任务分别在 tick 19 和 21 才获得 CPU。RR 的长任务也是 tick 0 开始，两个短任务在 tick 5 和 6 开始，均早于长任务的退出时刻 tick 23。长任务的实际派发次数从 FIFO 的 1 次变为 RR 的 3 次。短任务先创建时，它们分别在两个 tick 左右完成，FIFO 与 RR 在当前计时精度下得到相同的响应和周转。

SJF 的长任务先创建组中，实际派发顺序为任务 1、2、0。两个同样短的任务保持创建顺序，长任务从 tick 4 到 tick 23 只派发一次。在单核上，本负载的父进程不会在非抢占子进程开始后并行创建任务。我用宿主机用例补测了长任务已经派发、短任务随后入队的场景，经过多个时钟节拍，长任务的 `need_resched` 仍为 0。Stride 的两组派发顺序恰为任务 2、1、0。这里的任务权重相同，顺序来自初始 stride 相同时的斜堆选取，不能据此推断 Stride 会按任务长度排序。

### 5.5 最终集成与评分

**负责人：** 2411824-于蕾

最后一次整合后，我关闭基准开关，分别启动了四种策略并运行原版 `priority`。每次启动都打印了相应类名、`all user-mode processes have quit.` 和 `init check memory pass.`。

| 策略 | 启动绑定 | 本次 `sched result` |
|------|---------|-------------------|
| RR | `RR_scheduler` | `1 1 1 1 1` |
| Stride | `stride_scheduler` | `1 2 2 3 3` |
| FIFO | `FIFO_scheduler` | `1 0 0 0 0` |
| SJF | `SJF_scheduler` | `1 0 0 0 0` |

FIFO 和 SJF 下，先运行的子进程持续占用 CPU，后运行的子进程到手时已接近原版程序的全局时间截止点。表中的 0 是将累计工作量比四舍五入后的结果，串口记录中五个子进程均已运行和退出。SJF 在这组原版负载中没有预先登记的迭代数，因而按 FIFO 次序选择。

```sh
cd "$(git rev-parse --show-toplevel)"
for policy in rr stride fifo sjf; do
    sh report/tests/sched-bench.sh "$policy" priority 1
done
```

宿主机的 FIFO、SJF 回调用例及策略宏冲突、`TEST=hello` 的启动检查均通过，结果已归档。

课程评分使用不带策略和基准宏的内核。我的工具链需要在 `-march` 中显式带上 `zifencei`，评分时用本机的 RISC-V GDB 预先加载内核 ELF，再执行原有评分脚本。实际得分为 **60/60**，两个策略测试均通过。

```sh
cd "$(git rev-parse --show-toplevel)"
lab6_grade_dir=$(mktemp -d /tmp/lab6-b-grade.XXXXXX)
cat > "$lab6_grade_dir/gdb.sh" <<'SH'
#!/bin/sh
riscv64-unknown-elf-gdb -ex 'set architecture riscv:rv64' -ex 'file bin/kernel' "$@" || exit $?
cp .qemu.out "$LAB6_GRADE_SERIAL_PATH"
SH
export LAB6_GRADE_SERIAL_PATH="$lab6_grade_dir/serial.txt"
make -C code GRADE_TMP="$lab6_grade_dir/tree" \
    'CC=riscv64-unknown-elf-gcc -march=rv64gc_zicsr_zifencei' \
    "GDB=sh $lab6_grade_dir/gdb.sh" qemu=qemu-system-riscv64 grade
grep -E '\[Test (RR|Stride) Scheduler\] PASS|init check memory pass' "$LAB6_GRADE_SERIAL_PATH"
```

![最终集成评分与 QEMU 串口关键输出](images/集成.png)

图　最终整合后复跑课程评分，摘录了实际评分终端和 QEMU 串口输出。总分为 `60/60`，RR、Stride 两项测试均通过，原版 `priority` 正常退出并通过内存回收检查。

24 轮基准、四组普通启动、宿主机测试和评分的原始输出见[成员 B 实验记录](tests/sched-bench-results.txt)。

---

## 六、实验总结与收获

### 对操作系统的理解

**1. 本实验重要知识点与 OS 原理知识点的对应关系**

| 本实验知识点 | 对应 OS 原理知识点 | 含义、关系与差异 |
|--------------|-------------------|------------------|
| `struct proc_struct` 增加 `rq`、`run_link`、`time_slice`、`lab6_run_pool`、`lab6_stride`、`lab6_priority` | 进程控制块（PCB）与进程状态 | OS 原理中 PCB 是进程存在的唯一标志，保存标识、状态、上下文和调度信息；本实验在 PCB 中嵌入调度节点和参数，使进程对象可直接被链表或斜堆管理。差异在于 ucore 使用内嵌节点而非指针容器，且默认优先级固定为 1。 |
| `struct sched_class` 函数指针表与 `sched_class` 指针绑定 | 机制与策略分离、调度器模块化 | 原理上内核只提供调度机制，具体策略可按场景替换；ucore 用函数指针模拟面向对象接口，`schedule()` 只调用统一回调。差异是本实验通过编译宏绑定单一策略，没有运行时动态切换模块和内核模块加载机制。 |
| `struct run_queue` 同时包含 `run_list` 和 `lab6_run_pool` | 就绪队列、优先队列/平衡树 | 原理中就绪队列存放已具备运行条件、等待 CPU 的进程；ucore 用链表服务 RR/FIFO 的 O(1) 队首操作，用斜堆服务 Stride 的最小 stride 查询。差异是只有一个全局 `__rq`，没有每 CPU 队列、队列锁和优先级队列数组。 |
| `interrupt_handler()` 的 `IRQ_S_TIMER` 分支、`sched_class_proc_tick()`、`MAX_TIME_SLICE = 5` | 时钟中断、时间片、抢占式调度 | 原理中周期时钟中断使内核获得控制权，递减时间片并在耗尽时触发抢占；ucore 把节拍交给调度类接口，由策略决定何时置位 `need_resched`。差异是本实验内核态不可抢占，只有用户态陷入返回前检查标志，属于简化的抢占模型。 |
| `need_resched` 与 trap 返回检查、`cpu_idle()`、`do_yield()` | 延迟调度请求、主动调度与被动调度 | 原理中通过重调度标志把“请求切换”与“执行切换”解耦，避免在中断上下文直接切换；ucore 在用户态返回、idle 循环和主动让出/等待/退出路径触发 `schedule()`。差异是检查点位置固定且较少，内核线程必须主动让出 CPU。 |
| RR、Stride、FIFO、SJF 四种调度策略 | 时间片轮转、比例份额、先来先服务、短作业优先 | 原理中不同目标（公平性、响应时间、吞吐量、周转时间）对应不同算法；ucore 在同一接口下实现并定量比较。差异是本实验的任务时间和到达顺序高度可控，Stride 用线性权重，SJF 依赖已知迭代数而非真实 CPU burst 预测。 |
| `lab6_stride`、步长与 32 位回绕比较 | 加权公平调度、虚拟时间 | 原理中加权调度为每个任务维护虚拟运行时间，按权重分配 CPU 份额；ucore 用 `stride += BIG_STRIDE / priority` 和模空间比较器模拟虚拟时间单调增长。差异是 Stride 每轮只把最小 stride 推进一个步长，实现简单但需要额外处理准入窗口和溢出。 |
| `local_intr_save()`/`local_intr_restore()` 保护调度队列 | 临界区、互斥与原语 | 原理中调度数据结构必须互斥访问，防止并发修改队列和 PCB 状态；本实验在单核上通过关闭本地中断保护 `wakeup_proc()`、`schedule()` 等临界区。差异是未引入自旋锁、关中断与加锁先后规则以及多核同步问题。 |
| `proc_run()`、`switch_to()`、trapframe 保存恢复 | 上下文切换、用户态/内核态转换 | 原理中进程切换需要保存/恢复寄存器上下文和地址空间；Lab6 在 Lab4/5 的切换机制上只替换候选选择与入队出队逻辑。差异是本实验聚焦调度策略，不深入多级页表切换开销、TLB 刷新策略和完整中断嵌套。 |

**2. OS 原理中重要但本实验没有对应上的知识点**

- **多核调度与负载均衡**：per-CPU 运行队列、自旋锁与锁顺序、进程亲和性、跨核迁移、IPI 重调度通知、空闲 CPU 拉取任务和 NUMA/缓存亲和性等。本实验只有单核和全局队列，仅用本地关中断做同步。
- **实时调度**：速率单调（RM）、最早截止期优先（EDF）、截止期保证、最坏响应时间分析、优先级反转与优先级继承协议。本实验的 FIFO、RR、Stride 都不处理时间约束和优先级反转。
- **更先进的公平调度算法**：Linux CFS/EEVDF 的 `vruntime`、红黑树、sleeper fairness、权重到 CPU 份额的非线性映射、组调度（cgroups）和调度实体层次结构；本实验实现了教学版 Stride，未实现 CFS（Challenge 2 未选做）。
- **多级反馈队列与老化机制**：根据 CPU burst 历史动态调整优先级、时间片和反馈队列，用于兼顾交互任务响应和长任务吞吐；本实验只有静态优先级和固定时间片。
- **完整的抢占式内核**：内核态抢占点、可抢占临界区、自旋锁与抢占计数、实时抢占（PREEMPT_RT）以及中断线程化；本实验内核线程不可抢占，只能在原子状态外主动调用 `schedule()`。
- **调度器与内存/I/O 子系统的交互**：缺页和 I/O 阻塞引起的睡眠/唤醒对调度的影响、工作集和缓存局部性对性能的影响、调度指标与页面置换的耦合；本实验只做 CPU 密集型任务对照和简单的睡眠/唤醒语义。
- **现代调度器工程实践**：调度统计与可观测性、调度延迟测量、能耗感知调度（DVFS、大小核）、安全隔离、压力场景下的公平性和尾延迟。本实验通过小规模负载和串口/GDB 验证行为，未涉及大规模生产环境下的调优与统计。

**3. 小组成员个人体会**

**杨茜茹**

我在这次实验中区分了全局进程表和就绪队列。前者记录进程的存在，后者决定谁正在等待 CPU。睡眠进程仍需保留 PCB，但重新就绪之前不能参加选择。框架通过关闭本地中断保护调度操作，多核下不同 CPU 同时操作共享队列还需要额外同步；同时，临时调度类验证调用路径、正式策略验证算法正确性，两者的证据要分开采集。

**程子涵**

RR 把等待运行的进程按顺序轮转，Stride 把可运行进程的权重转成虚拟进度。两者都由节拍触发重新调度，区别在于候选者的选择规则。实测中 RR 的五个任务工作量接近，Stride 的排序与权重一致。比较 CPU 份额时，还要核对权重从何时生效，以及工作量计数的测量窗口；例如 `priority` 的短窗口偏差让我注意到初始权重设置时刻的影响，最终用固定集合长程测试和延长窗口分别验证。

**于蕾**

我在对照结果里看到，FIFO、RR 和 SJF 的第一批任务可以同在一个 tick 就绪，但各自的首次响应仍相差很大。指标的含义要跟着调度事件走。例如，某个短任务已经退出，父进程可能仍在等排在前面的长任务，此时拿 `waitpid()` 返回时刻计算周转会把短任务的实际耗时算长。另外，非抢占策略下“长任务已开始运行后到达的短任务不会被抢占”这一语义需要用白盒用例验证，不能只根据 QEMU 启动结果判断。本实验的选择和保护逻辑都运行在单核环境，多核运行队列之间的任务迁移、负载均衡和同步开销还需要另行研究。

### AI 协作开发的经验

这次实验里，框架更新、RR、Stride 和 Challenge 1 的代码主要靠提示词让 AI 生成，过程中有几点体会：

- **先写规格再写提示词**：把函数签名、允许修改的文件范围、前置/后置条件、失败回滚、边界用例和不变量写入 `[PROMPT]`、`[RELY]`、`[GUARANTEE]`、`[SPECIFICATION]`，AI 输出的代码更贴近框架约定，也更容易逐条验收。尤其是“保留课程 `lab6` 标记并用学号替换 `YOUR CODE`”“不得修改评分脚本和 Makefile”等约束要明确写出。
- **要求输出验证证据**：仅生成代码不够，提示词要求给出修改点、编译/测试命令、真实现象和仍需队友接入的依赖；验收时以宿主机测试、QEMU 串口、GDB 轨迹和课程评分的真实输出为准，不把“编译通过”等同于“算法正确”。
- **针对边界条件补充测试**：例如 RR 的全零队列初始化、重复入队、时间片为 0 或超限，Stride 的 32 位回绕、零权重、极大权重、非根节点删除和固定集合长期选取，FIFO/SJF 重复入队与未知估计等。先用独立测试缩小问题范围，再回到 QEMU 验证真实进程行为。
- **环境问题保留首条错误**：补丁拼接缺换行、`zifencei` 扩展选项、旧版工具链路径、GDB 与 QEMU 的目标架构握手等都曾造成“看起来像代码错误”的构建或评分失败。解决时保留完整命令和首条报错，修复后重跑并归档日志。

**杨茜茹**

补丁应用成功后仍可能出现语法错误。我通过重新编译定位到末尾换行问题，随后分别核对链接依赖与运行日志。临时类可以验证框架调用路径，正式算法的正确性还要结合实际策略输出判断。

**程子涵**

我先从框架调用顺序和课程测试写出接口约束，再分别用边界测试、QEMU 串口和 GDB 切换记录验证。显式测试接近回绕边界的两个键，可以发现普通无符号比较在常规初值用例中隐藏的问题。评分环境的启动错误也需要保留首条报错，用真实串口和分数确认工具参数修订是否有效。

**于蕾**

我把就绪、派发和退出的取样位置写进提示词，用串口里的三列原始时间逐项核对。FIFO 与 SJF 的接口测试可以先在宿主机跑，QEMU 再验证调度类绑定和实际进程行为。评分脚本能一次检查 RR、Stride 两套回调，实际启动的是哪种策略，我仍以启动打印为准；对 24 轮结果则按统一口径统计均值与最大值，并保留原始串口输出以便复核。

---
