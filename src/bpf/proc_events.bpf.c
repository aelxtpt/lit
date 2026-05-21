#include "vmlinux.h"

#include <bpf/bpf_core_read.h>
#include <bpf/bpf_helpers.h>
#include <bpf/bpf_tracing.h>

#define LT_TASK_COMM_LEN 16
#define LT_FILENAME_LEN 256

enum lt_proc_event_kind
{
    LT_PROC_EVENT_EXEC = 1,
    LT_PROC_EVENT_FORK = 2,
    LT_PROC_EVENT_EXIT = 3,
};

struct lt_proc_event
{
    __u64 timestamp_ns;
    __u32 kind;
    __u32 pid;
    __u32 ppid;
    __s32 exit_code;
    char comm[LT_TASK_COMM_LEN];
    char filename[LT_FILENAME_LEN];
};

struct
{
    __uint(type, BPF_MAP_TYPE_RINGBUF);
    __uint(max_entries, 1 << 20);
} proc_events SEC(".maps");

static __always_inline __u32 current_parent_pid(void)
{
    struct task_struct* task = (struct task_struct*)bpf_get_current_task();
    struct task_struct* parent = BPF_CORE_READ(task, real_parent);
    if (parent == 0)
    {
        return 0;
    }
    return BPF_CORE_READ(parent, tgid);
}

static __always_inline struct lt_proc_event* reserve_event(__u32 kind, __u32 pid)
{
    struct lt_proc_event* event = bpf_ringbuf_reserve(&proc_events, sizeof(*event), 0);
    if (event == 0)
    {
        return 0;
    }

    __builtin_memset(event, 0, sizeof(*event));
    event->timestamp_ns = bpf_ktime_get_ns();
    event->kind = kind;
    event->pid = pid;
    event->ppid = current_parent_pid();
    bpf_get_current_comm(event->comm, sizeof(event->comm));
    return event;
}

SEC("tracepoint/sched/sched_process_exec")

int handle_sched_process_exec(struct trace_event_raw_sched_process_exec* ctx)
{
    struct lt_proc_event* event = reserve_event(LT_PROC_EVENT_EXEC, (__u32)ctx->pid);
    if (event == 0)
    {
        return 0;
    }

    char const* filename = (char const*)ctx + (ctx->__data_loc_filename & 0xffff);
    bpf_probe_read_kernel_str(event->filename, sizeof(event->filename), filename);
    bpf_ringbuf_submit(event, 0);
    return 0;
}

SEC("tracepoint/sched/sched_process_fork")

int handle_sched_process_fork(struct trace_event_raw_sched_process_fork* ctx)
{
    struct lt_proc_event* event = reserve_event(LT_PROC_EVENT_FORK, (__u32)ctx->child_pid);
    if (event == 0)
    {
        return 0;
    }

    event->ppid = (__u32)ctx->parent_pid;
    char const* child_comm = (char const*)ctx + (ctx->__data_loc_child_comm & 0xffff);
    bpf_probe_read_kernel_str(event->comm, sizeof(event->comm), child_comm);
    bpf_ringbuf_submit(event, 0);
    return 0;
}

SEC("tracepoint/sched/sched_process_exit")

int handle_sched_process_exit(struct trace_event_raw_sched_process_exit* ctx)
{
    struct lt_proc_event* event = reserve_event(LT_PROC_EVENT_EXIT, (__u32)ctx->pid);
    if (event == 0)
    {
        return 0;
    }

    struct task_struct* task = (struct task_struct*)bpf_get_current_task();
    event->exit_code = BPF_CORE_READ(task, exit_code);
    bpf_probe_read_kernel_str(event->comm, sizeof(event->comm), ctx->comm);
    bpf_ringbuf_submit(event, 0);
    return 0;
}

char LICENSE[] SEC("license") = "GPL";
