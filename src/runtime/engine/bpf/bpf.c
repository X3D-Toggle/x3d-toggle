/* eBPF Game Detection Logic for the x3D Toggle Project
 * `bpf.c`
 * Restricted C code that emits bounded process events for the userspace
 * skeleton owner to classify and count.
 */

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wmissing-declarations"
#include "vmlinux.h"
#pragma clang diagnostic pop

#define bpf_stream_vprintk _bpf_stream_vprintk
#include <bpf/bpf_helpers.h>
#include <bpf/bpf_tracing.h>
#include <bpf/bpf_core_read.h>
#undef bpf_stream_vprintk

char LICENSE[] SEC("license") = "GPL";

struct process_event {
    int pid;
    char comm[16];
    unsigned char is_exit;
};

struct {
    __uint(type, BPF_MAP_TYPE_RINGBUF);
    __uint(max_entries, 256 * 1024);
} events SEC(".maps");

SEC("tp/sched/sched_process_exec")
int handle_exec(struct trace_event_raw_sched_process_exec *ctx) {
    (void)ctx;
    struct process_event *e;
    e = bpf_ringbuf_reserve(&events, sizeof(*e), 0);
    if (e) {
        e->pid = bpf_get_current_pid_tgid() >> 32;
        bpf_get_current_comm(&e->comm, sizeof(e->comm));
        e->is_exit = 0;
        bpf_ringbuf_submit(e, 0);
    }

    return 0;
}

SEC("tp/sched/sched_process_exit")
int handle_exit(struct trace_event_raw_sched_process_template *ctx) {
    (void)ctx;
    struct process_event *e;
    e = bpf_ringbuf_reserve(&events, sizeof(*e), 0);
    if (e) {
        e->pid = bpf_get_current_pid_tgid() >> 32;
        bpf_get_current_comm(&e->comm, sizeof(e->comm));
        e->is_exit = 1;
        bpf_ringbuf_submit(e, 0);
    }
    
    return 0;
}

/*/ end of BPF.C /*/
