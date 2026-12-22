# Lab6 进程调度提示词

## 功能模块一 调度框架

**负责人：** 2412790-杨茜茹


### 1. 初始化进程调度字段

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

### 2. 接入时钟节拍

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

### 3. 适配通用调度流程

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

## 功能模块二 Round Robin

**负责人：** 2413921-程子涵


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

## 功能模块三 Stride Scheduling

**负责人：** 2413921-程子涵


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

## Challenge 1 

**负责人：** 2411824-于蕾

### 任务一 · 实现 FIFO 并接入调度框架

[PROMPT]

**任务**　在 `code/kern/schedule/fifo_sched.c` 实现单核非抢占式 FIFO（FCFS），注册 `fifo_sched_class`。新就绪进程排到队尾，调度器从队首选择。运行中的进程可持续占用 CPU，直到主动让出、阻塞或退出。新任务就绪和时钟节拍均不会自动抢占普通运行进程。主动 `yield()` 后仍可运行的进程由框架重新排到队尾。

**操作要求**　你必须在项目中修改实际文件。新建 `fifo_sched.c`，在 `code/kern/schedule/default_sched.h` 声明调度类，在 `code/kern/schedule/sched.c` 的 `sched_init()` 接入编译期选择。允许新增 `report/tests/fifo-sched.c` 进行宿主机测试。保留现有 Lab6 标记、RR 和 Stride 实现、通用调度流程、课程测试及评分脚本。

**输出要求**　列出修改文件、五个回调的职责、三种策略的构建命令和宿主机测试结果。用 QEMU 启动打印核对实际绑定，记录本次实测和失败时的首条错误。

[RELY]

- `code/kern/schedule/sched.h` 定义 `struct sched_class`，成员为 `name`、`init`、`enqueue`、`dequeue`、`pick_next`、`proc_tick`。`struct run_queue` 包含 `run_list`、`proc_num`、`max_time_slice` 和 Stride 使用的 `lab6_run_pool`，其中 `MAX_TIME_SLICE` 为 5。
- `code/kern/process/proc.h` 提供 `proc->rq`、`run_link`、`time_slice`、`need_resched` 和 `le2proc(le, member)`。现有 `alloc_proc()` 将 `rq` 置空并初始化 `run_link`。`code/libs/list.h` 提供 `list_init()`、`list_empty()`、`list_next()`、`list_add_before()`、`list_del_init()`。
- `wakeup_proc()` 在本地中断保护下把新就绪的非当前进程交给调度类。现有 `schedule()` 清除当前调度请求，重新入队仍可运行的当前进程，调用 `pick_next()`，随后单独 `dequeue()` 并按需 `proc_run()`。框架负责排除 `idleproc`，空队列回退到 `idleproc`，idle 的时钟节拍由通用封装设置 `need_resched`。本工程以本地关中断保护单核运行队列，`run_queue` 没有锁字段。
- 定时器更新 `ticks` 后调用 `sched_class_proc_tick(current)`。用户态陷入返回前检查 `need_resched`。`do_yield()` 设置该标志，等待和退出路径会显式进入 `schedule()`。
- `sched_init()` 当前默认绑定 `stride_sched_class`，定义 `LAB6_SCHED_RR` 时选 `default_sched_class`。Makefile 自动收集 `code/kern/schedule/` 的 C 源文件，`DEFS` 会传入 C 编译参数。

[GUARANTEE]

```c
static void fifo_init(struct run_queue *rq);
static void fifo_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void fifo_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *fifo_pick_next(struct run_queue *rq);
static void fifo_proc_tick(struct run_queue *rq, struct proc_struct *proc);

/* fifo_sched.c 定义此对象，default_sched.h 增加对应声明。 */
extern struct sched_class fifo_sched_class; /* .name = "FIFO_scheduler" */

/* sched.c 保留这一签名，只扩展其中的编译期策略选择。 */
void sched_init(void);
```

允许在 FIFO 源文件添加必要的静态辅助函数。现有队列结构与 PCB 字段保持原样，FIFO 只使用就绪链表、队列归属和进程计数。禁止修改 `schedule()`、`wakeup_proc()`、PCB、Trap、系统调用、原有调度类和评分源码。测试源文件独立于内核构建。

[SPECIFICATION]

#### `fifo_init()`

- **Pre-Condition**　传入尚未有成员的运行队列。
- **Post-Condition**　`run_list` 是初始化好的空循环链表，`proc_num == 0`。
- **Case 1**　零初始化的队列可直接使用，初始化后 `pick_next()` 返回 `NULL`。
- **Case 2**　框架已经设置 `max_time_slice` 时保留其值。FIFO 的选择和节拍回调均不依赖此字段。
- **Requirements**　使用运行队列自带的链表头，避免全局链表和额外动态分配。

#### `fifo_enqueue()`

- **Pre-Condition**　框架在队列临界区传入普通可运行进程，PCB 的链表节点已初始化。
- **Post-Condition**　成功时将节点追加到队尾，将 `proc->rq` 设为当前队列，`proc_num` 增加一次。
- **Case 1**　空队列插入 A 后 A 成为队首。依次插入 B、C 后，顺序为 A、B、C。
- **Case 2**　进程已在当前队列时，重复调用不改变位置和计数。已有其他队列归属，或归属为空但节点仍挂接时，断言失败。
- **Case 3**　进程主动让出 CPU，并经框架重新入队时，排在已有等待进程之后。
- **Requirements**　使用 `list_add_before(&rq->run_list, &proc->run_link)`。入队只维护归属、链表及计数，不配置时间片或直接切换进程。

#### `fifo_dequeue()`

- **Pre-Condition**　进程属于此队列、节点已挂接且队列计数为正。
- **Post-Condition**　节点摘除并重新初始化，`proc->rq == NULL`，计数减一，其余节点顺序保持。
- **Case 1**　摘除队首 A 后 B 成为队首，A 可以再次入队。
- **Case 2**　摘除最后一个节点后恢复空队列。对未入队节点重复摘除或传入错误队列时断言失败。
- **Requirements**　使用 `list_del_init()`，防止计数下溢和残留挂接。

#### `fifo_pick_next()`

- **Pre-Condition**　队列已经初始化，链表与计数一致。
- **Post-Condition**　返回候选进程指针，队列和 PCB 状态保持。
- **Case 1**　非空时，用 `le2proc(list_next(&rq->run_list), run_link)` 返回队首。同一队列连续选择两次应返回同一个进程。
- **Case 2**　队列为空时返回 `NULL`，由框架选择 idle。
- **Requirements**　常数时间选择，不在此函数摘除节点或递增进程运行次数。

#### `fifo_proc_tick()`

- **Pre-Condition**　通用封装传入正在运行的普通进程。idle 已在封装中处理。
- **Post-Condition**　`time_slice`、`need_resched` 及运行队列保持原值。
- **Case 1**　即使有其他就绪进程并经过多个节拍，也不因 FIFO 的时钟回调发起抢占。
- **Case 2**　已有 `need_resched == 1` 时保留请求，主动让出等路径继续生效。
- **Requirements**　回调不减时间片、不打印、不操作队列、不直接调用 `schedule()`。

#### 调度类注册与 `sched_init()`

- **Pre-Condition**　三种调度类均可参与编译。
- **Post-Condition**　启动时恰好绑定一个类并调用其 `init()`，通过现有 `sched class: ...` 打印实际类名。
- **Case 1**　`DEFS=-DLAB6_SCHED_FIFO` 时打印 `FIFO_scheduler`。
- **Case 2**　`DEFS=-DLAB6_SCHED_RR` 时打印 `RR_scheduler`。不传策略宏时打印 `stride_scheduler`。
- **Case 3**　同时定义 FIFO 和 RR 时，给出明确的编译错误。
- **Requirements**　保留 `sched_init()` 原有队列初始化、时间片初值和启动输出，只改绑定分支。切换编译宏后执行 `make -C code clean` 再构建。

#### FIFO 验收

- **Case 1**　宿主机测试通过 `fifo_sched_class` 调用五个接口。覆盖空队列、三进程顺序、重复入队、出队后重新入队及原有重调度请求保留。
- **Case 2**　QEMU 下 FIFO 能运行原版 `priority` 并完成退出和回收。退出与回收成功只用于验证兼容性，轮转和首次响应差异由任务二验证。

### 任务二 · 实现长短任务负载、计时与回归验证

[PROMPT]

**任务**　实现可在同一内核框架下切换 FIFO、RR 和 Stride 的实验负载。用同一组固定计算量的长短任务，比较每个进程的首次响应时间和周转时间。以 FIFO 对 RR 为主对照，Stride 可在同一负载下补测。用内核的首次就绪、首次选中并切换、转为僵尸三个时刻计时，避免父进程等待和回收顺序影响指标。

**操作要求**　你必须在项目中修改实际文件。新建 `code/user/schedbench.c`、`code/libs/sched_bench_workload.h`、`code/kern/schedule/sched_bench.c` 和 `code/kern/schedule/sched_bench.h`。在 `code/kern/process/proc.c` 的 `user_main()`、`do_fork()`、`do_exit()`、`init_main()` 中加入受 `LAB6_SCHED_BENCH` 控制的启动分支及采样调用，在 `code/kern/schedule/sched.c` 的 `schedule()` 添加首次派发采样。允许新增 `report/tests/sched-bench.sh` 批量运行实验并处理串口输出。

**输出要求**　给出构建与运行命令、实际策略名、负载顺序及任务迭代数、原始串口记录和每任务数据表，计算同口径的组平均值与最大值。比较长任务先到和短任务先到两组，用真实结果判断队首长任务的影响、RR 是否改善首次响应以及周转时间如何变化。用原版 `make grade` 校验集成，分别启动 RR、Stride 和 FIFO 验证。记录实际提交或测试时的基线提交与源码改动状态。

[RELY]

- `user_main(void *arg)` 位于 `code/kern/process/proc.c` 末部。现有 `#ifdef TEST` 分支使用 `KERNEL_EXECVE2(TEST, TESTSTART, TESTSIZE)`，默认使用 `KERNEL_EXECVE(priority)`。Makefile 自动收集 `code/user/` 顶层的 C 文件，将对应用户 ELF 作为二进制嵌入内核。新增基准可通过同一个 `KERNEL_EXECVE()` 宏载入。
- `do_fork()` 成功时在关中断临界区内设置 PID、调用 `hash_proc()`、`set_links()`，随后调用 `wakeup_proc(proc)`。原评分注入还依赖 `sched.c` 中的 `#include <default_sched.h>` 和可识别的 `sched_init()` 函数定义。子进程的 `parent` 已在 `do_fork()` 设置。内核在进程仍就绪时仍可能执行重新入队，因此只从首次唤醒采集到达。
- `schedule()` 已在本地中断保护下选取 `next` 并执行 `dequeue()`，随后在 `next != current` 时调用 `proc_run(next)`。`do_exit()` 在关中断后设置 `exit_code`、将 `state` 设为 `PROC_ZOMBIE`，然后唤醒等待中的父进程。现有 `init_main()` 等待所有用户进程及孤儿回收，并输出内存检查结果。
- `code/kern/driver/clock.h` 声明 `extern volatile size_t ticks`。`code/kern/syscall/syscall.c` 的 `sys_gettime()` 按 `ticks * 10` 返回毫秒。基准用同一 tick 时钟，分辨率为一 tick，按现有口径换算为 10 ms。
- `code/user/libs/ulib.h` 的接口为 `int fork(void)`、`int waitpid(int pid, int *store)`、`void __noreturn exit(int error_code)`、`int kill(int pid)`、`int getpid(void)` 和 `unsigned int gettime_msec(void)`。子进程从 `fork()` 得到 0，父进程得到正 PID，失败返回负值。用户态没有为本任务量身定制的调度系统调用。
- `make -C code grade` 在临时副本调用 `code/tools/inject.py` 注入 RR 与 Stride 测试，然后运行原评分脚本。原评分注入还依赖 `sched.c` 中的 `#include <default_sched.h>` 和可识别的 `sched_init()` 函数定义。评分与 QEMU 日常启动为两类验收，注入的两条 PASS 不表明本次实际绑定了哪个策略。

[GUARANTEE]

```c
/* 新增的基准内部接口。struct proc_struct 可在头文件中前置声明。 */
void sched_bench_begin(int parent_pid);
void sched_bench_on_ready(const struct proc_struct *proc);
void sched_bench_on_dispatch(const struct proc_struct *proc);
void sched_bench_on_exit(const struct proc_struct *proc);
void sched_bench_report(void);

/* 共享头文件中的静态内联函数，job 从 0 编号。 */
static inline uint32_t sched_bench_work(size_t job);

/* 新增的用户程序入口。 */
int main(void);

/* 以下为现有入口，只添加对应的基准分支或采样调用。 */
static int user_main(void *arg);
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf);
int do_exit(int error_code);
static int init_main(void *arg);
void schedule(void);
```

- 共享负载头定义任务数及固定工作量，为用户态和可选的 SJF 共用。默认负载为长、短、短，定义 `LAB6_BENCH_SHORT_FIRST` 后为短、短、长。两组任务拥有相同的总迭代数。源码中的长短迭代数可先在同一环境试测一次，使长任务明显超过 RR 的五个节拍，然后固定参数完成全部策略测量。
- 只允许在上述入口添加基准分支、采样引用及调用。保持 `do_fork()` 的错误回滚、`do_exit()` 的清理和唤醒、`schedule()` 的入队出队顺序及 `init_main()` 的内存守恒检查。保持现有 PCB、系统调用 ABI、RR、Stride、`priority.c`、评分脚本与评分条件。基准关闭时不进入采样逻辑。基准启用时仍保持 `TEST` 分支优先，使用其他 `TEST` 程序时不启动这套采样。

[SPECIFICATION]

#### 基准启动与用户负载

- **Pre-Condition**　任务一通过基本验收，工具链可以构建原版内核。
- **Post-Condition**　仅当启用 `LAB6_SCHED_BENCH` 且未走 `TEST` 分支时，`user_main()` 用当前 PID 初始化基准并调用 `KERNEL_EXECVE(schedbench)`。在其他配置中仍按原有入口加载用户程序。
- **Case 1**　父进程依次创建三名子进程。每名子进程只运行预定次数的同一计算循环，使用无符号运算和可观察结果防止循环被优化消除。任务循环没有输出、主动 `yield()`、墙钟截止条件或周期性系统调用，计算完成后以 `exit(0)` 退出。
- **Case 2**　父进程完成创建后逐一 `waitpid()`，检查返回值与退出状态。全部成功后打印每个任务的编号、PID、迭代数及一条成功标记。创建失败或异常退出时，清理已经创建且尚未回收的子进程，报告失败并退出，本轮数据作废。
- **Requirements**　各策略在相同 QEMU 单核配置、工具链和编译选项下执行同一组任务。只在对应的对照组之间改变任务到达次序。父进程的一次 `fork()` 是一次实际释放，不能假设三名子进程同一时刻就绪。

#### `sched_bench_begin()` 与 `sched_bench_on_ready()`

- **Pre-Condition**　基准父进程在加载程序前注册自身。之后只处理本轮注册父进程的直接子进程，采样与现有就绪路径处在同一关中断临界区。
- **Post-Condition**　每名成功创建的子进程只有一个记录，按成功创建顺序保存任务编号、PID 与 `ready_tick`。
- **Case 1**　在 `do_fork()` 的成功路径上，PID 分配完后、紧邻 `wakeup_proc(proc)` 之前保存 `ticks`。同一临界区内完成就绪入队。记录在入队前可见，以供可选 SJF 查表。
- **Case 2**　分配或地址空间复制失败的子进程、idle、init、负载父进程以及非本轮直接子进程均不写入任务记录。再次唤醒或重新入队保持原到达时刻。
- **Requirements**　使用与任务数对应的静态记录数组，保存值而非 PCB 指针。用独立状态位表示已记录，允许 `ready_tick == 0`。记录超出容量或缺失时报告本轮无效，不覆盖已有数据。

#### `sched_bench_on_dispatch()` 与 `sched_bench_on_exit()`

- **Pre-Condition**　目标子进程已有就绪记录。两个调用点都处在原有本地关中断临界区。
- **Post-Condition**　每个受测进程最多写入一次 `first_run_tick`、一次 `exit_tick` 和真实退出状态。
- **Case 1**　`schedule()` 已选中并摘除受测进程，且 `next != current` 时，在 `proc_run(next)` 之前采集首次派发。RR 后续多次切换不覆盖首次记录。
- **Case 2**　在 `do_exit()` 写完 `exit_code` 并将进程置为 `PROC_ZOMBIE` 后保存退出时刻，随后原有唤醒、托管和调度路径继续执行。
- **Case 3**　忽略未登记的 PID。同一 tick 内到达和获选可得到 0 tick 的首次响应时间，这是时钟分辨率内的有效结果。
- **Requirements**　热路径只做有界查表和赋值，禁止抽样打印、内存分配、阻塞、改变队列或调度请求。首次派发口径包含切换及返回用户态之前的边界，须在结果里注明。

#### `sched_bench_report()`、聚合与回归

- **Pre-Condition**　启用基准的 `init_main()` 已回收所有用户进程。每轮运行使用一次全新启动。
- **Post-Condition**　集中输出编号、PID、三个原始 tick 和退出状态。按 PID 与父进程输出核对任务编号和迭代数。首次响应为 `first_run_tick - ready_tick`，周转为 `exit_tick - ready_tick`。保留 tick 原值并按 `× 10` 标注毫秒。
- **Case 1**　FIFO 和 RR 各运行两组顺序。每组至少重复三次，保留每次明细和组均值、最大值。用实际时间戳确认短任务到达时长任务是否仍在运行，并据此解释非抢占等待或 RR 抢占。存在到达重叠差异时单独说明，禁止把结果写成同批同时到达。
- **Case 2**　检查任务数、PID 映射、退出状态及 `ready_tick <= first_run_tick <= exit_tick`。失败、缺字段或未完成的轮次保留诊断输出，不计入统计。不同策略的 PID 可不同，按组内任务编号和工作量比较。
- **Case 3**　以默认、`LAB6_SCHED_RR`、`LAB6_SCHED_FIFO` 分别干净构建并运行原版 `priority`。核对实际策略名、用户进程退出及 `init check memory pass.`。评分使用关闭基准、无策略覆盖的配置，核对 `[Test RR Scheduler] PASS`、`[Test Stride Scheduler] PASS`、原版 `priority` 及实际分数。
- **Requirements**　基准命令通过 `DEFS` 一次传入全部宏，例如 `DEFS="-DLAB6_SCHED_BENCH -DLAB6_SCHED_FIFO"`，切换组合先清理旧产物。评分时根据实际工具链处理 `fence.i` 的 ISA 选项及 QEMU/GDB 兼容问题，沿用仓库已有的 `report/tests/cheng-grade-gdb.sh` 或等价环境参数。保留未经改写的串口输出。QEMU 进入监视器后可结束进程。以基准明细、用户进程退出和内存回收标记判断运行是否完成。

### 任务三 · 追加非抢占式 SJF

[PROMPT]

**任务**　任务一和任务二通过验收后，在 `code/kern/schedule/sjf_sched.c` 实现独立的非抢占式 SJF，注册 `sjf_sched_class`。在每次调度时，从当前已就绪的候选中选预计 CPU 工作量最短者。预计量相同时按当次入队先后选择。更短任务到达时等待当前进程主动让出、阻塞或退出。用基准事先确定的迭代数作为估计值，并在结果中说明该值来自实验任务配置。

**操作要求**　你必须在项目中修改实际文件。新增 `sjf_sched.c`，在 `code/kern/schedule/default_sched.h`、`sched.c` 的选择分支和 `sched_bench.c/.h` 中分别补齐声明、绑定和估计值查询。估计值必须在首轮入队前可查询。允许扩展任务二的运行脚本，以及新增 `report/tests/sjf-sched.c`。

**输出要求**　给出估计来源、复杂度、退化策略和 QEMU 证据，把 SJF 加入同一对照表。用任务实际到达和派发的记录说明条件，在长任务已经开始运行的场景验证非抢占语义。

[RELY]

- 复用 `sched_class`、`run_list`、`run_link` 和任务一规定的队列归属约定。`schedule()` 先选取再出队，SJF 回调只返回候选。
- 任务二的就绪采样在 `do_fork()` 唤醒前登记 PID 和任务编号。`sched_bench_work(job)` 在用户侧定义实际循环工作量，内核侧读取同一项作先验估计。原版用户程序和基准父进程没有这类估计值。

[GUARANTEE]

```c
static void sjf_init(struct run_queue *rq);
static void sjf_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void sjf_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *sjf_pick_next(struct run_queue *rq);
static void sjf_proc_tick(struct run_queue *rq, struct proc_struct *proc);

extern struct sched_class sjf_sched_class; /* .name = "SJF_scheduler" */
uint32_t sched_bench_estimate(const struct proc_struct *proc);
```

允许实现 SJF 的静态队列辅助逻辑，并在基准查不到任务时返回 0 表示未知。保持已有调度策略、PCB、系统调用、评分源码及框架的通用调度流程。禁止用任务实际退出耗时或推测未来任务做调度决策。

[SPECIFICATION]

#### `sched_bench_estimate()`

- **Pre-Condition**　基准记录已在目标进程首次唤醒前建立，或当前在普通启动模式中运行。
- **Post-Condition**　已登记任务得到固定的正迭代数。无记录或未启用基准时返回 0。
- **Case 1**　长、短任务用同一份负载配置读取估计值，后续重入队也保持同一估计口径。
- **Case 2**　普通进程未知估计。SJF 将未知值按当前负载配置的最长工作量处理，全部未知时按入队顺序选择。
- **Requirements**　查询不采集新时间、不修改记录，基准关闭时普通 SJF 启动仍可编译和运行。

#### `sjf_init()`、`sjf_enqueue()`、`sjf_dequeue()`

- **Pre-Condition**　运行队列与 PCB 满足任务一的初始化和临界区约定。
- **Post-Condition**　保持空队列初始化、队尾插入、节点复位、队列归属和计数的同一约定。
- **Case 1**　依次入队估计 30、10、10 的 A、B、C，链表仍按 A、B、C 存放。删除 B 后只移除 B，A 与 C 的先后不变。
- **Case 2**　重复入队、跨队列归属、错误摘除按 FIFO 约定处理。
- **Requirements**　入队与摘除只维护队列状态，选择逻辑集中在 `sjf_pick_next()`。

#### `sjf_pick_next()`、`sjf_proc_tick()` 与注册

- **Pre-Condition**　候选队列已经初始化，只含此刻可运行的进程。
- **Post-Condition**　扫描一次队列，返回最小有效估计的首个候选。队列成员和顺序保持。
- **Case 1**　A、B、C 的有效估计为 30、10、10 时先选 B。B 出队后选 C。空队列返回 `NULL`。
- **Case 2**　当前长任务运行时，更短任务入队及后续时钟节拍不会抢占。显式让出、等待或退出后，按重新调度时的候选集选择。
- **Case 3**　`DEFS=-DLAB6_SCHED_SJF` 单独使用时打印 `SJF_scheduler`。若与 FIFO 或 RR 策略宏同时定义，则编译报错。已有策略构建入口继续有效。
- **Requirements**　选择为 O(n)，并列时只在找到严格更短的候选时更新结果。节拍回调保留现有重调度请求。用白盒测试覆盖估计并列、未知值和空队列，用任务二的长短负载对照实际次序和指标。
