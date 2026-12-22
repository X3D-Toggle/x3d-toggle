# ROADMAP.md

## AMD X3D V-Cache Technology Optimizer

### Toggle Control - Community Edition

#### Codebase uses freestanding internal `libc` (`include/libc.h` + `src/core/libc.c`; refer to `ARCHITECTURE.md`)

- [x] **Core Libraries for X3D Utility**
  - [x] Populate with build/make/install files (`Makefile`, `setup.sh`, `packaging/PKGBUILD`)
  - [x] Provide Mode Setting (`cache`, `frequency`, `dual`, `swap`, `default`, `auto`, `reset`, `--no-irq`)
  - [x] Set Elevated Permissions/Privileges (Polkit, `sysusers.conf`, `tmpfiles.conf`, udev `sysfs.rules`)
  - [x] Create matrix of CLI configurable options that is agnostic to front-ends
  - [x] Per-Process Workload Policy Engine & Runner (`x3d-toggle run` / `x3d-toggle-run` with `gaming`, `unrestricted`, `frequency`, `workstation` profiles)

- [x] **Runtime Service for Automation**
  - [x] Polling for Game/LLM loads
  - [x] Game List (`games.conf`)
  - [x] eBPF for deterministic detection at kernel level
    - [x] Ring buffer for kernel communication
    - [x] `sched_process_exec` tracepoint probe
    - [x] Depends on `libbpf`, `clang`, and `llvm`
  - [x] Unix Domain Socket (`/run/x3d-toggle/x3d-toggle.ipc`)
    - [x] IPC Robustness
    - [x] POSIX Signal Handling
  - [x] Hysteresis Logic options
  - [x] Ensure runtime service suspends itself until user resumes it if mode is manually set while runtime service is running
  - [x] Versioning handshake
  - [x] Allow CLI to "attach" to the runtime service and see live events showing CPU load changes and real-time eBPF triggers (`x3d-toggle monitor`)
  - [x] Fail-safe fallback if runtime service errors

- [x] Run Valgrind and smoke test/linter/trial by fire
- [x] Add options for setting CPU Affinity (`sched_setaffinity`), scheduler class (`sched_setscheduler`), niceness (`setpriority`), and I/O priority (`ioprio_set`)
- [x] Add pure-AMD (`amdgpu`) GPU IRQ CCD-mask steering (`cache` -> frequency CCD mask, non-cache / `--no-irq` -> full mask) and inline `status`/`irq-status` audit (`GPU IRQs` + `irqbalance`)
- [x] Zero-D-Bus service conflict detection (`irqbalance`, `ananicy-cpp`, `gamemoded` non-zero `renice`) across runtime IPC, CLI `status`, and GTK4/Qt6 banners & inline badges
- [x] Zero-D-Bus `sched_ext` detection, full/partial mode discrimination, BORE sysctl write-safety & watchdog fallback recovery, and GUI-only external SCX manager launcher (`scx-manager` / `cachyos-kernel-manager`)
- [x] Clean non-TTY/piped/`NO_COLOR`/`TERM=dumb` CLI output hygiene (`xui_use_color` / `xui_use_emoji` ASCII fallbacks)
- [x] Clang/LLVM check (`clang-tidy`), `cppcheck`, `shellcheck`

- [x] **Graphical UX**
  - [x] GTK4 / libadwaita Native Desktop Dashboard (`x3d-toggle-gtk4`, co-installable with Qt6)
  - [x] Qt6 / Plasma Native Desktop Dashboard (`x3d-toggle-qt6` with shared cards, `SweepButton`, 7-mode `telemetry_visual` visualizer, and full GTK4 visual parity)
  - [x] Integrated **Y-Cruncher** Benchmark & Stress Page (2×2 telemetry metric tiles, collapsible Raw Output Log, CCD/core pinning, `.cfg` export/import, maximized card expansion)
  - [x] Persistent multi-column **Card Behavior** & title-bar drag-and-drop **Card Repositioning** (including empty-column placement persisted in `card-layout.conf`) across GTK4 and Qt6
  - [x] KDialog (`x3d-toggle-kdialog` with restored v1.2 animal iconography & unified `x3d-toggle-hero` icon) and native GTK4/Libadwaita Zenity (`x3d-toggle-zenity`)
  - [x] WebUI (Go `//go:embed` HTTPS remote UI + embedded runtime HTTPS/SSE backend)
  - [x] Native SNI (`x3d-sni` + live XDG **Autostart** sync & Freedesktop `-symbolic` icons) & optional KDE Plasma 6 Plasmoid (`x3d-toggle-plasmoid`)

- [x] **Documentation**
  - [x] Update all documentation
  - [x] `README.md`, `ARCHITECTURE.md`, `LAYOUT.md`, and manpage (`x3d-toggle.1` / `x3d-toggle.1.md`) reflect all features/options available in v2.2.0
  - [x] `CHANGELOG.md` reflects v2.2.0 additions and refinements
  - [x] Legal framework is laid down (`LICENSE`, `DISCLAIMER`, `CODE_OF_CONDUCT.md`, `CONTRIBUTING.md`)

- [x] **Developer Mode Environment Options & Documentation (`INSTALL_DEV=1` / `make install-dev`)**
  - [x] Logger — stdout / live journal format (`debug.sh`, `extras/toolsets/diagnostics.c`, `extras/dev/dev-diagnostics.c`)
  - [x] Timer — measure switching latency
  - [x] Mock workload / stress script (`x3d-toggle stress`)
  - [x] Hardware `Dry Run` mode

- [x] **AMD AOD (`amd-wmi-aod`) Integration** *(GUID `95F20B61-3D44-41F8-87E1-03CBF94C4E8F`)*
  - [x] Detect `/sys/bus/wmi/devices/95F20B61-3D44-41F8-87E1-03CBF94C4E8F*` and probe optional firmware-supported attributes
  - [x] Cache `mem_clock` (`MHz`), `smt_enable` (`0`/`1`), and `*_limit_{min,max,step}` in `x3d-toggle-runtime` on startup (avoid per-tick WMI/SMI calls) and expose via IPC
  - [x] Wire `ppt_limit` (`uW`, W × 1,000,000), `tdc_limit` (`mA`), `edc_limit` (`mA`), and firmware `smt_enable` (`0`/`1`) via IPC/GUI with reboot-required indicator (replaces legacy `cppc_tdp` stub)
  - [x] Provision root-only AOD sysfs nodes for `x3d-toggle` group via `tmpfiles.conf`, udev `sysfs.rules` (`DRIVER=="amd-wmi-aod"`), and `ReadWritePaths=-/sys/bus/wmi/devices` in `x3d-toggle.service`

**Copyright ©️ 2026 Pyrotiger - License: GPLv3**
