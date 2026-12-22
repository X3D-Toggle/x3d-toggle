# NAME
x3d-toggle - AMD X3D V-Cache Technology Optimizer CLI

# SYNOPSIS
x3d-toggle
x3d-toggle [COMMAND | MODE | ALIAS] [ARGS...]
x3d-toggle run [--profile gaming|unrestricted|frequency|workstation] [--global] [--no-irq] [--] <COMMAND> [ARGS...]
x3d-toggle-run [--profile gaming|unrestricted|frequency|workstation] [--global] [--no-irq] [--] <COMMAND> [ARGS...]

# DESCRIPTION
`x3d-toggle` is the frontend for the AMD X3D V-Cache Technology Optimizer (v2.2.0). Invoking `x3d-toggle` with no arguments launches the installed desktop dashboard (`x3d-toggle-gui` — GTK4/libadwaita or Qt6/Plasma) when available, or opens this manual page on headless systems. Passing a subcommand interacts directly with the freestanding internal-`libc` C backend and IPC runtime service (`x3d-toggle-runtime`).

Supports asymmetric dual-CCD processors (Ryzen 9 9950X3D, 9900X3D, 7950X3D, 7900X3D), symmetric Dual 3D V-Cache processors (Ryzen 9 9950X3D2), and single-CCD X3D processors (Ryzen 7 9850X3D, 9800X3D, 7800X3D) across Linux kernels 6.13 through 7.3+. Installation and runtime strictly require an AMD Ryzen 3D V-Cache topology (`amd_x3d_vcache`).

This CLI follows a strict Model-View-Controller (MVC) architecture and acts as an unprivileged IPC client so graphical, web, and scripted frontends can wrap its structured commands without duplicating hardware logic.

# MODES (STATE CONTROL)
The following arguments directly alter the hardware state or runtime behavior. Passing a manual mode automatically suspends `x3d-toggle-runtime` to prevent race conditions.

When `IRQ_ENABLE=1` and `IRQ_GPU=1`, switching into `cache` steers AMD (`amdgpu`) GPU IRQs across the full frequency CCD mask (`ccd_freq_mask`), while switching into `frequency`, `dual`, `default`, `auto`, or `reset` restores the full CPU IRQ mask (`0-(N-1)`). Append `--no-irq` to `cache`, `frequency`, `dual`, or `swap` to opt out of GPU IRQ steering and restore the full CPU mask.

### auto
Hard Reset: Restores native CPPC states, restores full GPU IRQ mask, removes any persistent autostart rules, and terminates the current runtime session.

### cache [--no-irq]
Force CCD0 (Rabbit 🐇): Prioritizes the CCD with the 3D V-Cache to minimize latency and maximize gaming performance. Steers `amdgpu` IRQs to the frequency CCD unless `--no-irq` is specified.

### frequency [--no-irq]
Force CCD1 (Cheetah 🐆): Prioritizes the CCD with higher clock speeds for raw compute and background tasks, restoring the full CPU mask for `amdgpu` IRQs.

### dual [--no-irq]
Unpark All (Bear 🐻): Maximizes throughput across both CCDs simultaneously and restores the full CPU mask for `amdgpu` IRQs.

### swap [--no-irq]
Invert Priority (Chameleon 🦎): Dynamically flips preferred core tags.

### default
Soft Reset (Moose 🫎): Restores the default runtime configuration (polling rate, load thresholds) and full GPU IRQ mask, leaving CPPC hardware states untouched.

### reset
Restore/Reprobe (Elephant 🐘): Syncs the current configuration with the hardware state and resumes/reloads the autonomous state loop.

# PER-PROCESS POLICY LAUNCHER (`run` / `x3d-toggle-run`)
Launch a process tree with deterministic per-process CPU affinity (`sched_setaffinity`), scheduler class (`sched_setscheduler`), niceness (`setpriority`), and I/O priority (`ioprio_set`) without forcing a global mode switch. This allows concurrent workloads on opposite CCDs (for example, a game on the V-Cache CCD alongside a build or stream encoder on the frequency CCD).

### run [--profile <name>] [--global] [--no-irq] [--] <command> [args...]
Available profiles (also accepted by standalone `x3d-toggle-run`):

* **gaming** *(alias: `cache`)*: Pins to V-Cache CCD, `SCHED_OTHER`, `nice -5`, `BE/0` I/O priority.
* **unrestricted**: No CPU affinity pinning (all cores free), `SCHED_OTHER`, `nice -1`, `BE/0` I/O priority.
* **frequency** *(alias: `performance`)*: Pins to Frequency CCD, `SCHED_OTHER`, `nice 0`, `BE/0` I/O priority.
* **workstation**: Pins to Frequency CCD, `SCHED_BATCH`, `nice +5`, `BE/4` I/O priority.

If `--profile` is omitted, `x3d-toggle` checks configured `[PROCESS_RULES]` for the command basename and defaults to `gaming`. Pass `--global` to also request the corresponding global mode over IPC, and `--no-irq` to forward `--no-irq` with the global mode request.

# SERVICE CONTROLS
### start
Hard Wake (Sonic 🦔): Registers `x3d-toggle.service` for persistent autostart and initializes the management session.

### enable
Soft Wake (Elk 🫎): Starts `x3d-toggle.service` for the current session only without modifying persistent autostart registration.

### wake
Poke (Rooster 🐓): Refreshes the internal state loop via IPC to active status.

### sleep
Firm Sleep (Koala 🐨): Safely suspends the runtime logic loop so manual overrides persist.

### stop
Terminate (Loris 🐒): Gracefully stops the runtime service process.

### disable
Unregister (Sloth 🦥): Stops the runtime service and removes all persistent autostart rules.

### boot-enable 0|1
Enable or disable persistent boot autostart for `x3d-toggle.service` through systemd.

# CONFIGURATION & RULESETS
### interval <seconds>
Polling Rate (Tick ⏱️): Adjust the runtime evaluation loop frequency.

### threshold <%>
Compute Load: Adjust the background compute detection threshold.

### fallback <mode>
Baseline State (Anchor ⚓): Hardware state used when no triggers are active.

### detection <0-2>
Set `DETECTION_LEVEL` (`0` = Off, `1` = Strict Steam/GameMode, `2` = Loose). The active detector remains exclusively eBPF or polling.

### ebpf
Prefer the embedded zero-latency eBPF tracker. If initialization fails, the runtime service destroys all partial BPF state and reports the exact polling fallback reason while using polling exclusively (Alias: `bpf`).

### polling
Polling Mode: Disable eBPF and use `/proc` polling exclusively until eBPF is explicitly selected again.

### sync
Persist (Commit 💾): Flush the current session configuration to persistent storage.

### update
Rebuild `/etc/x3d-toggle.d` generated runtime state from edited `settings.conf` and `games.conf`.

### add <executable>
Watch: Append an executable to the detection trigger list.

### remove <executable>
Ignore: Strip an executable from the detection trigger list.

### list
View: Output the active monitored processes.

### server <url:port>
Configure the dashboard server address and port (default: `localhost:2997`).

### framework [args...]
Orchestration: Invoke `/usr/lib/x3d-toggle/framework/framework.sh` with the supplied scaffolding arguments.

### profile list|save|load|delete|overwrite|backup|purge [name]
Manage atomic named runtime/profile snapshots under `/etc/x3d-toggle.d/profiles/`. Profiles contain only allowlisted config keys and bounded process rules.

### process-rule list|add|remove [process] [cache|frequency]
Persist a bounded process-to-cgroup routing rule. Process and route values are enumerated identifiers; paths and shell expressions are rejected.

### net-preset stock|balanced|throughput
Apply a fixed transactional network policy (`1g` aliases `balanced`; `2.5g` aliases `throughput`). Any partial failure rolls back all changed values.

### aspm default|performance|powersave|powersupersave
Apply and verify a fixed PCIe ASPM policy.

### dma-latency 0|1
Release or hold one runtime-owned `/dev/cpu_dma_latency` zero-latency guard.

### advanced get <key> | set <key> <value> | networking --apply
Read or apply allowlisted advanced kernel and networking sysctl tunables via IPC (`ADVANCED_GET`, `ADVANCED_SET`, `NETWORKING_APPLY`). While full-switch `sched_ext` is active, fair-class BORE sysctl writes are bypassed while preserving saved config values.

### emergency OVERRIDE
After additional hardware/kernel authorization, restore default policy and wipe named profiles and active process rules. The explicit `OVERRIDE` token is required.

# CPPC & POWER SCALING
### perf
Set Energy Performance Preference (EPP) via IPC to Maximum Performance (`performance` / `0x0`).

### bal
Set EPP via IPC to Balanced Performance (`balance_performance`).

### eco
Set EPP via IPC to Balanced Power (`balance_power`).

### power
Set EPP via IPC to Minimum Power (`power` / `0xff`).

### epp <ccd> <value>
Apply a per-CCD Energy Performance Preference via IPC (`SET_EPP_CCD`).

### cppc-mode <mode>
Shift the `amd_pstate` operational mode via IPC (`SET_PSTATE`).

### cppc-target <0-255>
Apply a desired CPPC performance target via IPC (`SET_CPPC`).

### governor <policy>
Shift the CPU frequency scaling governor via IPC (`SET_GOVERNOR`).

### prefcore <on|off>
Toggle `amd_pstate` `highest_perf` preferred-core hints via IPC (`SET_PREFCORE`).

### dynamic-epp 0|1
Enable or disable the supported `amd_pstate` dynamic-EPP control.

### floor-frequency all|<cpu> <khz>
Apply and verify one or all supported `amd_pstate_floor_freq` values. Per-core writes are all-or-nothing.

# SCHEDULER & IRQ AFFINITY
### sched-gaming
Apply the gaming scheduler profile via IPC (3 ms CFS bandwidth slice + tighter BORE burst penalty/shift). Automatically bypassed without error while a full-switch `sched_ext` scheduler is active.

### sched-balanced
Restore the balanced scheduler profile via IPC (5 ms CFS bandwidth slice + default BORE burst penalty/shift). Automatically bypassed without error while a full-switch `sched_ext` scheduler is active.

### irq-bind
Apply configured GPU and peripheral IRQ bindings from `settings.conf` via IPC (`IRQ_BIND`).

### irq-reset
Teardown active IRQ bindings and restore `irqbalance` via IPC (`IRQ_RESET`).

### irq-status
Display the live IRQ vector affinity map for AMD GPU (`amdgpu`) and configured peripherals, plus the current `GPU IRQ Steering` verdict and zero-D-Bus `irqbalance` status.

### irq-udev
Regenerate the `99-x3d-irq.rules` udev ruleset via IPC (`IRQ_UDEV`).

### irq-watch
Enable persistent IRQ watch re-assertion (`SET_CONFIG IRQ_WATCH 1`).

# MONITORING, LOGGING & DIAGNOSTICS
### status [--json|--porcelain]
Echo Snapshot (Hawk 🦅): Outputs current service state, IPC connections, active hardware topology, live `sched_ext` host scheduler line when active (`Host Scheduler: sched_ext (<ops>) [BORE Bypassed]` in full-switch mode, or `sched_ext (<ops>, Partial) [BORE Active for Fair Class]` in partial mode), inline AMD GPU IRQ steering verdict (`FULL MASK`, `FREQUENCY CCD`, `CACHE CCD`, `CUSTOM / MIXED`, or `NO GPU IRQS`), and zero-D-Bus service conflict warnings (`IRQ Balance`, `Ananicy-CPP`, and `GameMode Renice` when `gamemoded` is active with `renice > 0`). Use `--json` for one JSON object (including `gpu_irq_steering`, `irqbalance`, `irqbalance_active`, `ananicy_cpp_active`, `gamemode_renice_active`, `sched_ext_supported`, `sched_ext_active`, `sched_ext_partial`, and `sched_ext_ops`) or `--porcelain` for `key=value` records. Redirected/non-TTY output defaults to porcelain, suppresses ANSI escape sequences and emoji glyphs (also honoring `NO_COLOR` and `TERM=dumb`), and never invokes the interactive dialog.

### watch [--json|--porcelain]
Subscribe to bounded runtime status events over the Unix socket. The client uses `poll(POLLIN)` and exits cleanly on `SIGINT` or `SIGTERM`.

### dialog [--loop]
Dynamic Monitor (Alias: `monitor`): Opens a pop-out live status terminal window (or streams inline with `--loop`).

### owl
Self-Contained Dashboard: Conditionally starts/monitors the runtime status view.

### debug
MVC Observer: Launch the real-time runtime service and eBPF event observer (requires the optional `x3d-toggle-dev` package).

### linter [args...]
Developer Audit: Run project-wide static and dynamic analysis scans (`clang-tidy`, `cppcheck`, `shellcheck`, `valgrind`; requires the optional `x3d-toggle-dev` package).

### latency-timer 0|1
Enable or disable monotonic timing of verified hardware mode switches.

### switch-latency
Print the last successful mode-switch duration, sample count, and result.

### dry-run <fixed-target>
Validate one enumerated target and print its affected resources without opening hardware, launching a process, or performing a write.

### rotate-log | rotate-audit | rotate-all | trim
Truncate, compress, and enforce retention policies on standard logs (`rotate-log`), diagnostic audits (`rotate-audit`), or all project logs (`rotate-all`, `trim`).

### journal-log -rotate | journal-audit -rotate | journal-coredump -rotate | journal-all -rotate
Trigger targeted journal rotation for project activity logs, diagnostic audits, service coredumps, or all logs.

### journal-archive
Archive current diagnostic session logs and audits into a compressed `.gz` bundle.

### journal-dump [editor]
Analyze service coredumps via `coredumpctl` and optionally open the report in `[editor]`.

# SYSTEM, DESKTOP & UTILITIES
### ux
Advanced UX (Alias: `desktop`): Launch the configured native desktop UX (`x3d-toggle-gtk4` or `x3d-toggle-qt6`, chosen via `DEFAULT_UX` with automatic fallback if only one is installed). Bare `x3d-toggle` launches `-ux` by default (or `-gui` when configured in Extras / Simple GUI), and falls back to the built-in XUI `-status` dashboard when no UI package or graphical display is available.

### gui
Simple GUI: Launch the configured lightweight dialog control panel (`x3d-toggle-kdialog` or `x3d-toggle-zenity`, chosen via `DEFAULT_GUI` with automatic fallback if only one is installed).

### kdialog
Simple GUI: Launch the interactive KDE KDialog Control Panel (`x3d-toggle-kdialog`, when installed with `x3d-toggle-qt6`).

### zenity
Simple GUI: Launch the native GTK4/Libadwaita Zenity Control Panel (`x3d-toggle-zenity`, installed with `x3d-toggle-gtk4`) using unified `hero.png` iconography and direct `X3D/2` runtime IPC. Also supports bounded companion helper mode when invoked with `<terminal|text|message>` arguments.

### stress-cpu [-i <seconds>]
Compute Load: Generate a mock multi-core compute load for testing threshold triggers and CCD switching (optional `-i <seconds>` duration).

### insults
The Great Book of Insults (Bible 📖): View all humorous CLI failure messages.

### -h, --help, -help, --h, help, h, manual, book, instructions
Show the standard CLI help message and command summary.

# ALIASES
Thematic and shorthand aliases map directly to standard commands:

* `sonic`       -> `start`
* `elk`         -> `enable`
* `rooster`     -> `wake`
* `pause`       -> `sleep`
* `koala`       -> `sleep`
* `loris`       -> `stop`
* `sloth`       -> `disable`
* `rabbit`      -> `cache`
* `cheetah`     -> `frequency`
* `bear`        -> `dual`
* `chameleon`   -> `swap`
* `moose`       -> `default`
* `elephant`    -> `reset`
* `tick`        -> `interval`
* `anchor`      -> `fallback`
* `commit`      -> `sync`
* `bpf`         -> `ebpf`
* `monitor`     -> `dialog`
* `hawk`        -> `status`
* `desktop`     -> `gui`
* `bible`       -> `insults`
* `h`, `manual`, `book`, `instructions` -> `--help`

# XUI ICONOGRAPHY
`x3d-toggle` uses a standardized symbol system (XUI) to report states (automatically falling back to plain ASCII tags `[OK]`, `[ERR]`, `[WARN]`, `[INFO]` when piped/non-TTY, `NO_COLOR` is set, or `TERM=dumb`):

* 🐇  Rabbit    -> Cache Optimized (CCD0)
* 🐆  Cheetah   -> Frequency Optimized (CCD1)
* ♊  Dualize   -> All CCDs Active
* 🦅  Boost     -> Turbo/Boost Enabled
* ✅  Alright   -> Success / Active
* ❌  X-Out     -> Error / Disabled
* ⚠️  Warn      -> Potential Issue

# GUI INTEGRATION / API MAPPING
`x3d-toggle` is an unprivileged CLI client. Frontends should use `fork`/`execve` (never a shell command) and consume the structured status/watch formats.

1. Reading State (For UI initialization and polling):
   Command: `x3d-toggle status --json`
   Returns a clean JSON object with active modes, conflict booleans, `sched_ext` state, and runtime service status.

2. Setting Manual State:
   Command: `x3d-toggle cache` or `x3d-toggle frequency`
   Action: Sends an allowlisted IPC request. The runtime service validates the command, origin PID/UID, dangerous-command Polkit action, and fixed target before writing.

Exit Codes:
   0 : Success
   1 : General failure (Invalid argument or Permission denied)

# FILES
### /etc/x3d-toggle.d/cards.d/*.conf
System declarative GUI cards. The exact accepted keys, bindings, precedence, and security rules are documented in `/usr/share/doc/x3d-toggle/CUSTOM_CARDS.md` and `docs/CUSTOM_CARDS.md`.

### $XDG_CONFIG_HOME/x3d-toggle/cards.d/*.conf
Per-user card overrides. User cards may replace a system custom card with the same custom ID, but never replace a built-in card.

### $XDG_CONFIG_HOME/x3d-toggle/card-layout.conf
Per-user GUI card column layout and drag-and-drop **Card Repositioning** persistence shared by GTK4 and Qt6.

### $XDG_CONFIG_HOME/x3d-toggle/sni.conf
Per-user StatusNotifierItem popover theme preference (`[sni]` `theme_mode = "system"` or `"user"`), synchronized with `DESKTOP_SET SNI_THEME_MODE`.

### $XDG_CONFIG_HOME/autostart/x3d-toggle-sni.desktop
Per-user XDG autostart desktop entry toggled and synchronized by the SNI **Autostart** control across Qt6, GTK4, and Plasma 6 Plasmoid.

### $XDG_RUNTIME_DIR/x3d-toggle/plasmoid.lock
Atomic `flock(2)` collision guard held by the optional KDE Plasma 6 Plasmoid (`org.x3dtoggle.plasmoid`) so standalone Qt6/GTK4 SNI trays suppress duplicate icons without D-Bus.

### $XDG_STATE_HOME/x3d-toggle/{logs,audits,coredumps}
Per-user diagnostic logs, shell traces, linter audits, and coredump reports written by unprivileged CLI/tool invocations so `/var/log/x3d-toggle/` remains cleanly owned by `x3d-toggle:x3d-toggle`.

### /etc/x3d-toggle.d/settings.conf
Main system-wide default configuration file for runtime heuristics.

### /etc/x3d-toggle.d/
System configuration directory containing persistent overrides (`settings.conf`, `games.conf`, `irq.conf`, `networking.conf`, `advanced.conf`, `runtime.conf`, `profiles/`, and `cards.d/`).

### /etc/x3d-toggle.d/games.conf
Built-in and user-defined game trigger lists for runtime detection (`[GAMES_SYS]` / `[GAMES_USR]`, preserved across package updates).

### /var/log/x3d-toggle/{logs,audits,coredumps}
System runtime logs, root-invoked audits, and coredumps owned by `x3d-toggle:x3d-toggle` (`2775` directories, `0664` files).

### /usr/share/doc/x3d-toggle/CUSTOM_CARDS.md
Authoritative custom-card INI and security reference.

### /sys/devices/platform/AMDI*/amd_x3d_mode
The kernel sysfs node accessed by the backend.

### /sys/kernel/sched_ext/{state,enable_seq,root/ops}
Read-only Linux `sched_ext` sysfs nodes inspected by the runtime and CLI (alongside `/proc/self/sched`) for zero-D-Bus `sched_ext` detection and BORE sysctl write-safety gating.

# THIRD-PARTY NOTICE (Y-CRUNCHER)
`y-cruncher` is developed and copyrighted by Alexander J. Yee (http://www.numberworld.org/y-cruncher/) and is used under its applicable licensing terms. `x3d-toggle` does not bundle, modify, or redistribute the `y-cruncher` binary; users supply and install their own licensed copy externally (Supported Version: `v0.8.7`). By invoking `y-cruncher` through `x3d-toggle`, the user assumes all responsibility for compliance with `y-cruncher`'s license terms and indemnifies X3D-Toggle and its authors/contributors from any liability, damages, hardware instability, or third-party claims arising from its execution or stress testing.

# AUTHOR
Pyrotiger (Copyright © 2026)
