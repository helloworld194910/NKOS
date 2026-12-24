# Lab7 同步互斥提示词

**2413921　程子涵**

这里按 Lab7 的实际文件和接口整理最终提示词。先让 AI 核对源码中的字段和调用关系，再给出单项修改范围、函数返回时必须成立的条件，以及用什么现象验收。两处课程填空使用学号 `2413921`。下文路径均相对于 `lab7/`。

---

## 任务一　回填 Lab2 至 Lab6 的运行依赖

[PROMPT]

先确认本地已有 NKOS 的 `lab1` 至 `lab6` 和相关个人分支，集成基线取 `lab6` 的 `d30d241`。以课程 Lab7 底稿为准，把 `code/kern/mm/`、`code/kern/process/`、`code/kern/trap/`、`code/kern/schedule/` 和用户态 syscall 包装器中缺失的前序实现接回来。先对比相关函数再移植，尤其查清 Lab7 改过的内存互斥和定时器入口。完成后用默认负载和 `sleepkill` 跑完整的启动与回收路径。

本任务只处理前序依赖和必要的接线。条件变量、哲学家管程和两个 Challenge 留到相应任务。课程评分脚本及测试用例原样使用。列出实际迁移函数、适配过的接口和执行到的验收步骤。

[RELY]

1. `proc.c`、`syscall.c` 及用户态 syscall 包装器沿用 RV64 的寄存器约定。用户 syscall 使用 `a0` 放调用号和返回值，`a1` 至 `a5` 放参数。Lab7 已有 `SYS_sleep` 及 `do_sleep(unsigned int time)`。
2. `vmm.h` 的 `mm_struct` 用 `mm_sem` 保护，`lock_mm()` 和 `unlock_mm()` 已接入信号量。`mm_create()` 要按 Lab7 的布局初始化信号量。
3. `sched.c` 已提供 `add_timer()`、`del_timer()`、`run_timer_list()`。`run_timer_list()` 最后会调用一次 `sched_class_proc_tick(current)`。
4. `WT_TIMER` 带 `WT_INTERRUPTED`，`do_kill()` 可唤醒该类等待。`WT_KSEM` 供内核信号量使用。复用原有 `wakeup_proc()`、`schedule()` 和 `proc_run()`。

[GUARANTEE]

保留 Lab7 的等待原因和地址空间互斥约定。一个时钟中断只重新设置一次下次事件、递增一次 `ticks`、推进一次定时器和调度节拍。保持 RV64 用户地址的完整宽度。RR 作为默认策略，Stride 通过 `LAB7_SCHED_STRIDE` 选择。

[SPECIFICATION]

- **Pre-Condition**　Lab6 基线和 Lab7 原有框架可读，RV64 工具链和 QEMU 可用。
- **Post-Condition**　正常内核能创建线程、装载用户程序、回收子进程，并通过 `init check memory pass.`。
- **Case 1**　定时器自然到期。`do_sleep()` 将线程置为 `PROC_SLEEPING/WT_TIMER`。到期后 `run_timer_list()` 唤醒线程，进程获得 CPU 后从 `schedule()` 返回。
- **Case 2**　定时器到期前进程被杀。`sleepkill` 的父进程可唤醒处于可中断等待的子进程，子进程恢复时清理自己的定时器，父子生命周期正常收尾。
- **Case 3**　两种汇编器对 `-march` 写法的接受范围不同。若出现 `cannot find default versions`，先检查当前 Shell 下 GCC 和它实际调用的 assembler。用包含 CSR 指令和 `fence.i` 的短汇编探测显式扩展写法，并验证旧工具链的 `rv64gc` 路径。
- **Requirements**　`do_sleep()`、`run_timer_list()` 和 `SYS_sleep` 必须留在原有调用链上。复测默认 `sleep`、`make build-sleepkill` 后的 QEMU 启动，以及课程 `make grade`。

---

<a name="lab7-condvar"></a>

## 任务二　条件变量等待与通知

[PROMPT]

在 `code/kern/sync/monitor.c` 的 `lab7 function1` 处实现 `void cond_wait(condvar_t *cv)` 和 `void cond_signal(condvar_t *cv)`。只改这两个函数及相关注释，完成后在该处填学号 `2413921`。沿用 Lab7 已有的 Hoare 管程交接协议。重点检查这样的过程：A 被 B 通知后马上等待第二个条件，B 必须先恢复，接着才能通知 A 的第二个条件。

验收时说明每一步是由谁持有管程、谁睡在哪个信号量上。课程的两个条件变量和多等待者测试要用原样运行。

[RELY]

`monitor.h` 中与本任务有关的完整字段如下。

```c
typedef struct condvar {
    semaphore_t sem;
    int count;
    monitor_t *owner;
} condvar_t;

struct monitor {
    semaphore_t mutex;
    semaphore_t next;
    int next_count;
    condvar_t *cv;
};
```

1. `monitor_init()` 将 `mutex` 初始化为 1，`next` 和每项 `cv.sem` 初始化为 0，并设置 `cv.owner`。`count` 登记等待者，`next_count` 登记已让出执行权的通知者。
2. `sem.c` 的 `up()` 在有等待者时把许可直接授予队首，队列为空时把许可暂存在 `value` 中。`down()` 获取许可，资源不足时通过 `schedule()` 阻塞。
3. 管程例程的正常入口获取 `mutex`。退出或再次等待时，有挂起通知者就归还给 `next`，其余情况释放 `mutex`。本任务复用已有字段，不扩展 `sem.c` 或 `wait.c`。

[GUARANTEE]

两个函数的调用者在进入时已持有对应管程的执行权。一次有效通知只交接给一名等待者。等待者恢复后直接在管程内继续执行，通知者在重新取得执行权前暂停。空通知结束时所有计数及信号量状态与调用前相同。

[SPECIFICATION]

**`cond_wait()`**

- **Pre-Condition**　`cv->owner` 已经初始化，调用者持有该管程，且当前条件需要等待。
- **Post-Condition**　收到针对该次等待的许可后返回，调用者重新持有管程，本次等待从 `cv->count` 中扣除。
- **Case 1**　`owner->next_count > 0`。先登记 `cv->count`，将管程交回 `owner->next`，再等待 `cv->sem`。这条分支必须支持被唤醒后立即等待同一管程中的另一项条件。
- **Case 2**　`owner->next_count == 0`。先登记，再释放 `owner->mutex`，随后等待 `cv->sem`。
- **Requirements**　先登记再交还执行权。`down(&cv->sem)` 返回以后才撤销登记。返回路径直接接续管程内部代码，无需再次获取 `mutex`。

**`cond_signal()`**

- **Pre-Condition**　调用者持有 `cv` 所属管程。
- **Post-Condition**　函数返回时通知者持有管程。有效通知完成后只消耗一项等待登记。
- **Case 1**　`cv->count == 0`，直接返回。无历史许可写入 `cv->sem`。
- **Case 2**　至少有一名等待者。先登记 `owner->next_count`，再 `up(&cv->sem)`，然后 `down(&owner->next)`。重新获得执行权以后撤销通知者登记。
- **Requirements**　多等待者场景下，两次通知分别使已完成等待的计数从 0 到 1、再到 2。每次通知返回时只剩未收到通知的等待者。复核等待者恢复当下的 `mutex.value == 0` 和 `next_count == 1`。

---

<a name="lab7-philosophers"></a>

## 任务三　管程版哲学家就餐

[PROMPT]

在 `code/kern/sync/check_sync.c` 的 `lab7 function2` 处实现以下三个静态函数。只完善管程版入口、共享状态变更和退出协议。保留两组哲学家线程的创建、睡眠、回收和课程测试使用的调用入口。在实现位置填学号 `2413921`。

```c
static void phi_test_condvar(int32_t i);
static void phi_take_forks_condvar(int32_t i);
static void phi_put_forks_condvar(int32_t i);
```

请根据 0 号与左右邻居的关系分别核对等待和唤醒。重点检查 0 号离开后，4 号和 1 号都满足条件时能否在一次放叉中各得到一次进餐机会。

[RELY]

`N == 5`，`LEFT` 等于 `(i - 1 + N) % N`，`RIGHT` 等于 `(i + 1) % N`。`state_condvar[i]` 保存 `THINKING`、`HUNGRY` 或 `EATING`，`mtp->cv[i]` 是 i 的专属条件变量。

`cond_signal()` 可能在原调用点交出管程。`phi_test_condvar()` 已有调用者为它提供管程保护，拿叉和放叉函数负责各自的入口和出口。

[GUARANTEE]

共享状态只能在持有管程执行权时修改。只有两侧都未进餐的饥饿者可以取得两把叉子。拿叉失败者阻塞在自己的条件变量。退出管程按 `next_count` 选择归还给通知者或开放普通入口。

[SPECIFICATION]

| 函数 | Pre-Condition | Post-Condition |
|------|---------------|----------------|
| `phi_test_condvar(i)` | `0 <= i < N`，调用者持有管程 | 满足条件时先把 i 置为 `EATING`，再通知 `cv[i]`。否则状态保持原值。 |
| `phi_take_forks_condvar(i)` | i 处于 `THINKING`，调用者从管程外调用 | i 取得两把叉子，返回时自身为 `EATING`，已交还管程。 |
| `phi_put_forks_condvar(i)` | i 处于 `EATING`，调用者从管程外调用 | i 恢复为 `THINKING`，左右两侧都已重新检查，已交还管程。 |

- **Case 1**　目标为 `THINKING` 或任一邻居在吃。`phi_test_condvar()` 不提升它的状态。饥饿且两侧空闲时允许立即拿叉。
- **Case 2**　分别让 4 号和 1 号阻塞 0 号。各自释放后，0 号从 `HUNGRY` 变为 `EATING`，其等待调用完成。
- **Case 3**　0 号放叉前左右两侧都在等待，其他人未进餐。先更新 0 号再逐一检查左右两侧。每一次通知前先完成对应的状态变更。
- **Requirements**　在 `while` 条件检查中调用阻塞式 `cond_wait()`。不要在管程内执行模拟思考或进餐的 `do_sleep()`。压力验证查看相邻状态，串口验证五名线程每人完成四轮并退出。

---

<a name="lab7-semaphore"></a>

## 任务四　梳理信号量与等待队列

[PROMPT]

按 `code/kern/sync/sem.c`、`wait.c`、`wait.h` 和 `code/kern/schedule/sched.c` 写实验报告的理解题。设 A 在 `down()` 时无可用许可，B 随后 `up()`。逐步记录 `sem->value`、A 的队列位置、`wait_state`、`wakeup_flags` 和 CPU 此时由谁执行。仅写分析，代码保持原样。

[RELY]

```c
void sem_init(semaphore_t *sem, int value);
void up(semaphore_t *sem);
void down(semaphore_t *sem);
bool try_down(semaphore_t *sem);

void wait_queue_init(wait_queue_t *queue);
void wait_current_set(wait_queue_t *queue, wait_t *wait, uint32_t wait_state);
void wakeup_wait(wait_queue_t *queue, wait_t *wait, uint32_t wakeup_flags, bool del);
void wakeup_first(wait_queue_t *queue, uint32_t wakeup_flags, bool del);
```

`__up()` 自己读取队首并调用 `wakeup_wait()`。`wakeup_first()` 提供取队首再唤醒的通用封装。`wakeup_proc()` 负责改状态和入队，`schedule()` 选择下一个运行者。

[GUARANTEE]

以实际调用链解释初始化、普通申请、非阻塞申请、释放和唤醒。把「获得许可」「变为可运行」「切回 CPU」三个事件落到各自的函数。等待线程的数量由链表表示。

[SPECIFICATION]

- **Pre-Condition**　A 在调用 `down(&sem)` 时遇到 `value == 0`。需要解释 B 释放时 A 位于队首的路径。
- **Post-Condition**　给出从 A 入队到 `down()` 返回的完整时序，说明为什么释放方有等待者时不增加空闲许可。
- **Case 1**　A 入队前后在关中断区间设置挂起状态，`schedule()` 不把处于睡眠态的 A 重新加入就绪队列。
- **Case 2**　B 找到 A 的等待项、标记 `WT_KSEM`、摘除节点、让 A 就绪。A 恢复后检查唤醒原因。若等待队列为空，B 将 `value` 加一。
- **Case 3**　`try_down()` 遇到零许可立即返回，给出其返回值和队列状态。
- **Requirements**　用真实签名写上表。说明为什么 `wait_current_del()` 在被再次调度后仍调用，并解释它如何判断节点尚未摘除。

---

<a name="lab7-probe"></a>

## 任务五　Challenge 1 同步探测

[PROMPT]

增加一个单 hart 内核使用的监控二值锁和一个独立的临界区探针。锁保存在 `sync_probe.c/.h`，测试放在 `check_sync_extra.c`。给 PCB 添加当前监控请求指针并初始化，通过 `init_main()` 接入自检。探测命中时打印锁名或临界区名、相关 PID，再进入已有 `kmonitor()`。在不改普通信号量语义的前提下，让正常竞争继续跑完。

[RELY]

`down()` 可阻塞并调度，`up()` 有等待者时直接授予队首。可通过 `wait_queue_first(&lock->gate.wait_queue)` 取得 `wait_t`，其 `proc` 为将收到许可的线程。`local_intr_save/restore` 用于保护单 hart 上的所有者和等待边。`kmonitor(NULL)` 已有 `help` 命令。

[GUARANTEE]

每把监控锁记录一个所有者，每个线程只登记一个未完成请求。新边闭环时，输出环上的全部等待关系。转交许可时同步更新所有者和已满足的等待边。临界区探针记录占用者，可以区分同一线程重复进入与另一线程进入。

[SPECIFICATION]

- **Pre-Condition**　监控锁已经初始化，申请者及释放者使用监控接口。探针入口和出口成对调用，初始占用者为空。
- **Post-Condition**　正常路径可阻塞、唤醒并核对交接；异常路径停在调试器，串口能响应 `help`。
- **Case 1**　有等待者时，释放者在同一关中断区间把锁所有者转给队首，清理其等待记录，再执行 `up()`。无等待者时所有者清空。
- **Case 2**　A 持有 lock-A 并请求 lock-B，B 持有 lock-B 并请求 lock-A。沿等待链返回请求者时报告闭环。自己的锁再次申请时报告 `recursive lock`。
- **Case 3**　持锁线程尚未离开临界区，测试线程直接调用入口探针。输出 `critical-section overlap` 和两个 PID。默认测试使用监控锁，验证正常进入和退出。
- **Requirements**　三种故障宏 `LAB7_TEST_DEADLOCK`、`LAB7_TEST_REENTRY` 和 `LAB7_TEST_OVERLAP` 分开构建并启动。使用只读调试命令验证现场，记录输出中的 PID 和锁名。

---

<a name="lab7-rcu"></a>

## 任务六　Challenge 2 简化 RCU

[PROMPT]

在 `code/kern/sync/rcu.c/.h` 实现单 hart 的 RCU 域，并在 `check_sync_extra.c` 做线程测试。先确定发布新指针和回收旧指针是两个时点，再决定如何数清仍在使用旧版本的读者。引入两代计数和串行化写者的信号量。测试时让两个 v1 读者跨过 v2 的发布时间，让 v2 读者一直持有快照，直到 v1 已经释放。

```c
void rcu_init(rcu_domain_t *rcu, void *initial);
const void *rcu_read_lock(rcu_domain_t *rcu, unsigned int *epoch);
void rcu_read_unlock(rcu_domain_t *rcu, unsigned int epoch);
void *rcu_replace(rcu_domain_t *rcu, void *replacement);
```

[RELY]

实验使用一个 hart，短时间关闭本地中断可保护代号和指针的共同更新。`writers` 初值为 1，`drained` 初值为 0。读端持有的是不可变对象，进入时从同一个关中断区间登记代号和领取指针。读者退出时传回获得的代号。

[GUARANTEE]

读者持有令牌期间，领取到的对象仍然有效。新版本发布后，新读者能立即取得它，且不会延长上一代的宽限期。旧对象由 `rcu_replace()` 在宽限期结束后返回，调用方负责释放。上一代排空前，第二位写者不能再次切代。读端登记和退出不获取写者信号量。

[SPECIFICATION]

- **Pre-Condition**　域已初始化；替换对象为新构造的对象或空指针；写者当前没有持有本域的读令牌。读者必须成对进入、退出，并在退出前结束对快照的访问。
- **Post-Condition**　新版本可见，返回的旧对象已没有读者引用。无旧读者时不用等待。
- **Case 1**　旧代有两名读者。先放行第一位，检查旧对象尚未回收。再放行第二位，检查写者从 `rcu_replace()` 返回并释放旧对象。
- **Case 2**　新读者持续持有 v2 时允许 v1 回收。测试应同时检查新旧对象的版本和校验字段，说明两代读者为何不会混计。
- **Case 3**　无读者时替换 v2 为 v3，再置空，验证代号可以来回复用并读到空快照。
- **Requirements**　最后一名旧读者只通知一次。测试用各读者的释放信号量控制顺序，通过写者完成信号量确认回收时点。记录 `published v2`、`reclamation still deferred`、`v1 reclaimed` 和最终通过行。
