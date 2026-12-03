# Lab5：双重 GDB 调试系统调用与返回

## 双重调试：一次完整的 getpid 往返

### 步骤 1：A 用宿主 GDB 启动 QEMU

终端 A 的 Shell：

```bash
cd /home/lenovo/OS/lab1/code
gdb -q /home/lenovo/qemu-4.1.1/riscv64-softmmu/qemu-system-riscv64
```

进入 A 的 GDB 后：

```gdb
set prompt (QEMU-A) 
set pagination off
set breakpoint pending on
set logging file /tmp/lab5-qemu-gdb.log
set logging overwrite on
set logging on
set args -machine virt -nographic -bios default -device loader,file=bin/ucore.img,addr=0x80200000 -S -gdb tcp:127.0.0.1:1234
run
```

`-S` 让客体 CPU 在启动时暂停，`-gdb` 开启供 B 连接的端口。A 的 GDB 仍显示运行状态，QEMU 在等待 B，这是正常的。这里由 GDB 直接启动 QEMU，无需事后 `attach`。

### 步骤 2：B 连接 ucore，并分别加载内核和用户符号

终端 B 的 Shell：

```bash
cd /home/lenovo/OS/lab1/code
/home/lenovo/riscv-elf-toolchains/bin/riscv64-unknown-elf-gdb -q bin/kernel
```

进入 B 的 GDB：

```gdb
set prompt (UCORE-B) 
set pagination off
set remotetimeout unlimited
set logging file /tmp/lab5-ucore-gdb.log
set logging overwrite on
set logging on
set architecture riscv:rv64
target remote 127.0.0.1:1234
set $ksys = (void *)syscall
add-symbol-file obj/__user_hello.out
info files
```

若加载符号要求确认，输入 `y`。在加载用户符号**之前**保存内核 `syscall` 地址，是为了避免内核 `kern/syscall/syscall.c` 和用户 `user/libs/syscall.c` 同名。

`add-symbol-file` 只增加调试符号，不把用户程序装进内存；真正装载由 ucore 的 `load_icode()` 完成。当前 `tools/user.ld` 固定用户链接地址，现代本机 GDB 可直接从 ELF 读取节地址。如果其他旧版 GDB 要求地址，先用 `objdump -h` 查 `.text` 的实际 VMA，再传给 `add-symbol-file`，不要猜地址。

当前 GDB 支持 `set remotetimeout unlimited`。其他版本若不接受，可改为较大的秒数，例如 `set remotetimeout 3600`。这只延长 B 等待 QEMU 的时间，不会让停在 A 断点上的 QEMU 自动继续。

### 步骤 3：定位真正的 ecall 和 sret，B 停在 ecall 前

先在终端 C 对**刚构建的文件**反汇编：

```bash
cd /home/lenovo/OS/lab1/code
export PATH="/home/lenovo/riscv-elf-toolchains/bin:$PATH"
riscv64-unknown-elf-objdump -d --disassemble=sys_getpid obj/__user_hello.out
riscv64-unknown-elf-objdump -d --disassemble=__trapret bin/kernel
```

找出用户 `sys_getpid` 中 `ecall` 的地址，以及内核 `__trapret` 尾部 `sret` 的地址。这里用用户 ELF 做反汇编，可以避免和内核静态 `sys_getpid` 混淆。

**示例地址**：整理时原有构建产物中 `ecall=0x800092`、`sret=0xffffffffc0200e30`。重编译、修改代码或换工具链后都可能改变。下面两行必须填入你自己反汇编看到的地址：

```gdb
# B：下面是示例，先用自己的反汇编结果替换两个地址。
set $ecall = 0x800092
set $sret = 0xffffffffc0200e30
set $after = $ecall + 4
tbreak *$ecall
continue
```

停止后在 B：

```gdb
x/8i $pc
info registers pc sp a0 a1 a2 a3 a4 a5
set $usp_before = $sp
```

**应看到**：箭头 `=>` 正指向 `ecall`，`a0=18`（十六进制 `0x12`），即 `libs/unistd.h` 的 `SYS_getpid`；本程序其余参数为 0。此时先不要执行 `si`，下一步要先准备 A。

选 getpid 是为了跳过 hello 开头大量的逐字符 `SYS_putc=30`。本实验 ABI 是 **a0 放系统调用号，a1–a5 放参数，a0 接收返回值**；不要照搬其他系统用 a7 放调用号的约定。

### 步骤 4：A 准备 ecall 运行期断点，B 发起单步

B 保持在 `ecall` 前。切到 A，在显示运行中的终端按 **Ctrl+C**。然后在 A 输入：

```gdb
# A：0x800092 必须和 B 的 $ecall 相同，两个 GDB 不共享 $变量。
break helper_raise_exception if env->priv == 0 && exception == 8 && env->pc == 0x800092
set $bp_ecall = $bpnum
continue
```

条件只保留目标用户 ecall，避开启动过程、其他进程和内核 SBI 的 ecall。如果参数显示 `<optimized out>` 或条件无法求值，改为无条件断点，命中后用 `info args`、源码和实际 `env` 过滤，不要误认为一次都不命中就是系统调用不存在。

回到 B：

```gdb
si
```

B 现在可能在等待。切到 A，**应命中 `helper_raise_exception`**：

```gdb
bt
info args
set $env = env
p $env->priv
p/x $env->pc
p exception
disable $bp_ecall
tbreak riscv_cpu_do_interrupt
continue
```

此时应看到 `priv=0`（U）、`pc` 为目标 ecall、异常编号为 8。注意这时只是准备抛出异常，尚未完成进入 S 态。

`helper_raise_exception` 调用的异常退出路径不按普通函数正常返回，**不要依赖对它执行 `finish` 来走完整次陷入**。这里继续到 `riscv_cpu_do_interrupt`。

### 步骤 5：A 观察 QEMU 真正完成 U → S

A 命中 `riscv_cpu_do_interrupt` 后：

```gdb
bt
p cs->exception_index
p $env->priv
p/x $env->pc
p/x $env->medeleg
p/x $env->stvec
list
```

用 `next` 查看 `target/riscv/cpu_helper.c` 中“handle the trap in S-mode”分支，也可在保存上述值后执行：

```gdb
finish
p $env->priv
p/x $env->sepc
p/x $env->scause
p/x $env->pc
p/x $env->mstatus
p/x (($env->mstatus >> 8) & 1)
p/x (($env->mstatus >> 5) & 1)
p/x (($env->mstatus >> 1) & 1)
```

`$env` 在前一步保存，是 QEMU 的客体 CPU 状态指针；这样不用依赖本函数的 `env` 局部变量是否被优化掉。三个移位表达式依次取出 SPP、SPIE、SIE。

**应看到并解释**：

- `priv` 由 0 变为 1，即 U → S；用户 ecall 的委托位 `medeleg[8]` 应允许进入 S 态。
- `sepc` 保存 **ecall 本身的地址**，`scause=8`，`pc` 指向 `stvec` 的异常入口。
- SPP 保存旧模式 U（0），SPIE 接收陷入前的 SIE，SIE 清零；SPIE 的具体值应比较前后现场，不要预设它永远为 1。
- QEMU 只模拟陷入所需的硬件状态变化，**不会替 ucore 保存全部通用寄存器、切换用户栈/内核栈，也不会自动把 sepc 加 4**。后面这些工作由 ucore 软件完成。

记录或截图后，在 A：

```gdb
continue
```

让 QEMU 恢复运行，B 的 `si` 才能结束。

### 步骤 6：B 检查陷入现场及内核分发

回到 B：

```gdb
x/8i $pc
info registers pc sp sepc scause sstatus sscratch
tbreak *$ksys
continue
```

单步 ecall 后，某些 QEMU/GDB 组合可能停在 `__alltraps`，也可能停在入口之后几条指令；先看 PC，不能仅凭“我只 si 一次”就假定 `csrrw sp,sscratch,sp` 尚未执行。CSR 读不到时，后面用 trapframe 与 A 中的 `$env` 交叉核对。

到了内核 `syscall()` 后，B：

```gdb
bt
p current->pid
set $pid_seen = current->pid
set $frame = current->tf
p/x $frame->cause
p/x $frame->epc
p $frame->gpr.a0
p/x $frame->gpr.a1
p/x $frame->gpr.a2
p/x $frame->gpr.sp
p/x $frame->status
list kern/syscall/syscall.c:92
```

**应看到**：`cause=8`、`gpr.a0=18`、保存的用户 sp 与 `$usp_before` 一致，且 **`$frame->epc == $after`**。

对照 `kern/trap/trap.c`：`exception_handler()` 先执行 `tf->epc += 4`，再调用内核 `syscall()`。`ecall` 固定是 4 字节，即使旁边有 2 字节压缩指令，也不改变这里的步长。若返回地址仍指向 ecall，会在返回后重复系统调用。

内核分发从 `tf->gpr.a0` 取编号，经 `syscalls[18]` 调用 `sys_getpid()`，再把 `current->pid` 写回 `tf->gpr.a0`。若想逐行看，可以用 `next`/`step`；主流程用下一步的返回断点验证写回，不要求对每条 C 语句单步。

### 步骤 7：B 停在本次调用的恢复入口，再停在 sret

仍在 B 的内核分发处输入：

```gdb
tbreak *__trapret if current->pid == $pid_seen && ((struct trapframe *)$sp)->epc == $after
continue
p/x ((struct trapframe *)$sp)->epc
p ((struct trapframe *)$sp)->gpr.a0
p/x ((struct trapframe *)$sp)->gpr.sp
p/x ((struct trapframe *)$sp)->status
tbreak *$sret
continue
x/i $pc
info registers pc sp a0 sepc sstatus sscratch
```

在 `__trapret` 的第一条指令前，sp 还是 trapframe 基址，可以按帧读取。在真正的 `sret` 前，`RESTORE_ALL` 已经把 sp 恢复为用户栈，**不要再把此时的 `$sp` 当 trapframe 指针**；需要看保存帧时使用前面保留的 `$frame`。

**sret 前应看到**：

- 当前指令确实是 `sret`，仍处于 S 态。
- `sepc == $after`；`a0 == $pid_seen`。
- sp 已等于原用户 sp；SPP=0，表示此次 sret 的目标为 U 态。
- `sscratch` 保存下次用户陷入所需的内核栈锚点。

首次启动用户程序也走 `__trapret`，定时器中断也会走它。因此本流程到 getpid 的内核分发后才设置返回断点，并用 PID/epc 过滤，避免把其他返回当作本次系统调用。

此时先不要执行 `si`，先准备 A 的 sret 断点。

### 步骤 8：A 观察 QEMU 执行 sret，B 验证回到用户态

切到 A，按 Ctrl+C，然后：

```gdb
# A：示例返回地址 0x800096 等于示例 ecall 地址加 4，必须相应替换。
break helper_sret if env->priv == 1 && env->sepc == 0x800096 && (env->mstatus & 0x100) == 0
set $bp_sret = $bpnum
continue
```

回 B：

```gdb
si
```

切 A，命中 `helper_sret()` 后：

```gdb
bt
info args
set $env = env
p $env->priv
p/x $env->sepc
p/x $env->mstatus
p/x (($env->mstatus >> 8) & 1)
p/x (($env->mstatus >> 5) & 1)
p/x (($env->mstatus >> 1) & 1)
list
finish
p $env->priv
p/x $env->mstatus
disable $bp_sret
continue
```

结合 `target/riscv/op_helper.c`，说明 helper 检查执行权限、读取 `sepc` 和 SPP、更新中断状态、设置新的特权级，并返回目标地址。`finish` 应显示返回值为本次的 `$after`，此时 `env->priv` 应为 0。

**版本细节：** 本机 QEMU 4.1.1 的 `helper_sret()` 明确把 SPIE 清为 0。记录本机源码与观察结果，不要把其他版本/规范的 SPIE 处理硬套到此版本。它返回的 `retpc` 随后由生成的宿主代码写入客体 PC；刚从 helper `finish` 时，`env->pc` 不一定已经完成最终写回，应在 B 单步结束后核对真正的客体 PC。

回 B：

```gdb
x/4i $pc
info registers pc sp a0
p/x $pc == $after
p $a0 == $pid_seen
p/x $sp == $usp_before
continue
```

**应看到**：PC 是 ecall 的下一条指令，三个比较均为 1，`a0` 是当前 PID。A 的串口随后出现类似：

```text
Hello world!!.
I am process 2.
hello pass.
all user-mode processes have quit.
init check memory pass.
```

PID 以本次启动结果为准。hello 首行在 getpid 断点前就可能已经输出；截图不要求它们同时新出现。用户态读取部分 S 态 CSR 可能得到远程错误，返回后优先检查 PC、sp、a0，特权级用 A 的 `env->priv` 证明。

### 步骤 9：结束与保存证据

将 A、B 的日志分别保留，最好另记 Git 提交号、工具链/QEMU 版本和本次地址。`set logging on` 在新 GDB 中可能提示使用 `set logging enabled on`，按提示替换即可。

结束时先在 B 按 Ctrl+C，执行 `set logging off`、`disconnect`、`quit`；再在 A 按 Ctrl+C，执行 `set logging off`、`kill` 并确认结束本次 QEMU，最后 `quit`。不要结束其他人的 QEMU。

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