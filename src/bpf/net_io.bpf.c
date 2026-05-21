#include "vmlinux.h"

#include <bpf/bpf_helpers.h>
#include <bpf/bpf_tracing.h>

struct lt_net_counters
{
    __u64 rx_bytes;
    __u64 tx_bytes;
};

struct
{
    __uint(type, BPF_MAP_TYPE_LRU_HASH);
    __uint(max_entries, 32768);
    __type(key, __u32);
    __type(value, struct lt_net_counters);
} net_counters SEC(".maps");

struct
{
    __uint(type, BPF_MAP_TYPE_LRU_HASH);
    __uint(max_entries, 32768);
    __type(key, __u64);
    __type(value, __u64);
} send_entries SEC(".maps");

static __always_inline __u32 current_tgid(void)
{
    return (__u32)(bpf_get_current_pid_tgid() >> 32);
}

static __always_inline int add_net_bytes(__u32 pid, bool tx, __u64 bytes)
{
    if (pid == 0 || bytes == 0)
    {
        return 0;
    }

    struct lt_net_counters zero = {};
    struct lt_net_counters* counters = bpf_map_lookup_elem(&net_counters, &pid);
    if (counters == 0)
    {
        bpf_map_update_elem(&net_counters, &pid, &zero, BPF_NOEXIST);
        counters = bpf_map_lookup_elem(&net_counters, &pid);
        if (counters == 0)
        {
            return 0;
        }
    }

    if (tx)
    {
        __sync_fetch_and_add(&counters->tx_bytes, bytes);
    }
    else
    {
        __sync_fetch_and_add(&counters->rx_bytes, bytes);
    }
    return 0;
}

static __always_inline int remember_send_len(size_t len)
{
    __u64 const pid_tgid = bpf_get_current_pid_tgid();
    __u64 const bytes = (__u64)len;
    bpf_map_update_elem(&send_entries, &pid_tgid, &bytes, BPF_ANY);
    return 0;
}

static __always_inline int complete_send(int ret)
{
    __u64 const pid_tgid = bpf_get_current_pid_tgid();
    __u64* requested = bpf_map_lookup_elem(&send_entries, &pid_tgid);
    if (requested == 0)
    {
        return 0;
    }

    if (ret > 0)
    {
        __u64 bytes = (__u64)ret;
        if (bytes > *requested)
        {
            bytes = *requested;
        }
        add_net_bytes((__u32)(pid_tgid >> 32), true, bytes);
    }
    bpf_map_delete_elem(&send_entries, &pid_tgid);
    return 0;
}

static __always_inline int complete_recv(int ret)
{
    if (ret > 0)
    {
        add_net_bytes(current_tgid(), false, (__u64)ret);
    }
    return 0;
}

SEC("kprobe/tcp_sendmsg")

int BPF_KPROBE(handle_tcp_sendmsg, struct sock* sk, struct msghdr* msg, size_t size)
{
    (void)sk;
    (void)msg;
    return remember_send_len(size);
}

SEC("kretprobe/tcp_sendmsg")

int BPF_KRETPROBE(handle_tcp_sendmsg_ret, int ret)
{
    return complete_send(ret);
}

SEC("kprobe/udp_sendmsg")

int BPF_KPROBE(handle_udp_sendmsg, struct sock* sk, struct msghdr* msg, size_t len)
{
    (void)sk;
    (void)msg;
    return remember_send_len(len);
}

SEC("kretprobe/udp_sendmsg")

int BPF_KRETPROBE(handle_udp_sendmsg_ret, int ret)
{
    return complete_send(ret);
}

SEC("kprobe/udpv6_sendmsg")

int BPF_KPROBE(handle_udpv6_sendmsg, struct sock* sk, struct msghdr* msg, size_t len)
{
    (void)sk;
    (void)msg;
    return remember_send_len(len);
}

SEC("kretprobe/udpv6_sendmsg")

int BPF_KRETPROBE(handle_udpv6_sendmsg_ret, int ret)
{
    return complete_send(ret);
}

SEC("kretprobe/tcp_recvmsg")

int BPF_KRETPROBE(handle_tcp_recvmsg_ret, int ret)
{
    return complete_recv(ret);
}

SEC("kretprobe/udp_recvmsg")

int BPF_KRETPROBE(handle_udp_recvmsg_ret, int ret)
{
    return complete_recv(ret);
}

SEC("kretprobe/udpv6_recvmsg")

int BPF_KRETPROBE(handle_udpv6_recvmsg_ret, int ret)
{
    return complete_recv(ret);
}

char LICENSE[] SEC("license") = "GPL";
