# Lab5：双重 GDB 调试系统调用与返回

## 双重调试：从编译开始，观察一次 getpid 往返

准备两个终端：**A 调试 QEMU，B 调试 ucore**。按下面顺序操作，每个代码块只在指定终端执行。`c` 是继续运行，`si` 是单步执行一条指令。空行仅用于分隔，执行时只输入非空命令；GDB 中直接空回车会重复上一条命令。

### 步骤 0：A 先编译 hello，并查看断点地址

在终端 A 的普通 Shell 中执行：

```bash
cd /home/lenovo/OS/lab1/code
export PATH="/home/lenovo/riscv-elf-toolchains/bin:$PATH"
make clean
make build-hello

# 反汇编：寻找断点地址
riscv64-unknown-elf-objdump -d --disassemble=sys_getpid obj/__user_hello.out

riscv64-unknown-elf-objdump -d --disassemble=__trapret bin/kernel
```

`make clean` 清理旧构建产物，避免混用不同工具链；之后一直使用同一工具链时可以省略。`make build-hello` 生成内核和用户 ELF，并选择运行 `hello`。

记下两处地址：第一段反汇编中 `ecall` 的地址、第二段中 `sret` 的地址。当前示例分别是 **`0x800092`、`0xffffffffc0200e30`**；如果你的结果不同，后续命令中的地址也要替换，返回地址则为 **ecall 地址 + 4**。

**编译完成后直接进行步骤 1，不要另外执行 `make debug` 或 `make qemu`。** 步骤 1 会启动 QEMU。调试过程中也不要重新编译。

### 步骤 1：A 用宿主 GDB 启动 QEMU

A 仍在上面的 `code` 目录，执行：

```bash
gdb -q /home/lenovo/qemu-4.1.1/riscv64-softmmu/qemu-system-riscv64
```

出现 `(gdb)` 后，在 A 输入：

```gdb
set pagination off

set args -machine virt -nographic -monitor none -bios default -device loader,file=bin/ucore.img,addr=0x80200000 -S -gdb tcp:127.0.0.1:1234

run
```

`-S` 暂停客体 CPU，`-gdb` 开启调试端口。A 显示运行中并等待 B，正常；这时切到 B。若询问是否启用 debuginfod 下载，可输入 `n`。

`-monitor none` 必须保留：它关闭 QEMU 自带监视器，让 Ctrl+C 能中断宿主调试。只用 `-nographic` 会默认把 Ctrl+C 转给客体。GDB 代码块中的命令请逐行回车执行，避免整块粘贴被当成一条命令。

### 步骤 2：B 连接 ucore，加载用户符号

在终端 B 的普通 Shell 中执行：

```bash
cd /home/lenovo/OS/lab1/code

export PATH="/home/lenovo/riscv-elf-toolchains/bin:$PATH"

make gdb
```

`make gdb` 已自动加载 `bin/kernel`、设置 RISC-V 架构并连接 QEMU，不需要重复输入 `file`、`set architecture`、`target remote`。

出现 `(gdb)` 后，在 B 输入：

```gdb
set pagination off

set remotetimeout unlimited

set $ksys = (void *)syscall

add-symbol-file obj/__user_hello.out
```

如果要求确认，输入 `y`。先保存内核 `$ksys`，再加用户符号，避免两个同名 `syscall` 混淆。`add-symbol-file` 只加载调试符号，真正的用户程序装载由 ucore 完成。

### 步骤 3：B 停在用户 ecall 前

将下面两个地址替换为步骤 0 的反汇编结果，在 B 输入：

```gdb
set $ecall = 0x800092

set $sret = 0xffffffffc0200e30

set $after = $ecall + 4

tbreak *$ecall

c

x/i $pc

info registers pc sp a0 a1 a2 a3 a4 a5
```

应看到当前指令是 `ecall`，`a0=18`（`0x12`，即 `SYS_getpid`），其余参数为 0。本实验用 **a0 传调用号，a1–a5 传参数，a0 接收返回值**。

**B 先停在这里，不要执行 si，先切 A 设置断点。**

### 步骤 4：A 设置 ecall 断点，B 执行 ecall

在 A 按 **Ctrl+C**，看到 `(gdb)` 后再输入命令；停在 `poll/ppoll` 等宿主函数是正常的。如果 A 已有 `(gdb)` 提示符，直接输入即可。

如果本轮启动时没加 `-monitor none`，Ctrl+C 可能没有反应。保留 B 的断点现场，另开普通终端 C：

```bash
pgrep -af qemu-system-riscv64
```

找出本次由 A 调试、参数带 `1234` 端口的 QEMU PID，向**这个 QEMU 进程**发送中断（将 `12345` 替换为实际 PID）：

```bash
kill -INT 12345
```

回到 A，应恢复 `(gdb)` 提示符，继续输入下面的断点命令。本轮步骤 8/结束时若仍无法 Ctrl+C，也使用同样方法；下一轮按步骤 1 加上 `-monitor none`。此方法要求 QEMU 正由 A 的宿主 GDB 调试，不要给无关进程发送信号。

在 A 逐行输入：

```gdb
tbreak helper_raise_exception if env->priv == 0 && exception == 8 && env->pc == 0x800092

c
```

其中 `0x800092` 要和 B 的 `$ecall` 相同，两个 GDB 不共享变量。这里用临时断点 `tbreak`，命中后自动删除。

切 B，输入：

```gdb
si
```

B 会等待，切 A，应命中 `helper_raise_exception`。在 A 输入：

```gdb
bt

set $env = env

# 以下查看命令可省略

p $env->priv

p/x $env->pc

p exception

# 可省略部分结束

tbreak riscv_cpu_do_interrupt

c
```

此时应看到 `priv=0`（U 态）、PC 为目标 ecall、异常编号为 8。调用号 18 选择 getpid，异常编号 8 表示来自 U 态的 ecall，两者含义不同。

### 步骤 5：A 查看 QEMU 完成 U → S

A 命中 `riscv_cpu_do_interrupt` 后输入：

```gdb
p/x $env->medeleg

p/x $env->stvec

finish

p $env->priv

p/x $env->sepc

p/x $env->scause

p/x $env->pc

p/x $env->mstatus

c
```

应看到 `priv=1`（S 态），`sepc` 保存 ecall 地址，`scause=8`，PC 指向 `stvec` 的异常入口。结合源码说明：委托位 `medeleg[8]` 决定此次陷入进入 S 态，SPP 保存旧模式，SPIE 保存原 SIE，SIE 清零。

QEMU 模拟硬件陷入；换栈、保存通用寄存器、将返回地址加 4 由 ucore 软件完成。这里对正常返回的 `riscv_cpu_do_interrupt` 使用 `finish`，不要对不会正常返回的异常 helper 使用它。

最后的 `c` 让 QEMU 恢复，B 的 `si` 才能结束。

### 步骤 6：B 查看陷入现场和内核分发

回 B 输入：

```gdb
x/i $pc

info registers pc sp sepc scause sscratch

tbreak *$ksys

c
```

单步后可能已执行入口的 `csrrw sp,sscratch,sp`，先看 PC，再解释用户栈/内核栈。应看到 `sepc` 为 ecall 地址、`scause=8`。

命中内核 `syscall()` 后，在 B 输入：

```gdb
p current->pid

set $pid_seen = current->pid

set $frame = current->tf

p/x $frame->epc

p $frame->gpr.a0

p/x $frame->gpr.sp
```

应看到 `gpr.a0=18`，`epc` 已经等于 **ecall 地址 + 4**。这是 `exception_handler()` 在调用内核 `syscall()` 前执行 `tf->epc += 4` 的结果，避免返回后重复执行 ecall。

内核接着按调用号分发到 `sys_getpid()`，把当前 PID 写回帧中的 `gpr.a0`。

### 步骤 7：B 停在本次调用的 sret 前

在 B 输入：

```gdb
tbreak *__trapret if current->pid == $pid_seen && ((struct trapframe *)$sp)->epc == $after

c

p/x $frame->epc

p $frame->gpr.a0

tbreak *$sret

c

x/i $pc

info registers pc sp a0 sepc sstatus sscratch
```

应看到当前指令是 `sret`，`sepc=$after`、`a0` 为 PID，sp 已恢复为用户 sp，SPP=0 表示将返回 U 态，sscratch 保存下次陷入所需的内核栈锚点。

`__trapret` 入口的 sp 是帧基址；到 sret 前 sp 已恢复为用户栈，因此查看帧时继续用 `$frame`。PID/epc 条件用于排除其他中断的返回。

**B 仍先停在这里，切 A 设置 sret 断点。**

### 步骤 8：A 观察 sret，B 验证回到用户态

在 A 按 **Ctrl+C**，输入：

```gdb
tbreak helper_sret if env->priv == 1 && env->sepc == 0x800096 && (env->mstatus & 0x100) == 0

c
```

`0x800096` 应替换为本次 ecall 地址 + 4。切 B 输入：

```gdb
si
```

切 A，命中 `helper_sret()` 后输入：

```gdb
bt

set $env = env

p $env->priv

p/x $env->sepc

p/x $env->mstatus

finish

p $env->priv

p/x $env->mstatus

c
```

应看到 helper 根据 SPP 恢复到 U 态（`priv=0`），返回目标地址是 ecall+4。结合 `op_helper.c` 解释权限检查和中断状态恢复。本机 QEMU 4.1.1 把 SPIE 清为 0，应按本机源码解释。

helper 返回后，生成的宿主代码才完成 PC 写回；最终 PC 在 B 核对。切 B 输入：

```gdb
x/i $pc

info registers pc sp a0

c
```

应看到 PC 等于 ecall+4，sp 与调用前一致，a0 为当前 PID。A 的串口随后应出现：

```text
I am process 2.
hello pass.
all user-mode processes have quit.
init check memory pass.
```

PID 以本次结果为准。若 U 态读取 S 态 CSR 出现远程错误，在 S 态或 A 的 `$env` 中查看；返回后用 PC、sp、a0 验证即可。

### 步骤 9：结束调试

B 按 Ctrl+C，输入：

```gdb
disconnect

quit
```

A 按 Ctrl+C，输入：

```gdb
kill

quit
```

若询问是否终止本次 QEMU，输入 `y`。展示时截取关键现场即可，主流程省去了自动日志、版本查询、重复符号检查等命令。


## 演示时建议保留的现场

下面是证据组织建议，既可以截图，也可以保留日志并在报告中摘录关键值。

| 序号 | 终端/位置 | 应能说明的问题 |
| --- | --- | --- |
| 1 | B：用户 ecall 前 | PC 指向 ecall，a0=18，用户 sp 与参数 |
| 2 | A：`helper_raise_exception` | 真正执行到 QEMU 运行期 helper，priv=U，异常编号和客体 PC |
| 3 | A：`riscv_cpu_do_interrupt` 前后 | U→S、委托、sepc/scause/stvec、SPP/SPIE/SIE |
| 4 | B：内核 syscall | 调用号来自保存帧，epc 由 ecall 地址前移 4 |
| 5 | B：sret 前 | 返回 PC、a0、用户 sp 和内核栈锚点已经恢复 |
| 6 | A：`helper_sret` 前后 | 模拟器如何恢复模式、状态并得到返回地址 |
| 7 | B：sret 后；A：程序输出 | 确实回到下一条用户指令，用户得到 PID，程序能结束并回收 |

记录表可直接复制进报告，填**本次实际值**：

| 项目 | 本次值 |
| --- | --- |
| Git 提交号、编译器版本、QEMU 版本 | 待填写 |
| ecall 地址 / ecall+4 / sret 地址 | 待填写 |
| ecall 前 a0、a1–a5、sp | 待填写 |
| QEMU 异常前后 priv、sepc、scause、pc | 待填写 |
| 内核帧 epc、调用号、返回值 | 待填写 |
| sret 前后 priv、状态位、PC、sp、a0 | 待填写 |
| hello 与回收检查输出 | 待填写 |

### 可补充：第一次进入用户态

这是模块二很好的补充展示，但不能代替一次用户系统调用的进入与返回。需要重新启动镜像，在 B 加载内核符号、连接后，尚未继续运行时设置：

```gdb
tbreak *__trapret if current != 0 && current->mm != 0 && (((struct trapframe *)$sp)->status & 0x100) == 0

continue

p current->pid

p/x ((struct trapframe *)$sp)->epc

p/x ((struct trapframe *)$sp)->gpr.sp

p/x ((struct trapframe *)$sp)->status
```

此时帧中的入口应对应用户 ELF 的 `e_entry`，用户 sp 对应 `USTACKTOP`，SPP=0。再按自己的反汇编设 sret 断点，单步后 PC 应为用户入口。当前 `kernel_execve()` 成功后通过 `forkrets()` 进入 `__trapret`，并不是靠一次普通 C 函数返回自动进入用户态。

## QEMU 源码与 TCG 应该怎样讲

### ecall 和 sret 的关键路径

源码根目录为 `/home/lenovo/qemu-4.1.1`。在终端 C 可以快速定位：

```bash
cd /home/lenovo/qemu-4.1.1
rg -n 'trans_ecall|trans_sret' target/riscv/insn_trans/trans_privileged.inc.c
rg -n 'generate_exception' target/riscv/translate.c
rg -n 'helper_raise_exception|riscv_raise_exception|helper_sret' target/riscv/op_helper.c
rg -n 'riscv_cpu_do_interrupt|handle the trap in S-mode' target/riscv/cpu_helper.c
```

| 阶段 | 路径/函数 | 需要解释的职责 |
| --- | --- | --- |
| ecall 翻译 | `insn_trans/trans_privileged.inc.c: trans_ecall` | 生成异常操作，结束当前翻译块；不直接执行内核 syscall |
| 生成异常操作 | `translate.c: generate_exception` | 生成保存客体 PC 和调用异常 helper 的 TCG 操作 |
| ecall 运行 | `op_helper.c: helper_raise_exception → riscv_raise_exception` | 设置 `exception_index`，退出当前 CPU 执行路径，交异常处理 |
| 硬件陷入语义 | `cpu_helper.c: riscv_cpu_do_interrupt` | 根据原模式修正 ecall 原因，判断委托，保存 CSR、更新状态/模式/入口 PC |
| 内核软件处理 | 工程 `trapentry.S → trap.c → kern/syscall/syscall.c` | 换栈、保存现场、epc+4、分发、写回返回值、恢复现场 |
| sret 翻译 | `insn_trans/trans_privileged.inc.c: trans_sret` | 生成调用 sret helper、写回返回 PC 和离开翻译块的操作 |
| sret 运行 | `op_helper.c: helper_sret` | 检查权限，取得 sepc，恢复模式与状态，返回目标 PC |

ucore 的用户态系统调用号 18 与 QEMU 的异常编号 8 是两件事：前者选择 `getpid` 服务，后者表示“来自 U 态的 ecall”。QEMU 不需要知道 ucore 把 18 定义成什么服务。

### TCG 与上次地址翻译实验的关系

TCG 的主线是：**RISC-V 指令 → 解码/`trans_*` → TCG 中间操作 → 宿主机器码 → 运行**。多个客体指令可组成一个翻译块（TB），生成的代码会被缓存；部分复杂指令在运行时调用 C helper。

因此必须区分：

- `trans_ecall` / `trans_sret`：**生成代码时**命中。读到源码或命中翻译函数，不能单独证明一次运行期特权切换已完成。
- `helper_raise_exception` / `helper_sret`：**生成的代码执行时**命中。观察真正状态变化时重点看这些断点及 `riscv_cpu_do_interrupt`。
- 翻译块已经缓存时，重复执行客体指令可能不再进入 `trans_*`。GDB 单步/断点也可能改变翻译块行为，不能假定每条指令一定只翻译一次，或每执行一次都翻译一次。

若想额外展示翻译阶段，可以在 A 中查询 `info functions trans_ecall` / `info functions trans_sret`，在新一轮 QEMU **run 之前**设置相应函数或源码行断点；命中后观察 `ctx->base.pc_next`、`bt`、`list`、`generate_exception` 或 `gen_helper_sret`。这些静态函数可能被优化/内联，此时按源码行定位；如果仅在 B 停到目标前才加断点，代码可能已经翻译过，未命中并不等于没经过 TCG。

上次实验的 **VA→PA 地址翻译** 把客体虚拟地址转换为客体物理地址；本次的 **TCG 指令翻译** 把客体指令变成可在宿主执行的代码，二者不是同一种转换。上次被观察的访存指令也经 TCG，生成代码再通过软件 TLB/SoftMMU 等路径访问内存；TLB 命中时不必每次重新遍历页表。本次重点转向异常/返回语义和特权级。

## 除 GDB 外怎样展示程序与测试结果

### 普通运行展示：每次只运行一个程序

以下在终端 C 执行，**先结束双重调试中的 QEMU**。每条 `run-nox-*` 会先构建指定程序，再启动 QEMU；看到输出后，按 **Ctrl+A，再按 X** 退出该次 QEMU，再输入下一条。这不是 GDB 中的 Ctrl+C。

```bash
cd /home/lenovo/OS/lab1/code
export PATH="/home/lenovo/riscv-elf-toolchains/bin:$PATH"
make run-nox-hello
# 退出本次 QEMU 后，再执行下一条。
make run-nox-exit
make run-nox-forktest
make run-nox-forktree
make run-nox-testbss
make run-nox-yield
make run-nox-waitkill
make run-nox-pgdir
make run-nox-badarg
```

| 程序 | 展示内容 | 判断依据 |
| --- | --- | --- |
| hello | 首个用户程序、用户输出、getpid、退出回收 | `Hello world!!.`、`I am process ...`、`hello pass.`，以及回收检查 |
| exit | fork、yield、waitpid、退出码 | 父子运行、`waitpid ... ok.`、`exit pass.` |
| forktest / forktree | 反复复制、进程树、等待与回收 | 用例自身断言通过、相应结束标志与回收检查；输出可能交错 |
| testbss | BSS 清零及用户越界保护 | 清零检查信息和 `testbss may pass.`；后续越界写是故意的，不应把预期异常当成普通成功退出 |
| yield / waitkill | 主动让出 CPU、终止与等待 | 对照各程序断言、结束信息和回收结果 |
| pgdir | 用户请求查看映射与权限 | 打印当前用户映射，检查地址与权限的合理性 |
| badarg | 非法参数拒绝与用户指针检查 | 对照程序断言确认错误返回，不能只看没有崩溃 |

正常可完成的用例还应观察 `all user-mode processes have quit.` 和 `init check memory pass.`。故意触发异常的测试应结合源码判断退出是否预期。输出只证明相应用例覆盖的行为，不能凭一张 hello 截图声称全部功能通过。

### 工程整合回归：make grade

结束所有占用调试端口的 QEMU 后，在终端 C：

```bash
cd /home/lenovo/OS/lab1/code
export PATH="/home/lenovo/riscv-elf-toolchains/bin:$PATH"
set -o pipefail
make grade 2>&1 | tee /tmp/lab5-grade.log
```

当前目标会清理本地构建产物，在临时目录注入课程检查并运行评分脚本。保留完整日志、各项 `check result/check output` 与最终 `Total Score`；当前脚本满分为 `130/130`，**实际是否通过以本次输出为准**。原测试集不包含 `cowtest`，COW 需要单独验证。

`grade` 后若要重新做第 4 节演示，应重新 `make build-hello` 并核对地址。不要把历史提交的评分截图写成本次版本的成绩。

### COW 扩展练习的结果与解释

如果汇报整份实验的 Challenge，还应单独运行：

```bash
cd /home/lenovo/OS/lab1/code
export PATH="/home/lenovo/riscv-elf-toolchains/bin:$PATH"
make run-nox-cowtest
```

当前 `user/cowtest.c` 的**预期输出**包括：

```text
cowtest: child value=2222, first byte=0x5a
cowtest: parent value=1111, first byte=0x00
cowtest pass.
```

它展示继承数据、子进程写后读回和父子写隔离。仅有这三行不能单独证明“实现一定使用延迟复制”；还需要源码/页映射证据说明 fork 后先共享只读物理页，写缺页时复制，或在引用计数为 1 时恢复可写权限。

## &

- [ ] 保留一次完整 getpid 往返：B 的 ecall、内核分发、sret 与返回；A 的异常 helper、中断处理、sret helper。
- [ ] 关键数值能够对应同一次调用：ecall 地址、epc+4、sepc、返回 PC、PID、a0、用户 sp。