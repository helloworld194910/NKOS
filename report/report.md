# 操作系统实验报告

## 实验基本信息

| 项目 | 内容 |
|------|------|
| **实验名称** | Lab6 进程调度 |
| **小组成员** | 2412790-杨茜茹、2413921-程子涵、2411824-于蕾 |
| **完成日期** | 【汇总负责人填写实际完成日期】 |

### 小组分工

练习分工

| 成员 | 负责的练习/模块 |
|------|----------------|
| 2412790-杨茜茹 | Lab2–5 公共依赖迁移、模块一调度框架更新与分析、独立验证 |
| 【B 填学号和姓名】 | Challenge 1、最终集成调试及提交 |
| 2413921-程子涵 | 模块二 RR、模块三 Stride 及策略切换验证 |

报告分工

杨茜茹填写模块一、流程图和框架验证。策略负责人补齐 RR 和 Stride 的实现、思考题和实验数据。汇总负责人撰写 Challenge 1 和最终验证，统一核对报告与提示词，填写完成日期。

---

## 一、实验目的

1. 理解可运行进程如何入队、被选择并获得 CPU，跟踪时钟中断到进程切换的路径。
2. 在相同调度接口下实现 RR 与 Stride，比较时间片与优先级对 CPU 分配的影响。
3. 通过扩展策略和统一负载，对照不同策略的响应时间和周转时间。

---

## 二、实验环境

| 成员 | AI 编程工具 | 底层模型 | 备注 |
|------|------------|---------|------|
| 2412790-杨茜茹 | Codex | 【杨茜茹核对本次模型版本】 | WSL、Make、QEMU virt |
| 【B 填写】 | 【工具】 | 【模型及版本】 | 【运行环境】 |
| 2413921-程子涵 | Codex | GPT-6 | WSL Ubuntu、RISC-V GCC 14.2.0、QEMU 4.1.1、GDB 17.1 |

【汇总负责人补充最终测试版本、交叉编译器和 QEMU 版本。】

---

## 三、实验整体逻辑分析

### 2.1 本章节的逻辑主线

Lab5 已经能创建、运行和回收用户进程。Lab6 把“哪些进程可以运行”和“下一次选谁”分别交给框架与调度类。迁移时我先接通进程和内存管理，再初始化调度相关字段，最后沿时钟中断和进程唤醒两条路径检查调度入口。

### 2.2 功能的逐步实现

1. 先恢复进程、地址空间和系统调用，让调度器有实际的用户负载可运行。
2. 通过统一的入队、选取、出队和节拍接口连接进程管理与调度策略。
3. 先用 RR 观察时间片轮转，再切换到 Stride，观察不同权重下的工作量分配。
4. 在相同负载下比较扩展算法，最后结合评分与整机运行记录核对结果。

---

## 四、实验内容与实现

### 功能模块一：调度器框架准备、代码更新与理解

**负责人：** 2412790-杨茜茹

#### 模块功能描述

**需要实现或修改的核心函数**

```c
static struct proc_struct *alloc_proc(void);
void interrupt_handler(struct trapframe *tf);
void schedule(void);
```

**功能说明**

我从原包 1af4921 出发，对照团队 Lab5 的 90973ce 完成迁移，公共基线为 723574e。

我以 Lab6 为底稿，保留调度类封装和用户程序 priority。迁移时除了补回物理页、页表、COW、进程创建与回收、Trap 和上下文切换，还核对了 gettime_msec 和 lab6_setpriority 到系统调用表的路径。前者供子进程判断运行时间，后者设置当前进程的权重。

在 alloc_proc 中，我将 rq 置空，分别初始化 run_link 和 lab6_run_pool，把 time_slice 和 lab6_stride 置零，lab6_priority 设为 1。分配 PCB 时进程还没有就绪，等 wakeup_proc 修改状态后才有机会入队。原包的 lab6_set_priority 会把传入的 0 转为 1。

在 interrupt_handler 的 IRQ_S_TIMER 分支，我重新设置时钟事件、递增 ticks，并在 current 有效时调用 sched_class_proc_tick。调度类可以据此决定时间片何时耗尽。把每次时钟中断都直接设成重新调度请求，会使调度类无法控制连续运行的时长。

#### 最终提示词

以下四项规格依据实际实现整理，可与[小组提示词](prompt.md)核对。

````markdown
## 1. 迁移全队基础功能

[PROMPT]

**任务**　以 Lab6 为底稿，参照 lab5 90973ce 恢复全队所需的 Lab2–5 实现，接通 priority 的启动和系统调用。

**操作要求**　你必须在项目中修改实际文件。范围仅限 code/kern 下 init/entry.S、mm/{default_pmm.c,pmm.c,vmm.c,vmm.h,mmu.h,kmalloc.c,kmalloc.h}、process/{proc.c,switch.S}、trap/{trap.c,trapentry.S}、syscall/syscall.c 和 code/user/libs 下 syscall.c、syscall.h、ulib.c、ulib.h。保留课程标记，本人 Lab6 实现用学号 2412790 替换 YOUR CODE。

**输出要求**　写入完整实现，列出修改点、实际验证命令、结果及仍需队友接入的依赖。

[RELY]

原有 proc.h 已增加调度字段，init.c 在 proc_init 前调用 sched_init。SYS_gettime 为 17，SYS_lab6_set_priority 为 255。RV64 用 a0 传调用号和返回值，a1 至 a5 传参。

[GUARANTEE]

恢复页分配、get_pte、page_insert、page_remove、copy_range、do_cow_pgfault 和 kmalloc_pages，接通 switch_to、Trap 保存恢复、proc_init、do_fork、do_execve、do_exit、do_wait、do_yield、do_kill、cpu_idle。保留 sys_gettime、sys_lab6_set_priority 及用户封装，默认加载 priority，兼容 TEST 指定程序。 只允许在指定范围内补充必要的内部辅助逻辑。保留现有公共接口、原始测试、评分脚本、Makefile 和队友策略文件。

[SPECIFICATION]

- **Pre-Condition**　使用原包 ABI、页表和 PCB 布局，前序版本及其依赖可查。
- **Post-Condition**　内存自检、用户态调用、创建与回收路径可用。
- **Case 1**　正常启动时能加载 priority，设置优先级并取得毫秒数。
- **Case 2**　重复 fork 后保留共享页的 COW 标记，写入时处理写缺页，最后等待子进程退出并检查内存。
- **Requirements**　保留失败回滚、引用计数、TLB 刷新及用户栈与内核栈切换。分别报告对象编译、正式链接、临时类验证结果。

## 2. 初始化进程调度字段

[PROMPT]

**任务**　在 lab6 function1-1 处补全新进程的调度状态。

**操作要求**　你必须在项目中修改实际文件。范围仅限 code/kern/process/proc.c 的 static struct proc_struct *alloc_proc(void)。保留课程标记，本人 Lab6 实现用学号 2412790 替换 YOUR CODE。

**输出要求**　写入完整实现，列出修改点、实际验证命令、结果及仍需队友接入的依赖。

[RELY]

proc.h 提供六个调度字段，list_init 和 skew_heap_init 分别初始化链表与斜堆节点。lab6_set_priority 将 0 归为 1。

[GUARANTEE]

保留原 PCB 字段初始化，成功时 rq=NULL、time_slice=0、lab6_stride=0、lab6_priority=1，初始化 run_link 和 lab6_run_pool。 只允许在指定范围内补充必要的内部辅助逻辑。保留现有公共接口、原始测试、评分脚本、Makefile 和队友策略文件。

[SPECIFICATION]

- **Pre-Condition**　kmalloc 已可用。
- **Post-Condition**　成功返回已初始化的 PCB，失败返回 NULL。
- **Case 1**　分配成功，节点独立且进程仍为 PROC_UNINIT。
- **Case 2**　分配失败，禁止解引用空指针或修改队列。
- **Requirements**　创建阶段不得入队。检查唤醒后的首次入队和重复挂接风险。

## 3. 接入时钟节拍

[PROMPT]

**任务**　在 lab6 function1-2 的 IRQ_S_TIMER 分支接通调度类节拍。

**操作要求**　你必须在项目中修改实际文件。范围仅限 code/kern/trap/trap.c 的 void interrupt_handler(struct trapframe *tf)。保留课程标记，本人 Lab6 实现用学号 2412790 替换 YOUR CODE。

**输出要求**　写入完整实现，列出修改点、实际验证命令、结果及仍需队友接入的依赖。

[RELY]

clock_set_next_event 设置下次时钟，ticks 为全局计数。sched_class_proc_tick 会将 idle 单独处理，trap 在用户态返回前检查退出和调度标志。

[GUARANTEE]

每次定时器中断重设时钟、递增一次 ticks，在 current 有效时转发一次节拍。 只允许在指定范围内补充必要的内部辅助逻辑。保留现有公共接口、原始测试、评分脚本、Makefile 和队友策略文件。

[SPECIFICATION]

- **Pre-Condition**　tf 有效，事件已分派到中断处理。
- **Post-Condition**　下一次时钟已安排，异步中断保留原 epc。
- **Case 1**　current 为空时只维护时钟。
- **Case 2**　普通进程由策略处理，idle 由封装设置请求，其他中断按原逻辑分派。
- **Requirements**　避免在中断分支直接切换或写死时间片。验证 tick 回调和用户计时。

## 4. 适配通用调度流程

[PROMPT]

**任务**　在 wakeup_proc 后的 Lab4 回填处实现适合 Lab6 的调度流程。

**操作要求**　你必须在项目中修改实际文件。范围仅限 code/kern/schedule/sched.c 的 void schedule(void)。保留课程标记，本人 Lab6 实现用学号 2412790 替换 YOUR CODE。

**输出要求**　写入完整实现，列出修改点、实际验证命令、结果及仍需队友接入的依赖。

[RELY]

已有 sched_class_enqueue 过滤 idle，sched_class_pick_next 返回候选或 NULL，sched_class_dequeue 摘除候选。proc_run 负责实际切换。

[GUARANTEE]

保存并关闭本地中断，清除 need_resched，按状态入队，选择并摘除候选或回退 idle，递增 runs，按需切换并还原中断状态。 只允许在指定范围内补充必要的内部辅助逻辑。保留现有公共接口、原始测试、评分脚本、Makefile 和队友策略文件。

[SPECIFICATION]

- **Pre-Condition**　调度类及队列已经初始化，current 有效。
- **Post-Condition**　被选中的普通进程已离开就绪队列，原执行流恢复时还原此前中断状态。
- **Case 1**　可运行普通进程重新参与选择，选回自身时跳过 proc_run。
- **Case 2**　睡眠、僵尸进程不重新入队，空队列选 idle，不对空指针执行 dequeue。
- **Requirements**　保持队列操作处于本地中断保护范围内，保留 sched_init 的默认绑定和 wakeup_proc。验证空队列、唤醒与等待回收。
````

#### 实现迭代过程

##### 第一次迭代

第一次构建在 sched.c 第 88 行的左花括号处报错。检查补丁发现原文件以单行注释结束，末尾缺少换行，拼接后函数声明也被注释掉了。我把声明移到独立一行，重新构建后通过编译。

##### 第二次迭代

链接阶段只报告 default_sched_class 未定义。此时正式 RR 尚未接入。我在临时副本中接入简化调度类，检查用户程序能否运行到回收结束，并把正式策略的份额和时间片检查留到集成阶段。

### 练习：调度器框架六问

**负责人：** 2412790-杨茜茹

**1. 调度类接口如何分工？** init 在绑定策略后初始化队列。enqueue 在唤醒进程或重新放回当前可运行进程时调用。pick_next 选择候选者，dequeue 由框架随后调用以摘除选中的进程。proc_tick 在普通进程收到时钟节拍时更新调度状态。函数指针使同一段 schedule 可以调用不同策略，框架只依赖接口约定。

**2. 为什么需要运行队列？** Lab5 的 schedule 从 proc_list 逐项寻找 PROC_RUNNABLE，睡眠和僵尸进程也在全局进程表中。Lab6 单独维护等待运行的集合。RR 按先后次序取链表队首，Stride 按累计 stride 取斜堆堆顶。run_list 和 lab6_run_pool 让两种策略共用一套接口，各自维护对应容器。

**3. 三个框架函数如何配合？** Lab5 直接从全局进程链表选人。Lab6 的 sched_init 先绑定策略，wakeup_proc 在关中断保护下将非僵尸、尚未就绪的进程置为可运行，清除 wait_state，并把非当前进程交给入队封装。重复唤醒已就绪进程会告警。我补入的 schedule 保存并关闭本地中断，清除当前请求，按状态重新入队，选择并摘除下一进程。空队列回退到 idleproc，增加 next->runs，只有 next 与 current 不同时才调用 proc_run，恢复执行后还原中断状态。

**4. 启动时如何绑定？** kern_entry 进入 kern_init，经过 pmm_init、pic_init、idt_init 和 vmm_init 后调用 sched_init。它初始化 timer_list，选择 default_sched_class，让 rq 指向静态队列 __rq，设置 max_time_slice 为 MAX_TIME_SLICE（5），调用类的 init 并打印名称。随后 proc_init 创建进程，clock_init 设置时钟，intr_enable 开中断，最后进入 cpu_idle。

**5. 调度请求何时执行？** need_resched 记录一次待处理的调度请求。用户态陷入时，trap 在返回前先检查退出标志，再检查调度请求。内核态中断返回时跳过这段检查，空闲进程还会在 cpu_idle 中检查请求。进程主动等待或退出也可直接调用 schedule。

```mermaid
flowchart TD
    A[时钟中断] --> B[重设时钟并递增 ticks]
    B --> C{current 有效}
    C -->|否| Z[返回]
    C -->|是| D{是否 idle}
    D -->|是| E[设置 need_resched]
    D -->|否| F[调用策略 proc_tick]
    F --> G{来自用户态}
    E --> G
    G -->|否| H[返回内核，idle 在循环中检查请求]
    G -->|是| I{有退出标志}
    I -->|是| J[do_exit 置为僵尸后调度]
    I -->|否| K{need_resched}
    K -->|否| Z
    K -->|是| L[schedule 保存中断状态并清除请求]
    H -->|idle 有请求| L
    J --> L
    L --> M[仅将普通可运行进程 enqueue]
    M --> N{pick_next 有候选}
    N -->|是| O[dequeue 摘除候选]
    N -->|否| P[选择 idleproc]
    O --> Q[增加 runs]
    P --> Q
    Q --> R{next 与 current 不同}
    R -->|是| S[proc_run 切换]
    R -->|否| T[还原中断状态]
    S -->|原执行流恢复后| T
```

**6. 如何更换算法？** 在策略文件实现五个接口并定义调度类对象，经头文件声明后，在 sched_init 中选择目标对象。例如从 default_sched_class 切换到 stride_sched_class。检查启动打印的类名，再结合用户负载验证行为。两个调度类的接口测试都通过，也不能单独说明当前启用了哪一个。

---

### 功能模块二：Round Robin

**负责人：** 2413921-程子涵

#### 模块功能描述

**需要实现或修改的核心函数**

```c
static void RR_init(struct run_queue *rq);
static void RR_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void RR_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *RR_pick_next(struct run_queue *rq);
static void RR_proc_tick(struct run_queue *rq, struct proc_struct *proc);
```

**功能说明**

在 `code/kern/schedule/default_sched.c` 注册 `default_sched_class`，类名为 `RR_scheduler`。`RR_init` 用 `list_init` 初始化循环双向链表的哨兵，清零 `proc_num`，设置 `max_time_slice = MAX_TIME_SLICE`。原包测试以全零队列调用初始化，因此策略初始化需要设置时间片上限。

`RR_enqueue` 根据 `proc->rq` 防止重复挂接，用 `list_add_before(&rq->run_list, &proc->run_link)` 将进程放在哨兵前，即队尾。时间片在 `(0, max_time_slice]` 内时保留，其余情况重置为上限。`RR_pick_next` 用 `list_next` 取队首，再用 `le2proc` 得到 PCB。空队列返回 `NULL`。框架紧接着调用 `RR_dequeue`，它核对归属，用 `list_del_init` 摘除并重置节点，清空 `proc->rq` 且递减队列计数。

`RR_proc_tick` 每个节拍最多扣减一个单位，到零后设置 `need_resched`，由框架检查该标志并安排切换。空闲进程由 `sched_class_enqueue()` 排除，队列为空时由 `schedule()` 选择 `idleproc`。按当前时钟设置，每片 5 tick 对应约 50 ms 的内核计时。

#### 最终提示词

以下为按公共基线和实际实现整理的复现规格。[小组提示词](prompt.md#功能模块二round-robin)

````markdown
### 1. 实现单核时间片轮转调度类

[PROMPT]

**任务**　在 `code/kern/schedule/default_sched.c` 实现 Round Robin。等待运行的进程按进入就绪队列的顺序获得 CPU。进程用完时间片后，由公共调度框架重新入队，轮到下一名就绪进程。

**实现思路**　以 `run_list` 为循环双向链表的哨兵，通过 `proc->run_link` 挂接 PCB。入队放在哨兵前，选取读取哨兵的后继，出队摘除并重置该节点。`proc->rq` 记录归属，`proc_num` 记录排队数量。时钟节拍通过策略接口更新当前进程的时间片。

**操作要求**　直接编辑 `code/kern/schedule/default_sched.c`，修改范围限于 `lab6 function2` 对应的 RR 实现、必要的现有头文件引用和调度类注册。保留 `lab6 function2` 标记，把这一处 `YOUR CODE` 替换为 `2413921`。复用公共 `sched.c`、PCB 字段、测试、用户程序和构建入口。

**输出要求**　给出实际修改的接口、执行的测试命令和结果，并分别指出队列轮转与 QEMU 启动由哪条输出验证。

[RELY]

1. `code/kern/schedule/sched.h` 声明 `struct sched_class` 的五个回调。`struct run_queue` 提供 `list_entry_t run_list`、`unsigned int proc_num` 和 `int max_time_slice`。`MAX_TIME_SLICE` 为 5。
2. `code/kern/process/proc.h` 提供 `struct run_queue *rq`、`list_entry_t run_link`、`int time_slice` 和 `volatile bool need_resched`。公共 `alloc_proc()` 将 `rq` 置为 `NULL`、将 `time_slice` 置为 0，并初始化 `run_link`。用 `le2proc(link, run_link)` 从节点取得 PCB。
3. `code/libs/list.h` 已提供 `list_init`、`list_add_before`、`list_del_init`、`list_next` 和 `list_empty`。在 `run_list` 哨兵前插入即为入队尾。`list_del_init` 同时摘除节点并恢复独立的环。
4. `code/kern/schedule/sched.c` 中，唤醒或重新调度时由框架负责关本地中断、过滤 `idleproc` 和调用入队。`schedule()` 先选取，再单独摘除候选进程。空队列由框架回退到 `idleproc`，节拍处理只提交重调度请求。

[GUARANTEE]

```c
static void RR_init(struct run_queue *rq);
static void RR_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void RR_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *RR_pick_next(struct run_queue *rq);
static void RR_proc_tick(struct run_queue *rq, struct proc_struct *proc);
```

将五个函数注册到 `default_sched_class` 对应的回调，类名为 `RR_scheduler`。每个 PCB 至多属于一个就绪队列。链表中普通进程的节点数、`proc_num` 和各 PCB 的归属必须一致。实际进程切换由公共 `schedule()` 负责。

[SPECIFICATION]

#### `RR_init`

- **Pre-Condition**　`rq` 指向可写的队列，允许所有字段起初为零。
- **Post-Condition**　`run_list` 的前驱和后继均指向哨兵本身，`proc_num = 0`，`max_time_slice = 5`。
- **Case 1**　对全零结构初始化后立即调用 `RR_pick_next()`，应返回 `NULL`。
- **Requirements**　用 `list_init()` 建立链表环，显式设置时间片上限。

#### `RR_enqueue`

- **Pre-Condition**　队列已初始化。未入队 PCB 的 `run_link` 是独立节点。
- **Post-Condition**　首次入队将 PCB 放到队尾，记录 `proc->rq = rq`，`proc_num` 增加 1。
- **Case 1**　`time_slice` 为 3 时原样保留。为 0、负值或超过 5 时补到 5。
- **Case 2**　进程已归属当前队列或另一合法队列时直接返回，所有队列状态保持原值。
- **Requirements**　先检查归属，再检查独立节点。用 `list_add_before()` 挂到哨兵前。

#### `RR_dequeue`

- **Pre-Condition**　进程属于传入队列，节点已挂接，`proc_num > 0`。
- **Post-Condition**　`run_link` 恢复为独立节点，`proc->rq = NULL`，`proc_num` 减少 1，剩余时间片按原值保留。
- **Case 1**　摘除唯一节点后队列为空，下一次选取返回 `NULL`。
- **Requirements**　校验归属与计数，使用 `list_del_init()`，让该进程可再次合法入队。

#### `RR_pick_next`

- **Pre-Condition**　`run_list` 已初始化，队列结构一致。
- **Post-Condition**　返回队首 PCB 或 `NULL`，候选节点留待框架出队。
- **Case 1**　依次入队 A、B，应选 A。对 A 执行一次出队并重新入队后，应选 B。
- **Case 2**　队列为空时直接返回 `NULL`。
- **Requirements**　用 `list_next()` 和 `le2proc()` 取候选者，保留节点链接和计数。

#### `RR_proc_tick`

- **Pre-Condition**　`proc` 为框架传入的普通运行进程。
- **Post-Condition**　时间片为正时消耗一单位，耗尽时设置 `need_resched = 1`，原有调度请求得到保留。
- **Case 1**　时间片从 3 减至 2 时保留原调度标志。从 1 减至 0 时置位。
- **Case 2**　时间片已经为 0 时请求调度，后续节拍仍保持 0。
- **Requirements**　节拍回调只操作时间片和重调度标志。

**验收**　执行课程测试和 `report/tests/cheng-sched.c` 对应的 RR 边界测试。启动 RR 时确认 `RR_scheduler`。在持续竞争负载中验证进程轮转，再检查 `priority` 退出及内存回收。
````

#### 实现迭代过程

##### 第一次迭代

先根据公共基线的 `pick_next`、`dequeue` 调用顺序实现接口。首次整机编译在公共基线的 `fence.i` 汇编处报缺少 `zifencei`。截图复测时，交互终端的 `PATH` 优先选中了旧版 SiFive 工具链，汇编器也无法处理显式的扩展选项。固定使用 `/usr/bin` 下的 RISC-V GCC 14.2.0 及其配套工具，再传入 `-march=rv64gc_zicsr_zifencei`，两种策略均成功链接并启动。独立测试补齐 `code/kern/mm` 头文件搜索路径后编译通过。

#### 练习与分析

**对照 Lab5 与 Lab6 的 `schedule()`**　Lab5 从 `current` 所在位置开始沿 `proc_list` 查找 `PROC_RUNNABLE`，选取顺序取决于全局进程链表。Lab6 先把仍可运行的当前进程交给调度类，再选择、出队，最后按需切换。直接照搬 Lab5 会绕过策略的队首和堆顶，PCB 的运行队列归属与实际运行状态也可能脱节。

**公平性和时间片**　持续就绪的同类任务依次获得 CPU。五个 `priority` 子进程设置不同优先级，本次 RR 的工作量仍集中在 82.4 万至 84.4 万次（见 5.2）。在 `N` 个任务持续就绪、以满片执行且忽略切换成本时，一个任务轮完后最多等待其余 `N−1` 个时间片。缩小时间片可缩短等待，同时增加切换频率和缓存开销。加大时间片减少切换，队首长任务会延长后到任务的首次响应。一次实测比较了相同时间片下的任务工作量，时间片敏感性依据调度规则分析。

**优先级 RR 提示词扩展**　要求定义权重到优先级队列的映射，高优先级先选，同级队尾入队和队首出队。明确高优任务唤醒时的抢占点、剩余片处理、优先级变更后的移队和低优任务的老化规则。用同级轮转、较高优先级唤醒和混合负载下低优任务可取得进展验证。

**多核提示词扩展**　当前单队列由本地关中断保护，多核共享队列时需要跨核同步。提示词应规定每核运行队列与自旋锁、上下文切换前后的锁边界、跨核迁移的取锁顺序和亲和性约束、跨核唤醒的重调度通知，以及同一 PCB 同时只能属一个队列或一颗 CPU 的不变量。用并发唤醒、迁移、负载均衡和各核 idle 回退验收。

---

### 功能模块三：Stride Scheduling

**负责人：** 2413921-程子涵

#### 模块功能描述

**需要实现或修改的核心函数**

```c
static int proc_stride_comp_f(void *a, void *b);
static void stride_init(struct run_queue *rq);
static void stride_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void stride_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *stride_pick_next(struct run_queue *rq);
static void stride_proc_tick(struct run_queue *rq, struct proc_struct *proc);
void sched_init(void);
```

**功能说明**

在 `code/kern/schedule/default_sched_stride.c` 注册 `stride_sched_class`，类名为 `stride_scheduler`。`stride_init` 清空堆根和计数，设置时间片上限。`stride_enqueue` 插入 PCB 的斜堆节点并保存新根，更新队列归属和计数，保留累计 stride 以及有效剩余时间片。`stride_dequeue` 保存删除后的根，清空被删节点的父、左、右链接，清理归属和计数。

`stride_pick_next` 在空堆时返回 `NULL`。否则取根，将被选进程的累计 stride 增加 `max(1, BIG_STRIDE / effective_priority)`，其中优先级 0 按 1 计算。`proc_stride_comp_f` 从斜堆节点得到 PCB，在 32 位模空间比较步长差。`schedule()` 在选中后立即摘除根节点，堆内其他节点的键保持原值，删除操作随后合并原根的两棵子堆。`stride_proc_tick` 按时间片请求重调度，统一框架保持 `idleproc` 回退。

`code/kern/schedule/sched.c` 的 `sched_init()` 默认绑定 `stride_sched_class`。编译时定义 `LAB6_SCHED_RR` 则绑定 `default_sched_class`，切换时先 `make -C code clean`。两个策略对象同时保留给评分代码和小组集成。

#### 最终提示词

以下为按公共基线和实际实现整理的复现规格。[小组提示词](prompt.md#功能模块三stride-scheduling)

````markdown
### 1. 实现按权重分配 CPU 的 Stride 调度类

[PROMPT]

**任务**　在 `code/kern/schedule/default_sched_stride.c` 实现 Stride 调度。为每个进程维护累计虚拟进度 `lab6_stride`。从斜堆选取虚拟进度最小的进程，按权重推进该进程的进度，再由框架摘除并调度。权重较高的进程每次推进较少，持续竞争时获得更多次选取。

**实现思路**　用 PCB 内嵌的节点建立斜堆，存回每次插入和删除返回的新根。比较时将 32 位无符号差值解释为模空间中的有向差。保留进程已累计的进度，步长按当前权重计算。

**操作要求**　直接编辑 `code/kern/schedule/default_sched_stride.c`，修改范围限于 `lab6 function3` 对应的策略实现、必要的现有头文件引用和类注册。保留课程标记，把这一处 `YOUR CODE` 替换为 `2413921`。复用现有斜堆、PCB、公共调度框架和课程测试。

**输出要求**　说明堆根与节点归属如何维护、何时推进进度、回绕比较适用的前提。给出边界测试和固定竞争集合长程分配的实际结果。

[RELY]

1. `code/kern/schedule/sched.h` 为队列提供 `skew_heap_entry_t *lab6_run_pool`、`proc_num` 和 `max_time_slice`。`MAX_TIME_SLICE` 为 5。
2. `code/kern/process/proc.h` 的 `lab6_run_pool` 是 PCB 内嵌节点，`lab6_stride` 和 `lab6_priority` 均为 `uint32_t`。公共 `alloc_proc()` 将 `rq` 置空、时间片和累计进度置零，权重设为 1，并初始化斜堆节点。`lab6_set_priority()` 将设置为 0 的权重归为 1，策略入口也要覆盖直接传入零权重的测试 PCB。
3. `code/libs/skew_heap.h` 的 `skew_heap_insert()` 和 `skew_heap_remove()` 都返回堆根。`skew_heap_merge()` 以比较器返回精确的 `-1` 判断第一个节点在前。使用 `skew_heap_init()` 清空节点的父、左、右指针，用 `le2proc(node, lab6_run_pool)` 恢复 PCB。
4. `schedule()` 调用 `pick_next()` 后立即调用 `dequeue()`。这段路径受本地关中断保护。`pick_next` 更新的键只属于即将摘除的根，摘除时由原根的两棵子堆合并出新根。

[GUARANTEE]

```c
static int proc_stride_comp_f(void *a, void *b);
static void stride_init(struct run_queue *rq);
static void stride_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void stride_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *stride_pick_next(struct run_queue *rq);
static void stride_proc_tick(struct run_queue *rq, struct proc_struct *proc);
```

将策略回调注册到 `stride_sched_class`，类名 `stride_scheduler`。堆根、进程数和 PCB 队列归属同步更新。`lab6_stride` 采用 32 位无符号存储，重新就绪保留累计进度。步长范围为 `[1, 0x7fffffffU]`，比较只在待比较的理论进度差绝对值小于 `2^31` 时有明确顺序。

[SPECIFICATION]

#### `proc_stride_comp_f`

- **Pre-Condition**　两个参数指向有效 PCB 的斜堆节点，理论进度差绝对值小于 `2^31`。
- **Post-Condition**　左侧理论进度在前返回 `-1`，相等返回 `0`，在后返回 `1`。
- **Case 1**　比较同值返回 `0`。当左值为 `0xfffffffe`、右值为 `0xffffffff` 时返回 `-1`。
- **Case 2**　左侧加 100 并回绕为 98 后，同 `0xffffffff` 比较应返回 `1`。相应的 16 位例子用 65534、65535 和 98 说明。
- **Requirements**　先以 `uint32_t` 计算 `left - right`，再判断差值是否为 0 及最高位。避免直接按无符号存储值排序。

#### `stride_init`

- **Pre-Condition**　`rq` 指向可写队列，允许其字段起初为零。
- **Post-Condition**　堆根为空，`proc_num = 0`，`max_time_slice = 5`。
- **Case 1**　初始化后立即选取应得到 `NULL`。
- **Requirements**　用 `lab6_run_pool` 表示空堆和堆根。

#### `stride_enqueue`

- **Pre-Condition**　队列已初始化，PCB 使用其内嵌斜堆节点。
- **Post-Condition**　将首次入队节点插入堆，保存返回的根，设置 PCB 归属并增加计数。
- **Case 1**　重新入队保留 `lab6_stride`。保留 1 至 5 的剩余片，其余情况补到 5。
- **Case 2**　PCB 已属当前队列或另一合法队列时直接返回，根、计数和进度保持原值。
- **Requirements**　指定同一个比较器完成所有斜堆操作。

#### `stride_dequeue`

- **Pre-Condition**　PCB 属于该队列，堆及计数有效。
- **Post-Condition**　保存删除返回的根，初始化被摘除节点并清空 `proc->rq`，计数减 1。
- **Case 1**　删除根时，子堆合并后得到新根。删除最后一个元素时，根变为 `NULL`。
- **Case 2**　删除非根节点时，堆中其余元素仍能按进度顺序选取，被摘除节点的三个链接均为空。
- **Requirements**　使用 `skew_heap_remove()` 并将返回值写回原队列，累计进度和剩余片供后续运行使用。

#### `stride_pick_next`

- **Pre-Condition**　非空堆的根是理论进度最小者。调度器会立即摘除被选根。
- **Post-Condition**　返回堆根的 PCB 并推进该 PCB 的累计进度，根的摘除由后续出队完成。
- **Case 1**　空堆返回 `NULL`。非空时用 `BIG_STRIDE = 0x7fffffffU` 除以有效权重，权重 2 的单次推进量为 `0x3fffffffU`。
- **Case 2**　权重 0 按 1 计算，结果为 `0x7fffffffU`。权重大到整数商为零时，单次步长取 1。
- **Requirements**　以无符号加法累积进度。一次选取只推进一次；调用方须在再次选取或插入之前先摘除候选根。

#### `stride_proc_tick`

- **Pre-Condition**　框架传入当前正在运行的普通进程。
- **Post-Condition**　扣减一个有效时间片单位，耗尽时设置 `need_resched = 1`。
- **Case 1**　`time_slice = 1` 的进程收到节拍后变为 0 并请求重调度。后续节拍保持 0。
- **Requirements**　进度由选取时更新，节拍处理使用时间片与调度请求字段。

**验收**　构造两个键跨越 32 位边界的 PCB，验证 A 回绕后重新入队，下一次选择 B。用初始进度在同一窗口内的一组持续竞争进程测量权重对应的选取次数。从“只推进最小值且每次最多推进 `BIG_STRIDE`”推导最大差界，并说明晚到或长期睡眠的进程重新进入时，仍须满足同一比较窗口的前提。

### 2. 接入启动策略并验证实际绑定

[PROMPT]

**任务**　在 `code/kern/schedule/sched.c` 的 `sched_init()` 绑定点接入 Stride，并给 RR 保留构建时切换入口。直接修改该绑定点。沿用现有的初始化顺序、类接口、课程评分与用户程序。记录两种启动类名及 `priority` 的实测结果。

[RELY]

`default_sched.h` 已声明 `default_sched_class` 和 `stride_sched_class`。原 `sched_init()` 初始化定时器链表，绑定类后初始化 `__rq` 和 `max_time_slice`，再调用对应类的 `init` 并打印 `sched class: %s`。构建入口支持通过 `DEFS` 传递定义。课程评分直接引用两种类的符号。

[GUARANTEE]

沿用 `void sched_init(void)`，默认指向 `stride_sched_class`。定义 `LAB6_SCHED_RR` 时指向 `default_sched_class`。两种策略通过现有构建入口共同链接。策略确定后再初始化队列，启动日志中的类名来自实际绑定对象。

[SPECIFICATION]

- **Pre-Condition**　两个策略均实现完整回调，公共基线可启动用户态程序。
- **Post-Condition**　启动时恰好绑定一个策略；运行队列按实际所选策略初始化。
- **Case 1**　清理后以 `DEFS=-DLAB6_SCHED_RR` 构建，QEMU 应显示 `sched class: RR_scheduler`，验证 `priority` 各任务可轮转并退出。
- **Case 2**　清理后按默认参数构建，QEMU 应显示 `sched class: stride_scheduler`。记录权重 1～5 对应的 `acc`、`sched result` 和内存回收结果。
- **Requirements**　用原版 `make grade` 验证两类接口。把短窗口 `priority` 的累计工作量与固定竞争集合的长程选取次数分别记录，保留真实输出和复现命令。
````

#### 实现迭代过程

##### 第一次迭代

核对 `skew_heap_merge` 只在比较结果等于 `-1` 时选第一个节点，比较器明确返回 `-1`、`0` 或 `1`。用跨回绕边界的选取测试核对斜堆根，并用 15,000 次选取复核固定竞争集合的权重关系。

##### 第二次迭代

课程评分首次没有获得串口日志。按 5.3 的命令补齐本机工具参数复测。实际 `priority` 短窗口的工作量比与长程选取次数分别记录。

#### 练习与分析

**16 位补图**　初值 `A = 65534`、`B = 65535`，先选 A。A 加 100 后理论值为 `65634`，其 16 位存储值为 `98`。模 `65536` 的差 `98 − 65535` 等于 `99`，表示 A 仍比 B 大 99，下一轮应选 B。直接比较两个无符号存储值会再次选 A。

**32 位比较和步长上界**　令 `delta = a - b`，无符号减法自动按模 `2^32` 计算。差为零时等价，最高位为 1 时视为负差，其余非零值为正差。这一规则在真实差值绝对值严格小于 `2^31` 时给出正确顺序。恰差半圈时无法由两个存储值判断方向，因此取 `BIG_STRIDE = 2^31 − 1`。宿主测试使用 `0xfffffffe` 和 `0xffffffff`，使 A 加 100 后存为 98，随后确实选到 B。

设一组持续竞争的进程初始最大值和最小值差不超过 `S`，且每轮推进量在 `[1, S]`。零初值满足此前提。设更新前的范围为 `[m, m+S]`，被选的最小值 `m` 加一步后仍位于该范围内，其他值保持原位。于是更新后最大值与最小值之差仍至多为 `S`，归纳得证。本实现取 `S = BIG_STRIDE`。若加入进程，其理论 stride 须能与已有值放进同一宽度为 `S` 的窗口，范围证明才可继续使用。任意时长的睡眠再唤醒和晚期加入会破坏这个前提，工程化推广可记录额外的虚拟时间基准来处理准入位置。本次保留课程的累计 stride 字段和再入队语义。

**长期 CPU 份额**　设进程 `i` 的固定步长为 `d_i`，被选了 `n_i` 次，理论累计值为 `s_i(0) + n_i d_i`。由于累计值之差有界，运行足够久后，各进程的 `n_i d_i` 随同一虚拟进度增长，选取次数比趋近于步长的倒数比。当权重处于整数除法误差很小的范围，`d_i ≈ BIG_STRIDE / priority_i`，所以 `n_i` 的比例接近权重比例。每次消耗相同大小的时间片时，CPU 时间也接近该比例。极大权重会触发最小步长钳制。设权重本身、主动让出和测量窗口改变时，选取次数与用户程序累计工作量须分别解释。

---

### Challenge 1：其他基本调度算法

**负责人：** 【B 填写学号和姓名】

#### 模块功能描述

**需要实现或修改的函数**　【B 补实际文件及函数签名，覆盖 FIFO 及实际追加的算法、接入位置和测试负载。】

**功能说明**　【B 说明执行过程、关键状态和边界处理。】

#### 最终提示词

【B 将 prompt.md 对应任务的完整四段式提示词填入此处。】

#### 实现迭代过程

##### 第一次迭代

【B 填实际结果、遇到的问题、原因及修订方法。后续迭代按实际次数追加。】

#### 练习与分析

【B 填写】说明选取算法的依据、统一负载、计时方法、首次响应时间和周转时间的计算方式。给出实测对照表及适用场景。

### Challenge 2：CFS（自愿选做，不计分）

【汇总负责人确认是否选做。若开展，补负责人、实现、提示词、测试与分析。】

---

## 五、测试与验证

### 5.1 杨茜茹 · 调度框架独立验证

我执行了 `make -B -k -j1 -C code`。公共基线的源文件通过编译，正式链接还需要 default_sched_class。我随后运行 `python3 check_runtime.py`，在临时工程中用每个节拍请求调度的测试类运行 priority。测试类会断言入队进程为普通可运行进程、节点未重复挂接，出队时检查队列归属。

![框架独立验证](screenshots/yang-lab6-framework-qemu.png)

图　[独立验证日志摘要](logs/yang-lab6-framework.txt)。时钟回调打印 A: tick reached scheduler。父进程收到了 PID 3～7 的五份计算结果，累计工作量依次为 408000、408000、412000、408000、400000。父进程打印的时间均为 2020 ms。随后观察到 all user-mode processes have quit 和 init check memory pass。测试类没有按优先级分配时间，1 1 1 1 1 只描述本次负载结果。

正式策略的启动、运行与回收记录见 5.2 和 5.3。

### 5.2 RR 运行验证

**负责人：** 2413921-程子涵

调度代码版本 `3d13127`。从仓库根目录执行以下命令，固定使用 `/usr/bin` 中的 RISC-V 工具链。测试结束后 QEMU 会进入监视器，`timeout` 会在 15 秒时结束它。截图末尾的 `Terminated` 出现在内存回收检查通过之后。

```sh
lab6_tools=(GCCPREFIX=/usr/bin/riscv64-unknown-elf- \
    'CC=/usr/bin/riscv64-unknown-elf-gcc -march=rv64gc_zicsr_zifencei')
make -C code clean &&
make -C code -j4 "${lab6_tools[@]}" DEFS=-DLAB6_SCHED_RR &&
timeout 15s make -C code "${lab6_tools[@]}" DEFS=-DLAB6_SCHED_RR qemu 2>&1 |
    sed -u -n '/^sched class:/,/^init check memory pass\./p'
```

![程子涵的 RR 启动与 priority 运行截图](screenshots/cheng-lab6-rr-qemu.png)

图　程子涵的 WSL 终端截图。启动打印 `RR_scheduler`，PID 3～7 的 `acc` 依次为 `836000 828000 824000 844000 828000`，程序输出 `sched result: 1 1 1 1 1`。子进程全部退出并通过内存回收检查。[同一代码版本的独立复测串口记录](logs/cheng-lab6-rr.txt)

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

调度代码版本 `3d13127`。沿用 5.2 设置的 `lab6_tools`，清理 RR 产物，重新构建默认的 Stride 内核，使用课程原版 `priority`。

```sh
make -C code clean &&
make -C code -j4 "${lab6_tools[@]}" &&
timeout 15s make -C code "${lab6_tools[@]}" qemu 2>&1 |
    sed -u -n '/^sched class:/,/^init check memory pass\./p'
```

![程子涵的 Stride 启动与 priority 运行截图](screenshots/cheng-lab6-stride-qemu.png)

图　程子涵的 WSL 终端截图。启动打印 `stride_scheduler`，进程正常退出并通过内存回收检查。下表按截图中的 PID 顺序列出累计工作量。[同一代码版本的独立复测串口记录](logs/cheng-lab6-stride.txt)

| 子进程 PID | 优先级 | 累计 `acc` | 相对最低权重的工作量 | 理论比 |
|---:|---:|---:|---:|---:|
| 3 | 1 | 384,000 | 1.00 | 1 |
| 4 | 2 | 576,000 | 1.50 | 2 |
| 5 | 3 | 768,000 | 2.00 | 3 |
| 6 | 4 | 956,000 | 2.49 | 4 |
| 7 | 5 | 1,156,000 | 3.01 | 5 |

本次程序打印 `sched result: 1 2 2 2 3`，这是将工作量比四舍五入后的输出。约 2 秒的运行结果呈现权重顺序，和理想比例存在明显偏差。所有子进程从默认权重 1 出发，到第一次得到 CPU 才设置目标权重。`acc` 以每 4,000 次循环检查一次全局时钟，包含各自的首片和停止时刻差异。独立测试从权重已生效的固定集合开始，进行 15,000 次 `pick_next → dequeue → enqueue`，五个进程分别被选中 `1000 2000 3000 4000 5000` 次。该测试也验证了 32 位回绕、非根节点删除、零优先级和极大权重。[独立测试输出](logs/cheng-lab6-host.txt)

**延长测量验证**　在 `3d13127` 的临时副本从 2,000 ms 延长到 12,000 ms。PID 3～7 的 `acc` 分别为 `1,824,000`、`3,468,000`、`5,168,000`、`6,868,000`、`8,436,000`，比例为 `1.00 : 1.90 : 2.83 : 3.77 : 4.63`，输出 `sched result: 1 2 3 4 5`。五个子进程均在全局内核计时 12,010 ms 结束，内存回收通过。临时副本只调整测量时长，正式提交使用课程原版 `priority.c`。[长窗口命令与串口记录](logs/cheng-lab6-stride-long.txt)

**课程评分**　原版脚本在临时副本注入两组策略测试。本机 GCC 需要显式 ISA 参数，脚本以 `print-qemu` 读取小写变量 `qemu`。GDB 17.1 直接连接 QEMU 4.1.1 时曾报 `Truncated register 37 in remote 'g' packet`。适配脚本先指定 `riscv:rv64` 并加载 `bin/kernel`，再执行原评分脚本的 GDB 命令。最终两条策略测试均为 `PASS`，得分 `60/60`。[独立复测评分输出](logs/cheng-lab6-grade.txt) · [独立复测串口记录](logs/cheng-lab6-grade-serial.txt)

```sh
export LAB6_GRADE_SERIAL_PATH=/tmp/cheng-lab6-grade-serial.txt
make -C code "${lab6_tools[@]}" \
    "GDB=sh $PWD/report/tests/cheng-grade-gdb.sh" qemu=qemu-system-riscv64 grade
grep -E '\[Test (RR|Stride) Scheduler\] PASS' "$LAB6_GRADE_SERIAL_PATH"
```

![程子涵的课程评分截图](screenshots/cheng-lab6-grade.png)

图　程子涵的 WSL 终端截图，记录 `Total Score: 60/60`、`[Test RR Scheduler] PASS` 和 `[Test Stride Scheduler] PASS`。

### 5.4 Challenge 1 对照实验

【B 填写】列出工作负载、测试命令、各策略原始数据及指标比较表。

【此处应放置截图：选择扩展策略并接入对照负载后执行 make -C code clean 和 make -C code qemu，截取策略名称和计时输出。】

### 5.5 最终集成与评分

【B 填写】记录最终提交号、实际得分、集成问题与复测结果。

【此处应放置截图：执行 make -C code grade，截取 RR、Stride、priority 相关检查及最终总分。】

---

## 六、实验总结与收获

### 对操作系统的理解

**杨茜茹**

我在这次实验中区分了全局进程表和就绪队列。前者记录进程的存在，后者决定谁正在等待 CPU。睡眠进程仍需保留 PCB，但重新就绪之前不能参加选择。框架通过关闭本地中断保护调度操作，多核下不同 CPU 同时操作共享队列还需要额外同步。

**程子涵**

RR 把等待运行的进程按顺序轮转，Stride 把可运行进程的权重转成虚拟进度。两者都由节拍触发重新调度，区别在于候选者的选择规则。实测中 RR 的五个任务工作量接近，Stride 的排序与权重一致。比较 CPU 份额时，还要核对权重从何时生效，以及工作量计数的测量窗口。

【B 补充对照实验结论和本实验未覆盖的 OS 知识点。】

### AI 协作开发的经验

**杨茜茹**

补丁应用成功后仍可能出现语法错误。我通过重新编译定位到末尾换行问题，随后分别核对链接依赖与运行日志。临时类可以验证框架调用路径，正式算法的正确性还要结合实际策略输出判断。

**程子涵**

我先从框架调用顺序和课程测试写出接口约束，再分别用边界测试、QEMU 串口和 GDB 切换记录验证。显式测试接近回绕边界的两个键，可以发现普通无符号比较在常规初值用例中隐藏的问题。评分环境的启动错误也需要保留首条报错，用真实串口和分数确认工具参数修订是否有效。

【B 填写扩展算法与集成调试中的实际经验。】
