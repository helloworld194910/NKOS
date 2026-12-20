set pagination off
set architecture riscv:rv64
file code/bin/kernel
target remote localhost:12346
set $dispatches = 0
break *proc_run
commands
    silent
    set $next = (struct proc_struct *)$a0
    if $next->pid >= 3 && $next->pid <= 7
        printf "tick %u, next pid %d, remaining slice %d\n", (unsigned int)ticks, $next->pid, $next->time_slice
        set $dispatches = $dispatches + 1
        if $dispatches == 15
            disable 1
        end
    end
    continue
end
break *readline
continue
