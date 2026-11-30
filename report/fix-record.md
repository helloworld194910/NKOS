# Lab5 问题与修复记录

后续变更：按用户最新要求，重新启用 `console.c` 的无输入返回值转换，使 `cons_getc()` 符合无字符时返回 0 的接口约定。已重新验证 `make qemu`：hello、内存检查、等待输入、help 命令和退出均通过，无 `K>` 刷屏，日志为 `/tmp/lab5-console-restored-qemu.log`。下文 130/130 为此前完整评分结果，本次仅恢复控制台修复，未重跑评分。

此前发现的 COW、页表回收、分配器、内存检查和 RISC-V 用例问题已修复。完整课程评分由 **116/130 提升到 130/130**；实际 `make qemu` 启动与交互通过，补充的八组回归程序全部通过。

本次根据用户明确授权修改 A/C 对应模块，不再局限于 B 的函数范围。下文的 A/B/C 表示原三人分工中的模块归属。原有 `Makefile`、`tools/grade.sh`、`tools/inject.py`、`tools/test_lab5.c` 和 `tools/test_lab5.h` 均未修改，未降低评分断言或替换评分输出。

## 本轮修复清单

| 编号 | 问题和原模块归属 | 原因 | 修改位置与处理 |
|---|---|---|---|
| 1 | 重复 fork 后子进程栈写缺页，C | `copy_range()` 的硬件权限掩码滤掉已有 `PTE_COW`，而只读页不会再次进入设置 COW 的可写分支 | `code/kern/mm/pmm.c`：共享复制保留已有 COW；深拷贝 COW 页时获得私有页并恢复 R/W 权限；原本只读的页不增加 COW 或 W |
| 2 | `testbss` 执行结束后少两个空闲页，A 的前序页表迁移 | `exit_range()` 仅依据当前区间决定释放整个下级目录，可能丢失其他 VMA 的页表入口；判断还会被不存在的项错误影响 | `code/kern/mm/pmm.c`：处理目标区间后检查目录的全部 `NPDEENTRY` 项，仅当全部无有效项时释放目录 |
| 3 | 大块 kmalloc 可能分配不足，A 的分配器基础 | `find_order(int)` 通过右移判断，部分边界因整数截断向下取整；例如请求 8193 字节可能只获得 8192 字节 | `code/kern/mm/kmalloc.c`：改用 `size_t` 和容量倍增，保证容量不小于请求；零长度及超过已有 `KMALLOC_MAX_ORDER` 上限的请求返回 NULL |
| 4 | 接近页大小的小对象可能触发断言，A 的分配器基础 | 调用方已将块头计入传入大小，`slob_alloc()` 又额外加一次块头作限制 | `code/kern/mm/kmalloc.c`：检查实际输入大小为非零且不超过一页，允许包含块头后仍能放进整页的请求 |
| 5 | `kallocated()` 恒为零，SLOB 缓存导致 init 内存检查误报，A + B | 缺少实际堆统计；B 原先只比较前后物理空闲页，无法区别堆缓存与遗失的物理页 | `code/kern/mm/kmalloc.c/.h`：维护活跃小对象字节、大块字节与分配器持有页数，新增 `kmalloc_pages()`；`code/kern/process/proc.c` 同时检查堆占用和物理页归属守恒 |
| 6 | `ksize()` 小对象容量包含块头，A 的分配器基础 | 返回的容量大于用户指针后真正可写的空间；大块查询的一处解锁对象也不对应 | `code/kern/mm/kmalloc.c`：小对象容量扣除块头，并配对大块查询使用的锁宏 |
| 7 | `divzero` 输出 0，评分期望 -1，A 的用例适配与整合 | C 表达式 `1 / zero` 在除数为零时是未定义行为，优化后的结果不能代表硬件除法语义 | `code/user/divzero.c`：显式执行 RISC-V `divw`，断言结果为 -1，按原评分格式输出后正常返回 |
| 8 | `badsegment` 没有真正执行权限越界操作，A 的用例适配与整合 | 原 x86 段寄存器指令被注释，程序只会主动调用用户 panic | `code/user/badsegment.c`：改为在 U 态写 `sscratch`，验证特权指令非法访问；正常由内核终止，若指令意外返回才触发原失败提示 |

新增的 `code/tools/test_fixes.py` 是独立补充回归脚本。它只在临时源码副本中注入检查函数，生产启动路径和课程评分规则保持原样。

## 内存检查为什么仍能发现泄漏

`kallocated()` 现在返回活跃堆块实际占用的字节数，包含分配取整、块头及内部描述符；它不是原始请求长度之和。`kmalloc_pages()` 返回分配器持有的全部物理页，包含缓存的小对象页和活跃大块。

init 在启动用户进程前记录三项数据，等待整个用户进程树回收后再次比较，必须同时满足：

```text
活跃堆字节数_after = 活跃堆字节数_before

物理空闲页数_after + 分配器持有页数_after
    = 物理空闲页数_before + 分配器持有页数_before
```

SLOB 增加缓存页时，物理空闲页减少、分配器持有页增加，两者能够精确配对。遗失的用户页或页表不属于堆，仍会破坏第二条等式；遗留的 PCB/VMA 等活跃堆对象会破坏第一条等式。任一不满足都会 panic 并打印前后计数，只有真实检查通过才输出 `init check memory pass.`。

## 前轮修复及后续状态

| 问题 | 位置 | 处理与验证 |
|---|---|---|
| 新版 GCC 将整数转指针视为编译错误 | `code/kern/mm/kmalloc.c` 的 `__slob_free_pages()` | 对 `kva2page()` 参数显式转换为 `void *`；本轮默认编译无需放宽诊断参数 |
| QEMU 无输入时反复打印 `K>` | `code/kern/driver/console.c` 的 `cons_getc()` | 将 SBI 无输入时的 -1 转为接口约定的 0；按用户最新要求重新启用，已验证等待输入、help 和正常退出 |
| 构建对象出现在 Git 未跟踪列表 | `.gitignore` | 保留 `obj/` 忽略规则 |

## 验证结果

### 默认启动与交互

在项目根目录执行：

```bash
make -C code qemu
```

实际完成默认编译和链接，进入用户 hello，输出 `hello pass.`、`all user-mode processes have quit.`、`init check memory pass.`。进入 monitor 后只显示一次等待输入的提示符，输入 `help` 能列出命令，再按 `Ctrl+A`、`X` 正常退出 QEMU，make 返回 0。

本次完整输出保存在 `/tmp/lab5-all-fixes-qemu.log`。

### 原课程评分

执行工程已有的 grade 目标，本次为保留独立测试目录指定了路径：

```bash
make -C code grade GRADE_TMP=/tmp/lab5-all-fixes-grade
```

评分在允许本机 GDB 端口的环境运行。其编译器参数、断言、用例预期和计分规则均使用工程原值，结果为：

```text
badsegment       OK
divzero          OK
softint          OK
faultread        OK
faultreadkernel  OK
hello            OK
testbss          OK
pgdir            OK
yield            OK
badarg           OK
exit             OK
spin             OK
forktest         OK
Total Score: 130/130
```

每个程序对应的基础 `check output` 也全部为 OK。此前的失败项 `divzero` 和 `forktest` 均通过。

### 补充回归

在项目根目录执行：

```bash
python3 code/tools/test_fixes.py --log-dir /tmp/lab5-all-fixes-regression-final
```

脚本覆盖默认评分之外的 `waitkill`、`forktree`、`cowtest`，同时在临时内核副本中验证以下边界：

- 17 种大小的分配容量与完整区间写入/读回，包括 4079、4080、4095、4096、4097、8193、16385 字节及 4 MiB；检查零长度和超过上限的请求。
- 真正耗尽物理空闲页，验证大块分配失败会回滚描述符和活跃堆计数，再归还所有测试页。
- 回收一个 VMA 后，另一个 VMA 的页映射与原数据必须仍有效；最终地址空间清理不得遗失页表。
- 连续两次共享复制保留 COW 标记和正确引用计数，写缺页后私有页与共享页内容隔离。
- 深拷贝已有 COW 页后，目标页独立、可写且不携带 COW 标记。
- 原本只读页共享后仍不可写，不标记为 COW，写缺页处理返回 `-E_INVAL`。
- 资源回收后，活跃堆字节及“空闲页 + 分配器持有页”均恢复。
- `forktest` 的 32 个子进程输出全部存在，`forktree` 的 16 个最深层分支全部存在，不能只凭最后一行 pass 判断成功。

实际结果：

```text
hello: PASS
testbss: PASS
divzero: PASS
badsegment: PASS
waitkill: PASS
forktest: PASS
forktree: PASS
cowtest: PASS
All 8 regression programs passed.
```

脚本保留每个程序的构建日志和 QEMU 输出；测试副本运行后自动清理，不修改工作树中的启动函数。

`git diff --check` 通过。`testbss.c` 中故意越界的负向测试仍会产生编译器数组越界警告，该测试及其警告未被屏蔽。
