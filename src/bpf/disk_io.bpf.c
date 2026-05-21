#include "vmlinux.h"

#include <bpf/bpf_core_read.h>
#include <bpf/bpf_helpers.h>
#include <bpf/bpf_tracing.h>

#define LT_REQ_OP_MASK 0xff

struct lt_disk_counters
{
    __u64 read_bytes;
    __u64 write_bytes;
};

struct
{
    __uint(type, BPF_MAP_TYPE_LRU_HASH);
    __uint(max_entries, 32768);
    __type(key, __u32);
    __type(value, struct lt_disk_counters);
} disk_counters SEC(".maps");

static __always_inline int add_disk_bytes(__u32 pid, bool write, __u64 bytes)
{
    if (pid == 0 || bytes == 0)
    {
        return 0;
    }

    struct lt_disk_counters zero = {};
    struct lt_disk_counters* counters = bpf_map_lookup_elem(&disk_counters, &pid);
    if (counters == 0)
    {
        bpf_map_update_elem(&disk_counters, &pid, &zero, BPF_NOEXIST);
        counters = bpf_map_lookup_elem(&disk_counters, &pid);
        if (counters == 0)
        {
            return 0;
        }
    }

    if (write)
    {
        __sync_fetch_and_add(&counters->write_bytes, bytes);
    }
    else
    {
        __sync_fetch_and_add(&counters->read_bytes, bytes);
    }
    return 0;
}

SEC("tp_btf/block_rq_issue")

int BPF_PROG(handle_block_rq_issue, struct request* rq)
{
    __u32 const pid = (__u32)(bpf_get_current_pid_tgid() >> 32);
    blk_opf_t const flags = BPF_CORE_READ(rq, cmd_flags);
    const enum req_op op = (enum req_op)(flags & LT_REQ_OP_MASK);
    __u64 const bytes = BPF_CORE_READ(rq, __data_len);

    if (op == REQ_OP_READ)
    {
        return add_disk_bytes(pid, false, bytes);
    }
    if (op == REQ_OP_WRITE || op == REQ_OP_ZONE_APPEND || op == REQ_OP_WRITE_ZEROES)
    {
        return add_disk_bytes(pid, true, bytes);
    }
    return 0;
}

char LICENSE[] SEC("license") = "GPL";
