# 操作系统实验报告

## 实验基本信息

| 项目 | 内容 |
|------|------|
| **实验名称** | Lab6 进程调度 |
| **小组成员** | 2412790-杨茜茹、2413921-程子涵、2411824-于蕾 |
| **完成日期** | 2026-12-21 |

### 小组分工

| 成员 | 负责的练习/模块 |
|------|----------------|
| 2412790-杨茜茹 | Lab2–5 公共依赖迁移、模块一调度框架更新与分析、独立验证 |
| 2413921-程子涵 | 模块二 RR、模块三 Stride 及策略切换验证 |
| 2411824-于蕾 | Challenge 1 的 FIFO、SJF 与定量对照，最终集成、调试与报告汇总 |


---

## 一、实验目的

1. 理解可运行进程如何入队、被选择并获得 CPU，跟踪时钟中断到进程切换的路径。
2. 在相同调度接口下实现 RR 与 Stride，比较时间片与优先级对 CPU 分配的影响。
3. 加入 FIFO 和 SJF，用长短任务对比不同策略的首次响应和周转时间。

---

## 二、实验环境

| 成员 | AI 编程工具 | 底层模型 | 备注 |
|------|------------|---------|------|
| 2412790-杨茜茹 | Codex | GPT-6 | WSL、Make、QEMU virt |
| 2413921-程子涵 | Codex | GPT-6 | WSL Ubuntu、RISC-V GCC 14.2.0、QEMU 4.1.1、GDB 17.1 |
| 2411824-于蕾 | Codex | GPT-6 | WSL Ubuntu、RISC-V GCC 15.1.0、QEMU 4.1.1、RISC-V GDB 16.3.90 |

---

## 三、实验整体逻辑分析

### 3.1 本章节的逻辑主线

Lab5 已经能创建、运行和回收用户进程。Lab6 把“哪些进程可以运行”和“下一次选谁”分别交给框架与调度类。杨茜茹在迁移时先接通进程和内存管理，再初始化调度相关字段，最后沿时钟中断和进程唤醒两条路径检查调度入口。

### 3.2 实现顺序

1. 先恢复进程、地址空间和系统调用，让调度器有实际的用户负载可运行。
2. 通过统一的入队、选取、出队和节拍接口连接进程管理与调度策略。
3. 先用 RR 观察时间片轮转，再切换到 Stride，观察不同权重下的工作量分配。
4. 加入 FIFO、SJF 和带计时的长短任务负载，比较四种策略的调度结果。
5. 以课程评分回归 RR 与 Stride 的接口，再单独启动各策略检查绑定、进程退出和内存回收。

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

#### 提示词

杨茜茹整理的三项复现规格见[调度框架](prompt.md#功能模块一-调度框架)。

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

**4. 启动时如何绑定？** kern_entry 进入 kern_init，经过 pmm_init、pic_init、idt_init 和 vmm_init 后调用 sched_init。它初始化 timer_list。当时公共基线绑定 default_sched_class，整合版按编译宏选择策略，默认绑定 stride_sched_class。然后让 rq 指向静态队列 __rq，设置 max_time_slice 为 MAX_TIME_SLICE（5），调用类的 init 并打印名称。随后 proc_init 创建进程，clock_init 设置时钟，intr_enable 开中断，最后进入 cpu_idle。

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

#### 提示词

程子涵整理的函数级提示词及验收条件见[Round Robin](prompt.md#功能模块二-round-robin)。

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

#### 提示词

程子涵整理的函数级提示词、策略切换与验收条件见[Stride Scheduling](prompt.md#功能模块三-stride-scheduling)。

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

---

### Challenge 1：实现 FIFO 和 SJF 调度算法

**负责人：** 2411824-于蕾

#### 模块功能描述

**需要实现或修改的核心函数**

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

**功能说明**

我先在 `fifo_sched.c` 接好 FIFO 的五个回调。就绪进程从链表尾进入，由 `pick_next()` 取队首候选，框架随后调用 `dequeue()`。出队时我用 `list_del_init()` 复位节点，并同时更新 `rq` 和 `proc_num`，这样主动让出的进程就能重新排到队尾。FIFO 的节拍回调保留原来的 `need_resched`，时钟继续计时，普通进程可以运行到主动让出、阻塞或退出。

SJF 复用 FIFO 的链表维护和节拍处理。每逢调度，我遍历当前就绪队列选估计工作量最小的进程，只在找到严格更短的候选时更新结果，因此同样短的任务仍按到达先后运行。基准子进程采用预设的循环次数作估计，普通进程统一按本组最大工作量处理。这是已知任务规模的实验设置，实际系统需要另行估计 CPU burst。FIFO 取队首为 O(1)，SJF 遍历候选为 O(n)。

我在 `sched_init()` 增加编译期选择。默认仍为 Stride，传 `LAB6_SCHED_RR`、`LAB6_SCHED_FIFO` 或 `LAB6_SCHED_SJF` 可分别启用对应策略。重复定义策略宏会报编译错误。基准测试用独立的 `LAB6_SCHED_BENCH` 开关，原有 `TEST` 用户程序选择仍有优先权。

#### 最终提示词

FIFO 实现、对照负载和 SJF 的完整要求及边界用例见[Challenge 1 成员 B 提示词](prompt.md#challenge-1-成员-b)。

#### 实现迭代过程

##### 第一次迭代

我先用 2,400 万次循环试跑长任务，FIFO 下测到约 100 ms，大于 RR 一个时间片的 50 ms。为了让长任务跨过更多时间片，正式对照将长、短任务固定在 4,800 万和 480 万次。此后的各组都使用同一个循环，组间仅切换调度策略或父进程的创建顺序。

##### 第二次迭代

宿主测试用 `-Werror` 编译时，任务表的索引检查报了 `-Wsign-compare`。我先验证 PID 大于 0，再转为无符号数检查上界。重编后，FIFO 的重复入队、出队再入队和节拍行为，以及 SJF 的估计并列、未知估计和短任务晚到用例均通过。

#### 练习与分析

- **FIFO** 适合到达顺序有明确意义、任务耗时相近的批处理。混合负载中，排在长任务之后的短任务会等它释放 CPU。
- **RR** 适合需要尽快让多个交互任务获得运行机会的场景。较短的量子会减小等待，但也提高了切换频率，同一批任务的最后完成时间未必下降。
- **SJF** 适合能提前估计计算量的作业队列。队列里同时有长短任务时，可以先完成短任务。持续到来的短任务可能拉长长任务的等待时间，估计不准时也会改变选择结果。本实现采用非抢占式语义，长任务开始运行后，到达的短任务要等到下一次调度才能参与选择。

---

## 五、测试与验证

### 5.1 杨茜茹 · 调度框架独立验证

我执行了 `make -B -k -j1 -C code`。公共基线的源文件通过编译，正式链接还需要 default_sched_class。我随后运行 `python3 check_runtime.py`，在临时工程中用每个节拍请求调度的测试类运行 priority。测试类会断言入队进程为普通可运行进程、节点未重复挂接，出队时检查队列归属。

【此处应放置截图：在仓库根目录执行 `cat report/logs/yang-lab6-framework.txt`，展示框架独立验证留存的 `sched class: A_test_only`、`A: tick reached scheduler`、五个子进程返回及 `init check memory pass.`。】

[原始截图](images/yang-lab6-framework-qemu.png)

图　[独立验证日志摘要](logs/yang-lab6-framework.txt)。时钟回调打印 A: tick reached scheduler。父进程收到了 PID 3～7 的五份计算结果，累计工作量依次为 408000、408000、412000、408000、400000。父进程打印的时间均为 2020 ms。随后观察到 all user-mode processes have quit 和 init check memory pass。测试类没有按优先级分配时间，1 1 1 1 1 只描述本次负载结果。

正式策略的启动、运行与回收记录见 5.2 和 5.3。

### 5.2 RR 运行验证

**负责人：** 2413921-程子涵

调度代码版本 `3d13127`。原始截图使用 `/usr/bin` 中的 RISC-V GCC 14.2.0。以下复拍命令使用当前 `PATH` 中的 RISC-V 工具链。测试结束后 QEMU 会进入监视器，`timeout` 会在 15 秒时结束它。截图末尾的 `Terminated` 出现在内存回收检查通过之后。

```sh
lab6_tools=('CC=riscv64-unknown-elf-gcc -march=rv64gc_zicsr_zifencei')
make -C code clean &&
make -C code -j4 "${lab6_tools[@]}" DEFS=-DLAB6_SCHED_RR &&
timeout 15s make -C code "${lab6_tools[@]}" DEFS=-DLAB6_SCHED_RR qemu 2>&1 |
    sed -u -n '/^sched class:/,/^init check memory pass\./p'
```

【此处应放置截图：执行本节 RR 构建与 QEMU 命令，看到 `sched class: RR_scheduler`、`sched result: 1 1 1 1 1` 和 `init check memory pass.`。】

[原始截图](images/cheng-lab6-rr-qemu.png)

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

【此处应放置截图：执行本节 Stride 构建与 QEMU 命令，看到 `sched class: stride_scheduler`、子进程优先级、各进程累计工作量及 `init check memory pass.`。】

[原始截图](images/cheng-lab6-stride-qemu.png)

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

【此处应放置截图：执行本节评分命令，或按 5.5 的 RISC-V GDB 命令复跑，看到 `Total Score: 60/60` 和 RR、Stride 两条 `PASS`。】

[原始截图](images/cheng-lab6-grade.png)

图　程子涵的 WSL 终端截图，记录 `Total Score: 60/60`、`[Test RR Scheduler] PASS` 和 `[Test Stride Scheduler] PASS`。

### 5.4 Challenge 1 对照实验

**负责人：** 2411824-于蕾

我在同一台机器上用 QEMU 4.1.1 的单核 `virt` 和 RISC-V GCC 15.1.0（`-O2`）对比四种策略。每轮冷启动，先后创建三项 CPU 密集任务，长任务 4,800 万次循环，短任务各 480 万次循环。每个策略下的长任务先创建、短任务先创建两组各运行三次，共 24 轮。Stride 组沿用新进程默认权重 1。

我在 `do_fork()` 即将唤醒子进程时取 `ready_tick`，在 `schedule()` 首次切换到该子进程前取 `first_run_tick`，在 `do_exit()` 将其置为僵尸时取 `exit_tick`。首次响应为 `first_run_tick - ready_tick`，周转为 `exit_tick - ready_tick`，按当前内核的口径每 tick 为 10 ms。首次响应采用调度器派发时刻，父进程的回收顺序不参与计算。各子进程由三次独立的 `fork()` 释放，这批记录的 `ready_tick` 恰好都为 0，只能确定它们在同一个节拍内就绪。

从仓库根目录执行以下命令。脚本会分别清理、构建内核并保存每轮原始串口输出。

```sh
for policy in fifo rr sjf stride; do
    sh report/tests/sched-bench.sh "$policy" long-first 3
    sh report/tests/sched-bench.sh "$policy" short-first 3
done
```

【此处应放置截图：执行上面的对照实验命令，截取各策略的 `run job pid work ready first exit first_order dispatches response_ms turnaround_ms` 表头、任务明细，以及 `samples=9` 的汇总行。长任务先创建组可重点截取 FIFO、RR 和 SJF 的结果。】

本次每组的三轮任务时间一致。表中任务按创建顺序编号，各任务单元格为「响应 / 周转」，右侧两列统计该组 9 个任务的「均值 / 最大值」，单位均为 ms。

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

【此处应放置截图：执行 5.5 中的宿主机测试命令，看到 `FIFO order, requeue, ownership and non-preemptive tick: PASS` 和 `SJF shortest job, stable ties, unknown estimates and non-preemptive tick: PASS`。】

### 5.5 最终集成与评分

**负责人：** 2411824-于蕾

以下验证基于 `lab6` 的 `592ca56` 和本次 Challenge 1 工作区源码。关闭基准后，我分别启动了四种策略并运行原版 `priority`。每次启动都打印了相应类名、`all user-mode processes have quit.` 和 `init check memory pass.`。

| 策略 | 启动绑定 | 本次 `sched result` |
|------|---------|-------------------|
| RR | `RR_scheduler` | `1 1 1 1 1` |
| Stride | `stride_scheduler` | `1 2 2 3 3` |
| FIFO | `FIFO_scheduler` | `1 0 0 0 0` |
| SJF | `SJF_scheduler` | `1 0 0 0 0` |

FIFO 和 SJF 下，先运行的子进程持续占用 CPU，后运行的子进程到手时已接近原版程序的全局时间截止点。表中的 0 是将累计工作量比四舍五入后的结果，串口记录中五个子进程均已运行和退出。SJF 在这组原版负载中没有预先登记的迭代数，因而按 FIFO 次序选择。

```sh
for policy in rr stride fifo sjf; do
    sh report/tests/sched-bench.sh "$policy" priority 1
done
```

【此处应放置截图：执行上面的原版 `priority` 回归命令，从其打印的 `log_dir` 打开各自的 `run-1.txt`，运行 `grep -E 'sched class:|sched result:|all user-mode processes have quit|init check memory pass' <日志路径>`，看到四种实际策略名、各自的 `sched result` 及退出和回收通过。】

宿主机测试直接调用策略回调，可用以下命令复现。

```sh
gcc -std=gnu99 -O2 -Wall -Wextra -Werror -D__riscv_xlen=64 \
    -Icode/libs -Icode/kern/debug -Icode/kern/process -Icode/kern/schedule \
    -Icode/kern/trap -Icode/kern/mm report/tests/fifo-sched.c \
    code/kern/schedule/fifo_sched.c code/kern/schedule/sjf_sched.c \
    -o /tmp/lab6-b-sched-tests
/tmp/lab6-b-sched-tests
```

我额外验证了两个策略宏同时定义时会被编译器拒绝。将基准宏与 `TEST=hello` 一同传入后，内核启动的是 `hello`，串口未出现基准记录，回收也通过。

课程评分使用不带策略和基准宏的内核。我的工具链需要在 `-march` 中显式带上 `zifencei`，评分时用本机的 RISC-V GDB 预先加载内核 ELF，再执行原有评分脚本。实际得分为 **60/60**，两个策略测试均通过。

```sh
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

【此处应放置截图：执行上面的 `make grade` 和 `grep` 命令，看到 `Total Score: 60/60`、`[Test RR Scheduler] PASS`、`[Test Stride Scheduler] PASS` 和 `init check memory pass.`。】

24 轮基准、四组普通启动、宿主机测试和评分的原始输出见[成员 B 实验记录](tests/sched-bench-results.txt)。

---

## 六、实验总结与收获

### 对操作系统的理解

**杨茜茹**

我在这次实验中区分了全局进程表和就绪队列。前者记录进程的存在，后者决定谁正在等待 CPU。睡眠进程仍需保留 PCB，但重新就绪之前不能参加选择。框架通过关闭本地中断保护调度操作，多核下不同 CPU 同时操作共享队列还需要额外同步。

**程子涵**

RR 把等待运行的进程按顺序轮转，Stride 把可运行进程的权重转成虚拟进度。两者都由节拍触发重新调度，区别在于候选者的选择规则。实测中 RR 的五个任务工作量接近，Stride 的排序与权重一致。比较 CPU 份额时，还要核对权重从何时生效，以及工作量计数的测量窗口。

**于蕾**

我在对照结果里看到，FIFO、RR 和 SJF 的第一批任务可以同在一个 tick 就绪，但各自的首次响应仍相差很大。指标的含义要跟着调度事件走。例如，某个短任务已经退出，父进程可能仍在等排在前面的长任务，此时拿 `waitpid()` 返回时刻计算周转会把短任务的实际耗时算长。本实验的选择和保护逻辑都运行在单核环境，多核运行队列之间的任务迁移、负载均衡和同步开销还需要另行研究。

### AI 协作开发的经验

**杨茜茹**

补丁应用成功后仍可能出现语法错误。我通过重新编译定位到末尾换行问题，随后分别核对链接依赖与运行日志。临时类可以验证框架调用路径，正式算法的正确性还要结合实际策略输出判断。

**程子涵**

我先从框架调用顺序和课程测试写出接口约束，再分别用边界测试、QEMU 串口和 GDB 切换记录验证。显式测试接近回绕边界的两个键，可以发现普通无符号比较在常规初值用例中隐藏的问题。评分环境的启动错误也需要保留首条报错，用真实串口和分数确认工具参数修订是否有效。

**于蕾**

我把就绪、派发和退出的取样位置写进提示词，用串口里的三列原始时间逐项核对。FIFO 与 SJF 的接口测试可以先在宿主机跑，QEMU 再验证调度类绑定和实际进程行为。评分脚本能一次检查 RR、Stride 两套回调，实际启动的是哪种策略，我仍以启动打印为准。

---
