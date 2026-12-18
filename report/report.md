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
| 【C 填学号和姓名】 | 模块二 RR、模块三 Stride 及策略切换验证 |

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
| 【C 填写】 | 【工具】 | 【模型及版本】 | 【运行环境】 |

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

**负责人：** 【C 填写学号和姓名】

#### 模块功能描述

**需要实现或修改的函数**　【C 补实际文件及函数签名，覆盖 kern/schedule/default_sched.c，RR_init、RR_enqueue、RR_dequeue、RR_pick_next、RR_proc_tick 和 default_sched_class。】

**功能说明**　【C 说明执行过程、关键状态和边界处理。】

#### 最终提示词

【C 将 prompt.md 对应任务的完整四段式提示词填入此处。】

#### 实现迭代过程

##### 第一次迭代

【C 填实际结果、遇到的问题、原因及修订方法。后续迭代按实际次数追加。】

#### 练习与分析

【C 填写】对照 Lab5 与 Lab6 中的同一函数，解释修改理由和照搬的后果。说明链表操作与边界处理、RR 的优缺点和时间片影响。给出支持优先级 RR 与多核调度的提示词改法，评价当前实现的多核支持。

---

### 功能模块三：Stride Scheduling

**负责人：** 【C 填写学号和姓名】

#### 模块功能描述

**需要实现或修改的函数**　【C 补实际文件及函数签名，覆盖 kern/schedule/default_sched_stride.c 的比较函数与五个调度接口、stride_sched_class，以及 sched_init 的绑定点。】

**功能说明**　【C 说明执行过程、关键状态和边界处理。】

#### 最终提示词

【C 将 prompt.md 对应任务的完整四段式提示词填入此处。】

#### 实现迭代过程

##### 第一次迭代

【C 填实际结果、遇到的问题、原因及修订方法。后续迭代按实际次数追加。】

#### 练习与分析

【C 填写】分析实际生成结果与调度规则、斜堆、接口及回绕要求的一致性。解释长期份额与权重的关系，证明最大差值上界并说明前提。用补图的 65534、65535 和回绕后的 98 解释选择顺序，给出 32 位 BIG_STRIDE 的选值依据和测试。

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

【此处应放置截图：合入正式策略后，在 code 目录分别选择 RR 和 Stride，每次执行 make clean 后执行 make qemu，记录实际调度类名称、时钟初始化、priority 运行结果、进程退出与内存回收。】

### 5.2 RR 运行验证

【C 填写】记录实际版本、时间片、轮转与边界验证结果。

【此处应放置截图：绑定 RR 后执行 make -C code clean 和 make -C code qemu，截取 RR_scheduler、priority 运行结果及进程退出信息。】

### 5.3 Stride 运行验证

【C 填写】记录优先级、累计工作量、比例误差与回绕测试结果。

【此处应放置截图：绑定 Stride 后执行 make -C code clean 和 make -C code qemu，截取 stride_scheduler、优先级、各进程 acc 和 sched result。】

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

【C 补充算法与调度原理的联系和差异。B 补充对照实验结论和本实验未覆盖的 OS 知识点。】

### AI 协作开发的经验

**杨茜茹**

补丁应用成功后仍可能出现语法错误。我通过重新编译定位到末尾换行问题，随后分别核对链接依赖与运行日志。临时类可以验证框架调用路径，正式算法的正确性还要结合实际策略输出判断。

【C 填写策略实现中的实际经验。B 填写扩展算法与集成调试中的实际经验。】
