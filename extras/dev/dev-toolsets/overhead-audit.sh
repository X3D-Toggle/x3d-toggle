#!/usr/bin/env bash
set -euo pipefail

SERVICE="x3d-toggle.service"
WEB_SERVICE="x3d-toggle-web.service"
IPC_SOCKET="/run/x3d-toggle/x3d-toggle.ipc"
CGROUP_PATH="/system.slice/${SERVICE}"
CGROUP_CPU_STAT="/sys/fs/cgroup${CGROUP_PATH}/cpu.stat"
WEB_CGROUP_PATH="/system.slice/${WEB_SERVICE}"
WEB_CGROUP_CPU_STAT="/sys/fs/cgroup${WEB_CGROUP_PATH}/cpu.stat"

PIDSTAT_SECS="${PIDSTAT_SECS:-10}"
STRACE_SUMMARY_SECS="${STRACE_SUMMARY_SECS:-15}"
STRACE_FAIL_SECS="${STRACE_FAIL_SECS:-3}"
STRACE_DIR_SECS="${STRACE_DIR_SECS:-5}"
STRACE_READ_SECS="${STRACE_READ_SECS:-3}"
STRACE_NET_SECS="${STRACE_NET_SECS:-10}"
BPF_SAMPLE_SECS="${BPF_SAMPLE_SECS:-10}"
NET_SAMPLE_SECS="${NET_SAMPLE_SECS:-5}"

RUN_CPU=1
RUN_NET=1
for arg in "$@"; do
    case "$arg" in
        --cpu-only)
            RUN_CPU=1
            RUN_NET=0
            ;;
        --net-only)
            RUN_CPU=0
            RUN_NET=1
            ;;
        -h|--help)
            cat <<'EOF'
Usage: overhead-audit.sh [--cpu-only | --net-only]

Audits X3D Toggle daemon CPU/syscall/eBPF overhead and complements it with
client/server IPC, embedded HTTPS backend, Go remote web UI (x3d-toggle-web),
and Linux kernel network stack efficiency checks.

Environment overrides:
  PIDSTAT_SECS        (default 10)  Cgroup v2 + pidstat sampling window
  STRACE_SUMMARY_SECS (default 15)  Daemon general syscall summary window
  STRACE_FAIL_SECS    (default 3)   Failing file probe check window
  STRACE_DIR_SECS     (default 5)   Directory scan check window
  STRACE_READ_SECS    (default 3)   Per-read path & latency window
  STRACE_NET_SECS     (default 10)  Client/server/web network syscall window
  BPF_SAMPLE_SECS     (default 10)  Kernel eBPF runtime stats window
  NET_SAMPLE_SECS     (default 5)   Kernel softnet/TCP/softirq delta window
EOF
            exit 0
            ;;
        *)
            printf 'Unknown option: %s (use --help)\n' "$arg" >&2
            exit 1
            ;;
    esac
done

if [[ -t 1 && -z "${NO_COLOR:-}" && "${TERM:-}" != "dumb" ]]; then
    C_BOLD=$'\033[1m'
    C_CYAN=$'\033[36m'
    C_GREEN=$'\033[32m'
    C_YELLOW=$'\033[33m'
    C_RED=$'\033[31m'
    C_RESET=$'\033[0m'
else
    C_BOLD="" C_CYAN="" C_GREEN="" C_YELLOW="" C_RED="" C_RESET=""
fi

BPF_STATS_ACTIVE=0
cleanup() {
    if (( BPF_STATS_ACTIVE == 1 )); then
        sudo sysctl -qw kernel.bpf_stats_enabled=0 2>/dev/null || true
        BPF_STATS_ACTIVE=0
    fi
}
trap cleanup EXIT INT TERM

section() {
    printf '\n%s======================================================================%s\n' "$C_CYAN" "$C_RESET"
    printf '%s[%s] %s%s\n' "$C_BOLD" "$1" "$2" "$C_RESET"
    printf '%s======================================================================%s\n' "$C_CYAN" "$C_RESET"
}

info() {
    printf '%s[INFO]%s %s\n' "$C_CYAN" "$C_RESET" "$1"
}

pass() {
    printf '%s[PASS]%s %s\n' "$C_GREEN" "$C_RESET" "$1"
}

warn() {
    printf '%s[WARN]%s %s\n' "$C_YELLOW" "$C_RESET" "$1"
}

die() {
    printf '%s[ERR]%s %s\n' "$C_RED" "$C_RESET" "$1" >&2
    exit 1
}

run_timed() {
    local rc=0
    "$@" || rc=$?
    if (( rc != 0 && rc != 124 && rc != 130 )); then
        return "$rc"
    fi
    return 0
}

read_cpu_stat_file() {
    local stat_file="$1"
    local key val
    STAT_USAGE=0
    STAT_USER=0
    STAT_SYS=0
    while read -r key val; do
        case "$key" in
            usage_usec)  STAT_USAGE="$val" ;;
            user_usec)   STAT_USER="$val" ;;
            system_usec) STAT_SYS="$val" ;;
        esac
    done < "$stat_file"
}

print_cgroup_delta() {
    local label="$1" d_wall="$2" d_usage="$3" d_user="$4" d_sys="$5"
    printf '\nCgroup v2 cpu.stat delta (%s) over %d ms:\n' "$label" $(( d_wall / 1000 ))
    printf '  usage_usec  : %d us\n' "$d_usage"
    printf '  user_usec   : %d us\n' "$d_user"
    printf '  system_usec : %d us\n' "$d_sys"
    if (( d_wall > 0 )); then
        local pct_x100=$(( (d_usage * 10000) / d_wall ))
        printf '  1-thread CPU: %d.%02d%%\n' $(( pct_x100 / 100 )) $(( pct_x100 % 100 ))
    fi
    if (( d_usage > 0 )); then
        local sys_pct_x10=$(( (d_sys * 1000) / d_usage ))
        printf '  kernel share: %d.%d%%\n' $(( sys_pct_x10 / 10 )) $(( sys_pct_x10 % 10 ))
    fi
}

detect_gui_state() {
    local proc_dir pid comm arg0 name
    GUI_PIDS=()
    CLIENT_GUI_PIDS=()
    CLIENT_GUI_NAMES=()
    GUI_LIST=""
    for proc_dir in /proc/[0-9]*; do
        [[ -r "$proc_dir/comm" ]] || continue
        pid="${proc_dir#/proc/}"
        IFS= read -r comm < "$proc_dir/comm" || continue
        arg0=""
        if [[ -r "$proc_dir/cmdline" ]]; then
            IFS= read -r -d '' arg0 < "$proc_dir/cmdline" || true
        fi
        name="${arg0##*/}"
        [[ -n "$name" ]] || name="$comm"

        case "$name" in
            x3d-toggle-gui|x3d-toggle-gtk|x3d-toggle-gtk4|x3d-toggle-qt6|\
            x3d-toggle-ux|x3d-toggle-kdialog|x3d-toggle-zenity|\
            x3d-toggle-web|x3d-sni)
                GUI_PIDS+=("$pid")
                GUI_LIST+="${GUI_LIST:+, }${name} (PID ${pid})"
                if [[ "$name" != "x3d-toggle-web" ]]; then
                    CLIENT_GUI_PIDS+=("$pid")
                    CLIENT_GUI_NAMES+=("$name")
                fi
                continue
                ;;
        esac

        case "$comm" in
            x3d-toggle-gui|x3d-toggle-gtk|x3d-toggle-gtk4|x3d-toggle-qt6|\
            x3d-toggle-ux|x3d-toggle-kdia|x3d-toggle-zeni|\
            x3d-toggle-web|x3d-sni)
                GUI_PIDS+=("$pid")
                GUI_LIST+="${GUI_LIST:+, }${comm} (PID ${pid})"
                if [[ "$comm" != "x3d-toggle-web" ]]; then
                    CLIENT_GUI_PIDS+=("$pid")
                    CLIENT_GUI_NAMES+=("$comm")
                fi
                ;;
        esac
    done
    (( ${#GUI_PIDS[@]} > 0 ))
}

detect_web_servers() {
    WEB_PID=""
    WEB_LISTEN_ADDRS=""
    EMBEDDED_WEB_ACTIVE=0
    EMBEDDED_WEB_ADDRS=""

    local svc_pid
    svc_pid="$(systemctl show -p MainPID --value "$WEB_SERVICE" 2>/dev/null || true)"
    if [[ "$svc_pid" =~ ^[0-9]+$ ]] && (( svc_pid > 0 )); then
        WEB_PID="$svc_pid"
    else
        local proc_dir comm
        for proc_dir in /proc/[0-9]*; do
            [[ -r "$proc_dir/comm" ]] || continue
            IFS= read -r comm < "$proc_dir/comm" || continue
            if [[ "$comm" == "x3d-toggle-web" ]]; then
                WEB_PID="${proc_dir#/proc/}"
                break
            fi
        done
    fi

    if command -v ss >/dev/null 2>&1; then
        EMBEDDED_WEB_ADDRS="$(sudo ss -Htlpn 2>/dev/null | awk -v pid="pid=${DAEMON_PID}," 'index($0, pid) { printf "%s%s", (n++ ? ", " : ""), $4 }' || true)"
        if [[ -n "$EMBEDDED_WEB_ADDRS" ]]; then
            EMBEDDED_WEB_ACTIVE=1
        fi
        if [[ -n "$WEB_PID" ]]; then
            WEB_LISTEN_ADDRS="$(sudo ss -Htlpn 2>/dev/null | awk -v pid="pid=${WEB_PID}," 'index($0, pid) { printf "%s%s", (n++ ? ", " : ""), $4 }' || true)"
        fi
    fi
}

print_proc_net_footprint() {
    local label="$1" pid="$2"
    if [[ ! -d "/proc/${pid}" ]]; then
        return
    fi
    local sock_fds=0 total_fds=0 fd target
    while IFS= read -r fd; do
        (( ++total_fds ))
        target="$(sudo readlink "$fd" 2>/dev/null || true)"
        if [[ "$target" == socket:* ]]; then
            (( ++sock_fds ))
        fi
    done < <(sudo find "/proc/${pid}/fd" -mindepth 1 -maxdepth 1 2>/dev/null || true)

    local threads="?" rss="?" vcs="?" nvcs="?"
    if [[ -r "/proc/${pid}/status" ]]; then
        while IFS=$':\t ' read -r k v _; do
            case "$k" in
                Threads) threads="$v" ;;
                VmRSS)   rss="${v} kB" ;;
                voluntary_ctxt_switches)    vcs="$v" ;;
                nonvoluntary_ctxt_switches) nvcs="$v" ;;
            esac
        done < "/proc/${pid}/status"
    fi
    printf '  %-24s PID=%-7s FDs=%-4d Sockets=%-4d Threads=%-3s RSS=%-10s VolCS=%s NonVolCS=%s\n' \
        "$label" "$pid" "$total_fds" "$sock_fds" "$threads" "$rss" "$vcs" "$nvcs"
}

read_softnet_totals() {
    SOFTNET_PROC=0
    SOFTNET_DROP=0
    SOFTNET_SQUEEZE=0
    local c1 c2 c3 _
    while read -r c1 c2 c3 _; do
        SOFTNET_PROC=$(( SOFTNET_PROC + 16#$c1 ))
        SOFTNET_DROP=$(( SOFTNET_DROP + 16#$c2 ))
        SOFTNET_SQUEEZE=$(( SOFTNET_SQUEEZE + 16#$c3 ))
    done < /proc/net/softnet_stat
}

read_snmp_metric() {
    local file="$1" proto="$2" field="$3"
    awk -v p="${proto}:" -v f="$field" '
        $1 == p {
            if (!seen) {
                for (i = 2; i <= NF; i++) if ($i == f) col = i;
                seen = 1;
            } else if (col > 0) {
                print $col;
                exit;
            }
        }
    ' "$file"
}

read_softirq_total() {
    local name="$1"
    awk -v n="${name}:" '
        $1 == n {
            s = 0;
            for (i = 2; i <= NF; i++) s += $i;
            print s;
            exit;
        }
    ' /proc/softirqs
}

DAEMON_PID="$(systemctl show -p MainPID --value "$SERVICE" 2>/dev/null || true)"
if [[ ! "$DAEMON_PID" =~ ^[0-9]+$ ]] || (( DAEMON_PID == 0 )); then
    die "${SERVICE} is not running (MainPID=${DAEMON_PID:-none})."
fi

sudo -v

if detect_gui_state; then
    AUDIT_MODE="GUI OPEN (${GUI_LIST})"
else
    AUDIT_MODE="DAEMON ONLY (GUI Closed)"
fi
detect_web_servers

printf '%sX3D Toggle CPU & Network Stack Overhead Audit%s\n' "$C_BOLD" "$C_RESET"
printf '  Service  : %s (PID %s)\n' "$SERVICE" "$DAEMON_PID"
printf '  Kernel   : %s\n' "$(uname -r)"
printf '  Frontend : %s%s%s\n' "$C_GREEN" "$AUDIT_MODE" "$C_RESET"
if (( EMBEDDED_WEB_ACTIVE == 1 )); then
    printf '  Embedded : %sACTIVE (%s)%s\n' "$C_GREEN" "$EMBEDDED_WEB_ADDRS" "$C_RESET"
else
    printf '  Embedded : INACTIVE (SERVER_ENABLED=false or not listening)\n'
fi
if [[ -n "$WEB_PID" ]]; then
    printf '  Web UI   : %sACTIVE (x3d-toggle-web PID %s%s)%s\n' \
        "$C_GREEN" "$WEB_PID" "${WEB_LISTEN_ADDRS:+, ${WEB_LISTEN_ADDRS}}" "$C_RESET"
else
    printf '  Web UI   : INACTIVE (%s stopped)\n' "$WEB_SERVICE"
fi
printf '  Date     : %s\n' "$(date '+%Y-%m-%d %H:%M:%S %Z')"

if (( RUN_CPU == 1 )); then
    # -----------------------------------------------------------------------
    section "1/10" "Cgroup v2 Snapshot & CPU Accounting (${PIDSTAT_SECS}s Window)"
    # -----------------------------------------------------------------------
    if command -v systemd-cgtop >/dev/null 2>&1; then
        systemd-cgtop -b -n 2 -d 1 --cpu=percentage "$CGROUP_PATH"
        if [[ -n "$WEB_PID" && -r "$WEB_CGROUP_CPU_STAT" ]]; then
            printf '\n'
            systemd-cgtop -b -n 2 -d 1 --cpu=percentage "$WEB_CGROUP_PATH"
        fi
    else
        warn "systemd-cgtop not found; skipping cgroup top snapshot."
    fi

    CGROUP_STAT_OK=0
    if [[ -r "$CGROUP_CPU_STAT" ]]; then
        CGROUP_STAT_OK=1
        read_cpu_stat_file "$CGROUP_CPU_STAT"
        USAGE_START="$STAT_USAGE"
        USER_START="$STAT_USER"
        SYS_START="$STAT_SYS"
        WALL_START="$(date +%s%6N)"
    else
        warn "${CGROUP_CPU_STAT} not readable; skipping daemon microsecond delta."
    fi

    WEB_CGROUP_STAT_OK=0
    if [[ -n "$WEB_PID" && -r "$WEB_CGROUP_CPU_STAT" ]]; then
        WEB_CGROUP_STAT_OK=1
        read_cpu_stat_file "$WEB_CGROUP_CPU_STAT"
        WEB_USAGE_START="$STAT_USAGE"
        WEB_USER_START="$STAT_USER"
        WEB_SYS_START="$STAT_SYS"
    fi

    # -----------------------------------------------------------------------
    section "2/10" "Process CPU, Wakeups & Memory Faults (pidstat ${PIDSTAT_SECS}s)"
    # -----------------------------------------------------------------------
    if command -v pidstat >/dev/null 2>&1; then
        pidstat -u -w -r -C "x3d-toggle|x3d-sni" 1 "$PIDSTAT_SECS"
    else
        warn "pidstat not installed (package: sysstat); waiting ${PIDSTAT_SECS}s for cgroup delta."
        sleep "$PIDSTAT_SECS"
    fi

    WALL_END="$(date +%s%6N)"
    if (( CGROUP_STAT_OK == 1 )); then
        read_cpu_stat_file "$CGROUP_CPU_STAT"
        print_cgroup_delta "$SERVICE" \
            $(( WALL_END - WALL_START )) \
            $(( STAT_USAGE - USAGE_START )) \
            $(( STAT_USER - USER_START )) \
            $(( STAT_SYS - SYS_START ))
    fi
    if (( WEB_CGROUP_STAT_OK == 1 )); then
        read_cpu_stat_file "$WEB_CGROUP_CPU_STAT"
        print_cgroup_delta "$WEB_SERVICE" \
            $(( WALL_END - WALL_START )) \
            $(( STAT_USAGE - WEB_USAGE_START )) \
            $(( STAT_USER - WEB_USER_START )) \
            $(( STAT_SYS - WEB_SYS_START ))
    fi

    # -----------------------------------------------------------------------
    section "3/10" "Daemon Syscall Summary (strace -f -c, ${STRACE_SUMMARY_SECS}s)"
    # -----------------------------------------------------------------------
    if command -v strace >/dev/null 2>&1; then
        run_timed sudo timeout -s INT "$STRACE_SUMMARY_SECS" \
            strace -f -c -p "$DAEMON_PID"

        # -------------------------------------------------------------------
        section "4/10" "Check for Failing File Probes (strace -Z, ${STRACE_FAIL_SECS}s — 0 lines = PASS)"
        # -------------------------------------------------------------------
        run_timed sudo timeout -s INT "$STRACE_FAIL_SECS" \
            strace -f -Z -e trace=open,openat,access -p "$DAEMON_PID"

        # -------------------------------------------------------------------
        section "5/10" "Check for Directory Scans (getdents64, ${STRACE_DIR_SECS}s — 0 lines = PASS)"
        # -------------------------------------------------------------------
        run_timed sudo timeout -s INT "$STRACE_DIR_SECS" \
            strace -f -y -e trace=getdents64 -p "$DAEMON_PID"

        # -------------------------------------------------------------------
        section "6/10" "Per-Read Paths & Latency (strace -y -T, ${STRACE_READ_SECS}s)"
        # -------------------------------------------------------------------
        run_timed sudo timeout -s INT "$STRACE_READ_SECS" \
            strace -f -y -T -e trace=read -p "$DAEMON_PID"
    else
        warn "strace not installed; skipping syscall sections 3-6."
    fi

    # -----------------------------------------------------------------------
    section "7/10" "Kernel eBPF Hook Latency (bpftool, ${BPF_SAMPLE_SECS}s Sample)"
    # -----------------------------------------------------------------------
    if command -v bpftool >/dev/null 2>&1; then
        sudo sysctl -qw kernel.bpf_stats_enabled=1
        BPF_STATS_ACTIVE=1
        printf 'Sampling kernel BPF runtime counters for %ds...\n\n' "$BPF_SAMPLE_SECS"
        sleep "$BPF_SAMPLE_SECS"

        block=""
        found_bpf=0
        flush_block() {
            if [[ -n "$block" && ( "$block" == *x3d* || "$block" == *"(${DAEMON_PID})"* ) ]]; then
                printf '%s\n\n' "$block"
                found_bpf=1
            fi
        }
        while IFS= read -r line; do
            case "$line" in
                [0-9]*:*)
                    flush_block
                    block="$line"
                    ;;
                *)
                    block+=$'\n'"$line"
                    ;;
            esac
        done < <(sudo bpftool prog show)
        flush_block

        if (( found_bpf == 0 )); then
            printf 'No loaded x3d eBPF programs found (daemon may be in POLLING mode).\n'
        fi

        sudo sysctl -qw kernel.bpf_stats_enabled=0
        BPF_STATS_ACTIVE=0
    else
        warn "bpftool not installed; skipping eBPF runtime stats."
    fi
fi

if (( RUN_NET == 1 )); then
    # -----------------------------------------------------------------------
    section "8/10" "Client/Server IPC & Web Socket Inventory (ss UNIX + TCP)"
    # -----------------------------------------------------------------------
    printf 'Process FD, Socket & Context-Switch Footprint:\n'
    print_proc_net_footprint "x3d-toggle-runtime" "$DAEMON_PID"
    if [[ -n "$WEB_PID" ]]; then
        print_proc_net_footprint "x3d-toggle-web" "$WEB_PID"
    fi
    for i in "${!CLIENT_GUI_PIDS[@]}"; do
        print_proc_net_footprint "${CLIENT_GUI_NAMES[$i]}" "${CLIENT_GUI_PIDS[$i]}"
    done

    if command -v ss >/dev/null 2>&1; then
        printf '\nUNIX Domain IPC Sockets (%s):\n' "$IPC_SOCKET"
        unix_lines="$(sudo ss -Hxanp 2>/dev/null | grep -E "x3d-toggle\.ipc|pid=${DAEMON_PID}," || true)"
        if [[ -n "$unix_lines" ]]; then
            printf '%s\n' "$unix_lines"
        else
            warn "No active UNIX sockets matched ${IPC_SOCKET} or PID ${DAEMON_PID}."
        fi

        printf '\nEmbedded Runtime HTTPS Backend Sockets (PID %s):\n' "$DAEMON_PID"
        if (( EMBEDDED_WEB_ACTIVE == 1 )); then
            sudo ss -Htanpi 2>/dev/null | awk -v pid="pid=${DAEMON_PID}," '
                index($0, pid) { print; show=1; next }
                show && /^[[:space:]]/ { print; next }
                { show=0 }
            ' || true
        else
            info "Embedded runtime HTTPS server is inactive."
        fi

        printf '\nGo Remote Web UI Sockets (%s):\n' "$WEB_SERVICE"
        if [[ -n "$WEB_PID" ]]; then
            sudo ss -Htanpi 2>/dev/null | awk -v pid="pid=${WEB_PID}," '
                index($0, pid) { print; show=1; next }
                show && /^[[:space:]]/ { print; next }
                { show=0 }
            ' || true
        else
            info "Go remote web UI (${WEB_SERVICE}) is inactive."
        fi
    else
        warn "ss (iproute2) not installed; skipping socket queue inspection."
    fi

    # -----------------------------------------------------------------------
    section "9/10" "Client / Server / Web Network & IPC Syscall Audit (${STRACE_NET_SECS}s)"
    # -----------------------------------------------------------------------
    if command -v strace >/dev/null 2>&1; then
        printf '>> Server-side: x3d-toggle-runtime (PID %s — IPC + Embedded HTTPS)\n' "$DAEMON_PID"
        run_timed sudo timeout -s INT "$STRACE_NET_SECS" \
            strace -f -c -e trace=network,poll,ppoll,epoll_wait,epoll_pwait \
            -p "$DAEMON_PID"

        if [[ -n "$WEB_PID" ]]; then
            printf '\n>> Web Server: x3d-toggle-web (PID %s — Remote HTTPS/SSE Proxy)\n' "$WEB_PID"
            run_timed sudo timeout -s INT "$STRACE_NET_SECS" \
                strace -f -c -e trace=network,epoll_pwait,read,write \
                -p "$WEB_PID"
        else
            printf '\n'
            info "x3d-toggle-web inactive — skipping remote web UI syscall audit."
        fi

        if (( ${#CLIENT_GUI_PIDS[@]} > 0 )); then
            for i in "${!CLIENT_GUI_PIDS[@]}"; do
                printf '\n>> Client-side GUI: %s (PID %s — IPC/Socket Chatter)\n' \
                    "${CLIENT_GUI_NAMES[$i]}" "${CLIENT_GUI_PIDS[$i]}"
                run_timed sudo timeout -s INT "$STRACE_NET_SECS" \
                    strace -f -c -e trace=network,poll,ppoll,epoll_wait,epoll_pwait \
                    -p "${CLIENT_GUI_PIDS[$i]}"
            done
        else
            printf '\n'
            info "No active GUI client detected — skipping client-side IPC syscall audit."
        fi
    else
        warn "strace not installed; skipping network syscall audit."
    fi

    # -----------------------------------------------------------------------
    section "10/10" "Kernel Network Stack Health, Tunables & Softirq Delta (${NET_SAMPLE_SECS}s)"
    # -----------------------------------------------------------------------
    printf 'Active X3D-Managed Kernel Network Tunables:\n'
    for sysctl_key in \
        net.core.default_qdisc \
        net.ipv4.tcp_congestion_control \
        net.ipv4.tcp_fastopen \
        net.ipv4.tcp_slow_start_after_idle \
        net.ipv4.tcp_ecn \
        net.core.rmem_max \
        net.core.wmem_max \
        net.ipv4.tcp_rmem \
        net.ipv4.tcp_wmem \
        net.core.netdev_max_backlog \
        net.ipv4.tcp_max_syn_backlog \
        net.ipv4.conf.all.rp_filter \
        net.ipv4.conf.all.accept_source_route \
        net.ipv4.tcp_keepalive_time \
        net.ipv4.tcp_keepalive_intvl \
        net.ipv4.tcp_keepalive_probes; do
        val="$(sysctl -n "$sysctl_key" 2>/dev/null || printf 'N/A')"
        printf '  %-38s = %s\n' "$sysctl_key" "$val"
    done

    printf '\nSampling kernel network stack counters for %ds...\n' "$NET_SAMPLE_SECS"
    read_softnet_totals
    SN_PROC_0="$SOFTNET_PROC"
    SN_DROP_0="$SOFTNET_DROP"
    SN_SQZ_0="$SOFTNET_SQUEEZE"

    TCP_IN_0="$(read_snmp_metric /proc/net/snmp Tcp InSegs)"
    TCP_OUT_0="$(read_snmp_metric /proc/net/snmp Tcp OutSegs)"
    TCP_RET_0="$(read_snmp_metric /proc/net/snmp Tcp RetransSegs)"
    TCP_ERR_0="$(read_snmp_metric /proc/net/snmp Tcp InErrs)"
    TCP_RST_0="$(read_snmp_metric /proc/net/snmp Tcp EstabResets)"
    TCP_LOVF_0="$(read_snmp_metric /proc/net/netstat TcpExt ListenOverflows)"
    TCP_LDRP_0="$(read_snmp_metric /proc/net/netstat TcpExt ListenDrops)"
    TCP_TMO_0="$(read_snmp_metric /proc/net/netstat TcpExt TCPTimeouts)"
    SIRQ_RX_0="$(read_softirq_total NET_RX)"
    SIRQ_TX_0="$(read_softirq_total NET_TX)"

    sleep "$NET_SAMPLE_SECS"

    read_softnet_totals
    D_SN_PROC=$(( SOFTNET_PROC - SN_PROC_0 ))
    D_SN_DROP=$(( SOFTNET_DROP - SN_DROP_0 ))
    D_SN_SQZ=$(( SOFTNET_SQUEEZE - SN_SQZ_0 ))

    TCP_IN_1="$(read_snmp_metric /proc/net/snmp Tcp InSegs)"
    TCP_OUT_1="$(read_snmp_metric /proc/net/snmp Tcp OutSegs)"
    TCP_RET_1="$(read_snmp_metric /proc/net/snmp Tcp RetransSegs)"
    TCP_ERR_1="$(read_snmp_metric /proc/net/snmp Tcp InErrs)"
    TCP_RST_1="$(read_snmp_metric /proc/net/snmp Tcp EstabResets)"
    TCP_LOVF_1="$(read_snmp_metric /proc/net/netstat TcpExt ListenOverflows)"
    TCP_LDRP_1="$(read_snmp_metric /proc/net/netstat TcpExt ListenDrops)"
    TCP_TMO_1="$(read_snmp_metric /proc/net/netstat TcpExt TCPTimeouts)"
    SIRQ_RX_1="$(read_softirq_total NET_RX)"
    SIRQ_TX_1="$(read_softirq_total NET_TX)"

    D_TCP_IN=$(( ${TCP_IN_1:-0} - ${TCP_IN_0:-0} ))
    D_TCP_OUT=$(( ${TCP_OUT_1:-0} - ${TCP_OUT_0:-0} ))
    D_TCP_RET=$(( ${TCP_RET_1:-0} - ${TCP_RET_0:-0} ))
    D_TCP_ERR=$(( ${TCP_ERR_1:-0} - ${TCP_ERR_0:-0} ))
    D_TCP_RST=$(( ${TCP_RST_1:-0} - ${TCP_RST_0:-0} ))
    D_TCP_LOVF=$(( ${TCP_LOVF_1:-0} - ${TCP_LOVF_0:-0} ))
    D_TCP_LDRP=$(( ${TCP_LDRP_1:-0} - ${TCP_LDRP_0:-0} ))
    D_TCP_TMO=$(( ${TCP_TMO_1:-0} - ${TCP_TMO_0:-0} ))
    D_SIRQ_RX=$(( ${SIRQ_RX_1:-0} - ${SIRQ_RX_0:-0} ))
    D_SIRQ_TX=$(( ${SIRQ_TX_1:-0} - ${SIRQ_TX_0:-0} ))

    printf '\nKernel Network Stack Delta (%ds):\n' "$NET_SAMPLE_SECS"
    printf '  softnet_stat : processed=%d  dropped=%d  time_squeeze=%d\n' \
        "$D_SN_PROC" "$D_SN_DROP" "$D_SN_SQZ"
    printf '  softirqs     : NET_RX=%d  NET_TX=%d\n' "$D_SIRQ_RX" "$D_SIRQ_TX"
    printf '  TCP segments : InSegs=%d  OutSegs=%d  RetransSegs=%d  InErrs=%d  EstabResets=%d\n' \
        "$D_TCP_IN" "$D_TCP_OUT" "$D_TCP_RET" "$D_TCP_ERR" "$D_TCP_RST"
    printf '  TCP backlog  : ListenOverflows=%d  ListenDrops=%d  TCPTimeouts=%d\n' \
        "$D_TCP_LOVF" "$D_TCP_LDRP" "$D_TCP_TMO"

    if (( D_SN_DROP == 0 && D_SN_SQZ == 0 && D_TCP_LOVF == 0 && D_TCP_LDRP == 0 )); then
        pass "Zero softnet drops, zero NAPI time_squeeze, and zero TCP listen drops."
    else
        warn "Non-zero softnet/listen pressure detected (drop=${D_SN_DROP}, squeeze=${D_SN_SQZ}, listen_ovf=${D_TCP_LOVF}, listen_drop=${D_TCP_LDRP})."
    fi
fi

printf '\n%s[DONE]%s Audit complete (%s).\n' "$C_GREEN" "$C_RESET" "$AUDIT_MODE"
