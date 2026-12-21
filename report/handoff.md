# Lab6 公共基线交接

两人统一从 NKOS 的 lab6_yang 提交 723574e 开发。已有个人代码时先保存改动，再合入该提交。前序来源为 lab5 的 90973ce，原始框架为 1af4921。迁移文件可用 git diff --name-only 1af4921 723574e -- code 核对。

## 给 C

- 在 kern/schedule/default_sched.c 和 default_sched_stride.c 实现两种调度类。默认绑定 default_sched_class，当前直接 make 会缺这个符号。完成 RR 后先验证默认策略，再在 sched_init 中切换 stride_sched_class。保留两个符号供评分注入。
- 新进程 rq 为空、节点已初始化、时间片及 stride 为 0、优先级为 1。设置优先级为 0 时框架归为 1。入队时处理时间片，重新入队保留累计 stride。
- schedule 先调用 pick_next，再单独 dequeue。请避免重复摘除。空队列返回 NULL，idle 由框架处理。时钟已接入，策略在需要重新调度时设置 need_resched。
- 请回传两个策略的提交号、切换方法与实际启动记录，供我复验。

## 给 B

- FIFO 复用上述五个接口，独立定义调度类。合并时保留 schedule 的通用流程，核对 sched_init 最终绑定。正式评分依赖 RR 和 Stride 两个对象。
- 我已用临时类验证内存自检、时钟回调、priority 启动、五个子进程返回及内存回收。临时类只在副本中使用。请把[框架素材](report.md)和[规格整理稿](prompt.md)纳入对应章节，核对实际提示词记录。
- 请回传整合提交号和实际运行方式。如发现框架异常，请附所选策略、复现命令与首条错误。我负责复核公共路径。

## 2413921-程子涵 · RR 与 Stride 交接

- `lab6_cheng` 从 `lab6_yang` 的 `605482f` 建立，已包含公共框架 `723574e`。`e734bb4` 实现 RR 和 Stride 两个类，`3d13127` 单独修改 `sched_init()` 的绑定点。B 若已接入 FIFO，可先合入 `e734bb4`，再在自己分支的绑定点决定默认类。
- `default_sched_class` 和 `stride_sched_class` 都参与编译。当前默认 Stride，`make -C code clean` 后以 `DEFS=-DLAB6_SCHED_RR` 构建可切换到 RR。用 `RR_scheduler` 或 `stride_scheduler` 启动打印确认实际绑定。
- `3d13127` 的两种策略均完成 `priority` 并通过内存回收。RR 的 GDB 切换记录每 5 tick 轮转一次。课程 `make grade` 得分 `60/60`，注入的 RR 和 Stride 测试均输出 `PASS`。工具版本、命令、两组工作量、回绕证明和测试链接见[报告](report.md#52-rr-运行验证)和[小组提示词](prompt.md#功能模块二-round-robin)。
