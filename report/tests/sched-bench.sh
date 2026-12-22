#!/bin/sh
set -eu

if [ "$#" -lt 2 ] || [ "$#" -gt 4 ]; then
    echo "usage: $0 {fifo|rr|sjf|stride} {long-first|short-first|priority} [runs] [log_dir]" >&2
    exit 2
fi

policy=$1
workload=$2
runs=${3:-3}
case "$runs" in ''|*[!0-9]*|0*) exit 2 ;; esac

case "$policy" in
    fifo) defs=-DLAB6_SCHED_FIFO; expected=FIFO_scheduler ;;
    rr) defs=-DLAB6_SCHED_RR; expected=RR_scheduler ;;
    sjf) defs=-DLAB6_SCHED_SJF; expected=SJF_scheduler ;;
    stride) defs=; expected=stride_scheduler ;;
    *) exit 2 ;;
esac
case "$workload" in
    long-first) defs="$defs -DLAB6_SCHED_BENCH" ;;
    short-first) defs="$defs -DLAB6_SCHED_BENCH -DLAB6_BENCH_SHORT_FIRST" ;;
    priority) ;;
    *) exit 2 ;;
esac

repo=$(CDPATH='' cd -- "$(dirname -- "$0")/../.." && pwd)
output=${4:-/tmp/nkos-lab6-bench}
mkdir -p "$output"
output=$(mktemp -d "$output/$policy-$workload.XXXXXX")
gccprefix=${LAB6_GCCPREFIX:-riscv64-unknown-elf-}
cc=${LAB6_CC:-${gccprefix}gcc -march=rv64gc_zicsr_zifencei}
qemu=${LAB6_QEMU:-qemu-system-riscv64}
run_timeout=${LAB6_RUN_TIMEOUT:-8s}
printf 'log_dir=%s\n' "$output"

make -C "$repo/code" clean > "$output/build.txt" 2>&1
if ! make -C "$repo/code" -j "${LAB6_JOBS:-4}" "GCCPREFIX=$gccprefix" "CC=$cc" "DEFS=$defs" >> "$output/build.txt" 2>&1; then
    tail -60 "$output/build.txt" >&2
    exit 1
fi

results=$output/results.txt
: > "$results"
failed=0
for run in $(seq 1 "$runs"); do
    serial=$output/run-$run.txt
    # Exit after the completion marker reaches the serial stream. Capture remaining
    # QEMU output until that point without keeping the kernel monitor running.
    python3 - "$qemu" "$repo/code/bin/ucore.img" "$serial" "$run_timeout" <<'PY' || failed=1
import subprocess
import sys
import threading

qemu, image, path, timeout = sys.argv[1:]
seconds = float(timeout.removesuffix("s"))
with open(path, "wb") as log, subprocess.Popen(
    [qemu, "-machine", "virt", "-smp", "1", "-nographic", "-bios", "default",
     "-monitor", "none", "-serial", "stdio", "-device", f"loader,file={image},addr=0x80200000"],
    stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT
) as vm:
    deadline = threading.Timer(seconds, vm.kill)
    deadline.start()
    try:
        for line in vm.stdout:
            log.write(line)
            if line.strip() == b"init check memory pass.":
                vm.terminate()
                break
    finally:
        deadline.cancel()
        vm.wait()
PY

    if ! tr -d '\r' < "$serial" | awk -v expected="$expected" -v workload="$workload" -v run="$run" '
        BEGIN { jobs_expected = 3 }
        $0 == "sched class: " expected { bound++ }
        $0 == "init check memory pass." { memory++ }
        $0 == "all user-mode processes have quit." { quit++ }
        $0 ~ /^kernel_execve: pid = .* name = "priority"\.$/ { priority++ }
        $0 ~ /^kernel_execve: pid = .* name = "schedbench"\.$/ { bench++ }
        /^sched result:/ { result = $0 }
        /^BENCH_USER OK count=3$/ { user_ok++ }
        /^BENCH_KERNEL OK count=3$/ { kernel_ok++ }
        /^BENCH_JOB / {
            delete fields
            for (i = 2; i <= NF; i++) { split($i, kv, "="); fields[kv[1]] = kv[2] }
            job = fields["job"]
            if (job !~ /^[0-2]$/ || job in work || fields["pid"] !~ /^[1-9][0-9]*$/ ||
                fields["work"] !~ /^[1-9][0-9]*$/) invalid = 1
            work[job] = fields["work"]
            pid[job] = fields["pid"]
            jobs++
        }
        /^BENCH_SAMPLE / {
            delete fields
            for (i = 2; i <= NF; i++) { split($i, kv, "="); fields[kv[1]] = kv[2] }
            job = fields["job"]
            if (job !~ /^[0-2]$/ || job in ready || fields["pid"] != pid[job] ||
                fields["ready"] !~ /^[0-9]+$/ || fields["first"] !~ /^[0-9]+$/ ||
                fields["exit"] !~ /^[0-9]+$/ || fields["status"] != "0" ||
                fields["first_order"] !~ /^[1-3]$/ || fields["dispatches"] !~ /^[1-9][0-9]*$/)
                invalid = 1
            ready[job] = fields["ready"] + 0
            first[job] = fields["first"] + 0
            done[job] = fields["exit"] + 0
            order[job] = fields["first_order"]
            dispatches[job] = fields["dispatches"]
            if (ready[job] > first[job] || first[job] > done[job] || order[job] in used_order)
                invalid = 1
            used_order[order[job]] = 1
            samples++
        }
        END {
            if (bound != 1 || memory != 1 || quit != 1) exit 1
            if (workload == "priority") {
                if (priority != 1 || result == "") exit 1
                printf "%s run=%d %s\n", expected, run, result
                exit
            }
            if (invalid || bench != 1 || user_ok != 1 || kernel_ok != 1 ||
                samples != jobs_expected || jobs != jobs_expected) exit 1
            if (workload == "long-first" && !(work[0] + 0 > work[1] + 0 && work[1] == work[2])) exit 1
            if (workload == "short-first" && !(work[2] + 0 > work[0] + 0 && work[0] == work[1])) exit 1
            for (j = 0; j < jobs_expected; j++) {
                printf "%d %d %d %u %d %d %d %d %d %d %d\n", run, j, pid[j], work[j],
                    ready[j], first[j], done[j], order[j], dispatches[j],
                    (first[j] - ready[j]) * 10, (done[j] - ready[j]) * 10
            }
        }
    ' >> "$results"; then
        printf 'Invalid run %s. See %s\n' "$run" "$serial" >&2
        failed=1
    fi
done

if [ "$workload" = priority ]; then
    cat "$results"
elif [ -s "$results" ]; then
    printf '%s %s\n' "$expected" "$workload"
    printf 'run job pid work ready first exit first_order dispatches response_ms turnaround_ms\n'
    cat "$results"
    awk '{
        response += $10
        turnaround += $11
        if ($10 > max_response) max_response = $10
        if ($11 > max_turnaround) max_turnaround = $11
    } END {
        printf "samples=%d mean_response_ms=%.1f max_response_ms=%d mean_turnaround_ms=%.1f max_turnaround_ms=%d\n",
            NR, response / NR, max_response, turnaround / NR, max_turnaround
    }' "$results"
fi
exit "$failed"
