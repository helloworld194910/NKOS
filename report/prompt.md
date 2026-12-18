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

**负责人：** 【C 填写学号和姓名】

[PROMPT]

【C 填写实际任务、算法思路、操作及输出要求。明确必须修改真实文件。范围包括 kern/schedule/default_sched.c，RR_init、RR_enqueue、RR_dequeue、RR_pick_next、RR_proc_tick 和 default_sched_class。】

[RELY]

【C 按当前工程填写已有接口、字段、宏与调用约定。】

[GUARANTEE]

【C 列出全部接口签名、注册与接入点、允许和禁止修改的范围。】

[SPECIFICATION]

【C 按函数填写 Pre-Condition、Post-Condition、Case 1、Case 2 及其他边界、Requirements 和验收方法。】

【C 补实际修订记录。独立的新增任务按上述四段另列。】

## 功能模块三：Stride Scheduling

**负责人：** 【C 填写学号和姓名】

[PROMPT]

【C 填写实际任务、算法思路、操作及输出要求。明确必须修改真实文件。范围包括 kern/schedule/default_sched_stride.c 的比较函数与五个调度接口、stride_sched_class，以及 sched_init 的绑定点。】

[RELY]

【C 按当前工程填写已有接口、字段、宏与调用约定。】

[GUARANTEE]

【C 列出全部接口签名、注册与接入点、允许和禁止修改的范围。】

[SPECIFICATION]

【C 按函数填写 Pre-Condition、Post-Condition、Case 1、Case 2 及其他边界、Requirements 和验收方法。】

【C 补实际修订记录。独立的新增任务按上述四段另列。】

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
