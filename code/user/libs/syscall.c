#include <defs.h>
#include <unistd.h>
#include <syscall.h>
#include <stat.h>
#include <dirent.h>


//lab5 function1 2412790: RV64 a0 carries the number and result, a1-a5 carry arguments.
static inline int
syscall(uintptr_t num, uintptr_t arg0, uintptr_t arg1, uintptr_t arg2,
        uintptr_t arg3, uintptr_t arg4) {
    register uintptr_t a0 asm("a0") = num;
    register uintptr_t a1 asm("a1") = arg0;
    register uintptr_t a2 asm("a2") = arg1;
    register uintptr_t a3 asm("a3") = arg2;
    register uintptr_t a4 asm("a4") = arg3;
    register uintptr_t a5 asm("a5") = arg4;
    asm volatile("ecall" : "+r"(a0) : "r"(a1), "r"(a2), "r"(a3), "r"(a4), "r"(a5) : "memory");
    return (int)a0;
}

int
sys_exit(int64_t error_code) {
    return syscall(SYS_exit, (uintptr_t)error_code, 0, 0, 0, 0);
}

int
sys_fork(void) {
    return syscall(SYS_fork, 0, 0, 0, 0, 0);
}

int
sys_wait(int64_t pid, int *store) {
    return syscall(SYS_wait, (uintptr_t)pid, (uintptr_t)store, 0, 0, 0);
}

int
sys_yield(void) {
    return syscall(SYS_yield, 0, 0, 0, 0, 0);
}

int
sys_kill(int64_t pid) {
    return syscall(SYS_kill, (uintptr_t)pid, 0, 0, 0, 0);
}

int
sys_getpid(void) {
    return syscall(SYS_getpid, 0, 0, 0, 0, 0);
}

int
sys_putc(int64_t c) {
    return syscall(SYS_putc, (uintptr_t)c, 0, 0, 0, 0);
}

int
sys_pgdir(void) {
    return syscall(SYS_pgdir, 0, 0, 0, 0, 0);
}

void
sys_lab6_set_priority(uint64_t priority)
{
    syscall(SYS_lab6_set_priority, (uintptr_t)priority, 0, 0, 0, 0);
}

int
sys_sleep(int64_t time) {
    return syscall(SYS_sleep, (uintptr_t)time, 0, 0, 0, 0);
}

int
sys_gettime(void) {
    return syscall(SYS_gettime, 0, 0, 0, 0, 0);
}

int
sys_open(const char *path, uint64_t open_flags) {
    return syscall(SYS_open, (uintptr_t)path, (uintptr_t)open_flags, 0, 0, 0);
}

int
sys_close(int64_t fd) {
    return syscall(SYS_close, (uintptr_t)fd, 0, 0, 0, 0);
}

int
sys_read(int64_t fd, void *base, size_t len) {
    return syscall(SYS_read, (uintptr_t)fd, (uintptr_t)base, (uintptr_t)len, 0, 0);
}

int
sys_write(int64_t fd, void *base, size_t len) {
    return syscall(SYS_write, (uintptr_t)fd, (uintptr_t)base, (uintptr_t)len, 0, 0);
}

int
sys_seek(int64_t fd, off_t pos, int64_t whence) {
    return syscall(SYS_seek, (uintptr_t)fd, (uintptr_t)pos, (uintptr_t)whence, 0, 0);
}

int
sys_fstat(int64_t fd, struct stat *stat) {
    return syscall(SYS_fstat, (uintptr_t)fd, (uintptr_t)stat, 0, 0, 0);
}

int
sys_fsync(int64_t fd) {
    return syscall(SYS_fsync, (uintptr_t)fd, 0, 0, 0, 0);
}

int
sys_getcwd(char *buffer, size_t len) {
    return syscall(SYS_getcwd, (uintptr_t)buffer, (uintptr_t)len, 0, 0, 0);
}

int
sys_getdirentry(int64_t fd, struct dirent *dirent) {
    return syscall(SYS_getdirentry, (uintptr_t)fd, (uintptr_t)dirent, 0, 0, 0);
}

int
sys_dup(int64_t fd1, int64_t fd2) {
    return syscall(SYS_dup, (uintptr_t)fd1, (uintptr_t)fd2, 0, 0, 0);
}

int
sys_exec(const char *name, int64_t argc, const char **argv) {
    return syscall(SYS_exec, (uintptr_t)name, (uintptr_t)argc, (uintptr_t)argv, 0, 0);
}
