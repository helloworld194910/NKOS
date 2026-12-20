# Lab6 进程调度｜小组提示词

## 功能模块一　调度框架与前序迁移

**负责人：** 2412790-杨茜茹

以下四项按本次任务要求和公共基线 723574e 的实现整理，供复现。四段式文本为事后整理稿。

### 1. 迁移全队基础功能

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

### 2. 初始化进程调度字段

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

### 3. 接入时钟节拍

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

### 4. 适配通用调度流程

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

## 功能模块二：Round Robin

**负责人：** 2413921-程子涵

以下按公共基线 `605482f` 和实测实现整理，供复现。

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

**实际修订记录**　首次整机编译在公共基线的 `fence.i` 指令处报缺少 `zifencei`，改用 `-march=rv64gc_zicsr_zifencei` 重新编译。独立测试补上 PCB 依赖的 `code/kern/mm` 头文件路径。评分复现参数见[测试与验证](report.md#五测试与验证)。

## 功能模块三：Stride Scheduling

**负责人：** 2413921-程子涵

以下按同一公共基线与已验证的策略接入方式整理，供复现。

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

**实际修订记录**　评分脚本用 `print-qemu` 读取小写变量 `qemu`。补上变量后，GDB 仍因未识别 RISC-V 目标而在握手时出错，改用显式加载 RISC-V ELF 的 GDB 适配脚本复测。短窗口的累计工作量与固定集合的长程选取次数分别记录，并在临时副本延长用户程序测量窗口复核。[实际命令与输出](report.md#53-stride-运行验证)

## Challenge 1：其他基本调度算法

**负责人：** 【B 填写学号和姓名】

[PROMPT]

【B 填写实际任务、算法思路、操作及输出要求。明确必须修改真实文件。范围包括 FIFO 及实际追加的算法、接入位置和测试负载。】

[RELY]

【B 按当前工程填写已有接口、字段、宏与调用约定。】

[GUARANTEE]

【B 列出全部接口签名、注册与接入点、允许和禁止修改的范围。】

[SPECIFICATION]

【B 按函数填写 Pre-Condition、Post-Condition、Case 1、Case 2 及其他边界、Requirements 和验收方法。】

【B 补实际修订记录。独立的新增任务按上述四段另列。】

## Challenge 2：CFS（选做）

【若实施，由实际负责人补充完整四段式提示词。】
