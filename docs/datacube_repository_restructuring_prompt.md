# Task: Restructure `x3d-toggle` & Complete Phase 6 Backend/Frontend Integration

Refactor `x3d-toggle` (GitHub repository and project tree renamed from `X3D-Toggle-Main` / `x3d-toggle-main` to `X3D-Toggle` / `x3d-toggle`) from its completed Phase 3 vertical-slice state into the finalized MVC repository tree below: preload XUI directly into the base CLI install (`x3d-toggle`), keep the developer environment (`x3d-toggle-dev`) strictly optional, package GTK4 (with Zenity support) and Qt6 (with native Plasma 6 & KDialog support) as mutually exclusive optional GUI expansion packages, isolate `src/frontend/gtk4/` behind a strict pure-C opaque facade (`src/frontend/gtk4/api/`), hoist shared frontend state/cards/buttons + user drop-in cards into `src/frontend/common/`, add headless server CLI capabilities, audit and scrub all vestigial `-main` references across the entire codebase in favor of `x3d-toggle` (preserving `pkg_base` parameterization in Makefiles), and cleanly factor and de-stub all remaining Phase 6 features (`network.c`, `profiles.c`, hysteresis, `dynamic_epp`/`floor_freq`, ASPM/`cpu_dma_latency`, diagnostics, `--pin-desktop`, and the native Plasma 6 Plasmoid/SNI & KDialog support). Once all code is wired, generate authoritative user documentation (`docs/CUSTOM_CARDS.md`) explaining how end users can author, validate, and install custom drop-in cards.

## 0. Token-Budget Discipline & Completed Phase 3 Baseline (READ FIRST)

**Do NOT waste tokens auditing, refactoring, or rewriting already-completed Phase 3 work.** Follow these execution rules strictly:

1. **One Phase Per Pass (Hard Stop Before Phase 11):** Execute **only one numbered phase** from Section 5 at a time. Touch **only** the directories listed in that phase's `Scope`—do not read unrelated subtrees (e.g., never open `src/frontend/gtk4/`, `qt6/`, or `webserver/` during core/IPC phases). Stop after the phase verification gate passes and report a brief summary before moving on. **Do NOT execute Phase 11** during the restructure—stop after Phase 10 and wait for explicit manual verification and sign-off from the user.

2. **Repository Rename & `pkg_base` Convention (Global Invariant):** The GitHub repository and local project tree have been renamed to `X3D-Toggle` / `x3d-toggle` (no `-main` suffix). Preserve the `pkg_base` variable in `Makefile` and related makefiles rather than hardcoding project/package names, and scrub **all** vestigial `x3d-toggle-main` / `X3D-Toggle-Main` references across source files, scripts, URLs, tarball/archive extraction paths, `PKGBUILD`, configs, and documentation, switching them to `x3d-toggle` (or `$(pkg_base)` / `$pkgbase` where parameterized).

3. **Move Verbatim (`git mv`), Do Not Rewrite:** The following Phase 3 work is already hardened and verified—preserve its logic verbatim when moving:

   * **Backend hardening:** `aod.c` (dynamic `*_min`/`*_max`, fail-closed knobs, write-only `ppt`/`tdc`/`edc`, 2-phase atomic `aod_apply_limits()`, step alignment, cached `hwmon`, RAPL `dt < 0.1` fix, granular `errno`), `irq.c` (`[X3D-40]` MSI-X `EIO`/`EINVAL`, `CAP_DAC_OVERRIDE`, setgid `2775` `/var/log/x3d-toggle`, CodeQL fixes), `config.c` IPC handlers (`STATUS`, `AOD_LIVE`, `AOD_INFO`, `IRQ_STATUS`, `PREFCORE_RANKS`, `GAMES_*`, `CAP_*`), and `.gitattributes` tarball hygiene.

   * **GTK4 themes & UI assets:** All 4 W3C CSS themes (`theme.css`, `theme-imperial.css`, `theme-lact.css`, `theme-adaptive.css` with `var(--...)` & `color-mix()` — 0 CSS errors) and `x3d-toggle.ui` move intact into `src/frontend/gtk4/resources/`.

   * **Locked Feature Completeness:** Keep **all 10** `Kernel Settings` controls (`Sched BORE`, `Burst Penalty Offset`, `Burst Inheritance`, `CFS Bandwidth Slice`, `VM Max Map Count`, `Split-Lock Mitigation`, `NMI Watchdog`, `PCIe ASPM Policy`, `CPU DMA Latency Guard`, `Transparent Huge Pages`) and **all 7** `Clang-Tidy Static Analysis` toggles (`Diagnostics`, `Bugprone`, `Modernize`, `Readability`, `Performance`, `Portability`, `Analyzer`) in their 3-column centered grid (`3 + 3 + 1`).

   * **Native `X3d*Widget` GObject Subclasses:** Do **not** discard or rewrite the 4 Phase 3 native `GtkWidget`/`GObject` subclasses (`X3dCurrentWidget`, `X3dStagedWidget`, `X3dImmediateWidget`, `X3dDangerWidget`), their CSS classes, 6-virtual-col/3-item grid, CTA bars, or the `X3dStagedWidget` Dirty-State Safeguard & Save Failure Guard (`AdwAlertDialog`). Quarantine them directly inside `src/frontend/gtk4/api/api_widgets.c` behind opaque handles in `api_headers.h`.

4. **Mechanical Legacy → Target File Map (Use `git mv`):**

   * `src/{aod,affinity,error,games,irq,libc,scheduler,status,stress,sysfs,systemd}.c` → `src/core/`

   * `src/daemon/diag.c` → `extras/toolsets/diagnostics.c` (base) + `extras/dev/dev-diagnostics.c` (dev); `src/daemon/{config,service,server}.c` → `src/runtime/`; `src/daemon/{bpf,polling,cppc.c,modes.c,steam.h}` → `src/runtime/engine/`

   * `src/gtk4/gui.c` → `src/frontend/gtk4/core/gtk.c`

   * `src/gtk4/gui_frame.c` + `gui_view.c` → `src/frontend/gtk4/core/frame.{c,h}`

   * `src/gtk4/gui_handler.c` → `src/frontend/gtk4/core/controller.{c,h}`

   * `src/gtk4/gui_linker.c` → `src/frontend/gtk4/core/linker.{c,h}`

   * `src/gtk4/gui_ipc.c` → fold transport into `src/ipc/worker.c` & state cache into `src/frontend/common/model.{c,h}` (then delete `gui_ipc.c`)

   * `src/gtk4/gui_widgets.{c,h}` (`X3d*Widget` GObjects) → quarantine into `src/frontend/gtk4/api/api_widgets.c` (wrapped by `api_headers.h`); declarative card/button presentation lives in `src/frontend/gtk4/core/widgets.{c,h}`

   * `src/gtk4/gui_popups.c` + `src/gtk4/popups/*` → `src/frontend/gtk4/core/popups.{c,h}` + `src/frontend/gtk4/popups/*.{c,h}` (GTK modal primitives in `api/api_popups.c`)

   * `src/gtk4/pages/*` (including `pages/gui_widgets.c`) → `src/frontend/gtk4/pages/pg_*.{c,h}`

   * `src/gtk4/gui_stubs.c` → non-UI Phase 6 stubs to `extras/stubs/stubs_core.{c,h}`; pinned widget to `src/frontend/gtk4/core/detached.{c,h}` (then delete `gui_stubs.c`)

   * `scripts/framework/*` → `framework/`; `scripts/tools/*` → `extras/toolsets/`; `docs/Layout.md` → `docs/LAYOUT.md`

## 1. Established MVC & Security Model (Non-Negotiable)

* **Security Model (PolicyKit for Privilege Elevation, Zero D-Bus in Core/Daemon/IPC):**

  * Hardware writes to `/sys/devices/platform/AMDI*/amd_x3d_mode`, `amd_pstate`, `pcie_aspm`, `/dev/cpu_dma_latency`, and sysctl/network tunables are authorized per IPC command. `x3d-toggle` is an unprivileged client; the sandboxed `x3d-toggle-runtime` validates `SO_PEERCRED` and performs dangerous hardware/kernel/IRQ/AOD actions only after the fixed action in `packaging/org.x3d_toggle.commands.policy` is authorized. Exact runtime/debug unit control is granted by `packaging/50-x3d-toggle-service.rules`.

  * **Do NOT add D-Bus** (`libdbus`, `sd-bus`, `org.freedesktop.login1`, or D-Bus policy/activation files) anywhere in `src/core/`, `src/runtime/`, `src/ipc/`, `src/cli/`, `src/frontend/common/`, `src/frontend/gtk4/`, or `packaging/`.

  * *Session-Tray Exception (Strictly Isolated):* The KDE6 tray helper `src/frontend/kdialog/sni/x3d-sni` (bundled inside the optional `x3d-toggle-qt6` GUI expansion) may speak the unprivileged user-session `org.kde.StatusNotifierItem` / `com.canonical.dbusmenu` desktop tray protocol solely for rendering the system tray icon, while still talking exclusively to `x3d-toggle-runtime` over the UNIX domain socket.

  * **Drop-In Card Privilege Boundary:** User-defined cards loaded from `~/.config/x3d-toggle/cards.d/*.conf` must never bypass PolicyKit—permit only unprivileged read probes, allowlisted `ipc_proto.h` daemon commands, or unprivileged user actions via `fork`/`execve` (zero raw shell execution and zero arbitrary root `sysfs`/`sysctl` write paths).

* **Model (`src/core/` + `src/runtime/engine/` + `src/frontend/common/model.{c,h}`):** Freestanding POSIX C core (`!GUI_BUILD`, custom `include/libc.h`) handling `sysfs`, `aod`, `amd_pstate`, `irq`, `scheduler`, `affinity`, `network`, `profiles`, `cppc`, `modes`, and eBPF, plus a shared toolkit-agnostic frontend state/telemetry model (`src/frontend/common/model.{c,h}`) consumable by C and C++ (`extern "C"`).

* **Controller (`src/runtime/` + `src/ipc/`):** Orchestrates polling/hysteresis/BPF loops (`src/runtime/service.c`, `src/runtime/server.c`, plus optional developer audits in `extras/dev/dev-diagnostics.c`) and handles IPC over UNIX domain sockets (`src/ipc/socket.c`)—including push-based event streaming for `x3d-toggle watch` and `sse.go`—falling back via `src/ipc/transport.c` to a fixed direct `src/core/sysfs.c` operation (when daemonless and explicitly writable) or an exact `x3d-toggle.service` start authorized through systemd/Polkit.

* **View — XUI Preloaded in Base CLI (`framework/xui.sh` → `include/xui.h` + `build/xui.c` + `src/frontend/common/xui_adapter.{c,h}`):** Single centralized UI definition **preloaded directly into the base CLI install (`x3d-toggle`)** alongside shared declarative buttons and cards (`src/frontend/common/{buttons.{c,h},cards/}`), synchronizing iconography and tokens across Bash, CLI/TUI, GTK4/Zenity, Qt6/Plasma/KDialog, and Go:

  * 🐇 **Rabbit (Cache):** Single-threaded gaming latency (CCD0)

  * 🐆 **Cheetah (Frequency):** Multi-threaded compute throughput (CCD1)

  * ♊ **Dualize:** Both CCDs active

  * 🦅 **Boost:** High-performance state enabled

* **Packaging Tiers & Frontends:**

  * **Base CLI Install (`x3d-toggle`):** Preloaded with XUI (`src/cli/` + `build/xui.c` + `xui_adapter.c` + `dialog.c`), headless server flags (`--json`/`--porcelain`, `isatty()`, `watch`), `x3d-toggle-runtime`, `x3d-toggle-run`, eBPF, configs/cards.d/profiles, `docs/CUSTOM_CARDS.md`, and Polkit/udev/systemd integration.

  * **Optional Developer Environment (`x3d-toggle-dev`):** Standalone optional package (`extras/dev/`, `extras/stubs/`, `extras/toolsets/`, SDK headers/`x3d-toggle.pc`) — never forced as a hard dependency of GUI packages.

  * **Optional GUI Expansion Packages (Mutually Exclusive):**

    * **`x3d-toggle-gtk4`:** GTK4/libadwaita GUI (`bin/x3d-toggle-gui` + `--pin-desktop`) + bundled **Zenity support** (`bin/x3d-toggle-zenity`, `x3d-toggle-zenity.desktop`).

    * **`x3d-toggle-qt6`:** Qt6 GUI (`bin/x3d-toggle-gui`) + bundled **native KDE Plasma 6 support** (`org.x3d_toggle.plasmoid`, `bin/x3d-sni`) & **KDialog support** (`bin/x3d-toggle-kdialog`, `x3d-toggle-kdialog.desktop`).

  * **Optional Web Interface (`x3d-toggle-web`):** Zero-cgo Go `//go:embed` server (`bin/x3d-toggle-web` + `x3d-toggle-web.service`).

## 2. Target Finalized Repository Tree (Full Expansion)

```
x3d-toggle
├── assets/
│   ├── amd.svg
│   ├── ryzen.jpeg
│   ├── ryzen.jpg
│   ├── ryzenlogo.svg
│   ├── ryzen.svg
│   ├── logo.jpg
│   ├── logo.png
│   ├── hero.png
│   ├── logo.svg
│   └── fonts/
│       ├── Cinzel-VariableFont_wght.ttf
│       ├── Inter-Italic-VariableFont_opsz,wght.ttf
│       ├── Inter-VariableFont_opsz,wght.ttf
│       └── ShareTechMono-Regular.ttf
│
├── bin/                                              # * .gitignore individual files (Compiled Binaries)
│   ├── x3d-toggle-runtime                                    # Daemon (Controller) Binary (base x3d-toggle)
│   ├── x3d-toggle                                    # Base CLI Binary with XUI preloaded (base x3d-toggle)
│   ├── x3d-toggle-run                                # Runner Binary (base x3d-toggle)
│   ├── x3d-toggle-gui                                # GTK4 or Qt6 GUI Expansion Binary (optional + conflict check)
│   ├── x3d-toggle-zenity                             # Zenity Dialog Helper Binary (bundled with x3d-toggle-gtk4)
│   ├── x3d-toggle-kdialog                            # KDialog Helper Binary (bundled with x3d-toggle-qt6)
│   ├── x3d-sni                                       # Native Plasma 6 StatusNotifierItem Tray Helper (bundled with x3d-toggle-qt6)
│   └── x3d-toggle-web                                # Web Interface Binary (optional x3d-toggle-web)
│
├── build/                                            # * .gitignore individual files (Centralized Build & Packaging Artifacts)
│   ├── bpf.h
│   ├── bpf.o                                         # (Phase 11 ToDo: generate build/bpf.skel.h via bpftool gen skeleton & embed into x3d-toggle-runtime)
│   ├── ccd.c
│   ├── ccd.h
│   ├── config.h
│   ├── daemon.conf
│   ├── irq_rules.stamp
│   ├── vmlinux.h
│   ├── xui_tokens.json
│   ├── gtk-resources.c
│   ├── xui.c                                         # Preloaded/compiled into base x3d-toggle CLI & shared by frontends
│   ├── xui.h
│   ├── xui.json                                      # Generated by framework/webserver.sh (staged into webserver/core/xui.json for //go:embed)
│   ├── frontends/gtk/                                # Out-of-tree GTK4 build objects
│   ├── frontends/qt6/                                # Out-of-tree Qt6 CMake build dir
│   ├── pkg/                                          # Compiled .pkg.tar.zst packages & generated .SRCINFO (PKGDEST="$PWD/../build/pkg")
│   └── src/                                          # Source tarballs (.tar.gz/.src.tar.gz) & makepkg staging (BUILDDIR/SRCDEST/SRCPKGDEST="$PWD/../build/src")
│
├── config/                                           # Daemon Default Configurations (/etc/x3d-toggle.d/)
│   ├── games.conf
│   ├── irq.conf
│   ├── networking.conf
│   ├── advanced.conf
│   ├── settings.conf
│   ├── profiles/                                     # [NEW] System-wide named profile snapshots (/etc/x3d-toggle.d/profiles/, group x3d-toggle 2775)
│   │   └── .gitkeep
│   └── cards.d/                                      # [NEW] System drop-in declarative card templates (/etc/x3d-toggle.d/cards.d/)
│       └── example.card.conf.disabled                # Documented template for user/distro custom setting cards (references docs/CUSTOM_CARDS.md)
│
├── extras/
│   ├── dev/                                          # Optional Developer Environment (x3d-toggle-dev — strictly optional)
│   │   ├── dev-install.sh
│   │   ├── dev-README.md
│   │   ├── dev-uninstall.sh
│   │   ├── logging/                                  # * .gitignore individual files (Journaling & Auditing Dumps)
│   │   │   ├── audits/
│   │   │   ├── coredump/
│   │   │   └── logs/                                 # Trace logs & makepkg build logs (LOGDEST="$PWD/../extras/dev/logging/logs")
│   │   ├── sandbox/                                  # Sandboxed Installation Environment (optional)
│   │   │   └── ide-install.json
│   │   ├── sdk/                                      # [NEW] x3d-toggle.pc.in, IPC protocol docs
│   │   ├── dev-diagnostics.c                         # Includes SET_LATENCY_TIMER, GET_SWITCH_LATENCY & side-effect-free DRY_RUN
│   │   └── dev-toolsets/
│   │       ├── debug.sh
│   │       ├── clang.sh
│   │       ├── cppcheck.sh
│   │       ├── shellcheck.sh
│   │       ├── valgrind.sh
│   │       ├── lint-common.sh
│   │       └── codeql/
│   │           ├── codeql-config.yml
│   │           └── install-deps.sh
│   │
│   ├── stubs/                                        # [NEW] Toolkit-agnostic Phase 6 stubs & dry-run harness (retired as Phase 9 de-stubs)
│   │   ├── stubs_core.c
│   │   └── stubs_core.h
│   │
│   └── toolsets/                                     # Developer Toolsets (migrated from scripts/tools/ + dev/toolsets/)
│       ├── archive.sh
│       ├── coredump.sh
│       ├── diagnostics.c
│       ├── reset.sh
│       ├── rotate.sh
│       └── networking.sh
│
├── docs/                                             # Documentation Vault
│   ├── ARCHITECTURE.md
│   ├── CHANGELOG.md
│   ├── CUSTOM_CARDS.md                               # [NEW] Authoritative end-user & contributor guide for drop-in custom cards (cards.d/*.conf)
│   ├── DISCLAIMER
│   ├── LAYOUT.md
│   ├── ROADMAP.md
│   ├── SCRATCHPAD.md                                 # * .gitignore file
│   ├── x3d-toggle.1
│   └── x3d-toggle.1.md
│
├── include/                                          # Public & Core Headers
│   ├── affinity.h                                    # [NEW] Decoupled from libc.h (PART_* + affinity_* API)
│   ├── aod.h
│   ├── ccd.h -> ../build/ccd.h
│   ├── cli.h
│   ├── cppc.h
│   ├── runtime.h                                     # Runtime lifecycle, failsafe, and CLI verb declarations
│   ├── error.h
│   ├── games.h
│   ├── ipc.h
│   ├── ipc_proto.h                                   # [NEW]
│   ├── irq.h
│   ├── libc.h                                        # Strict POSIX/syscall boundary ONLY (zero domain helpers)
│   ├── misc.h
│   ├── modes.h
│   ├── network.h                                     # [NEW] Factored network/TCP preset & sysctl tuning API
│   ├── profiles.h                                    # [NEW] Named profile snapshots & process ruleset API
│   ├── scheduler.h
│   ├── server.h
│   ├── status.h
│   ├── sysfs.h                                       # [NEW] Decoupled from libc.h (sysctl_*, priority, udelay, sysfs ops)
│   ├── systemd.h
│   └── xui.h -> ../build/xui.h
│
├── packaging/                                        # System Integration (tracked sources ONLY — zero src/, pkg/, .SRCINFO, tarballs, or build logs)
│   ├── 50-x3d-toggle-service.rules
│   ├── org.x3d_toggle.commands.policy
│   ├── x3d-toggle-debug.service
│   ├── PKGBUILD
│   ├── sysfs.rules
│   ├── sysusers.conf
│   ├── tmpfiles.conf                                 # Provisions /etc/x3d-toggle.d/profiles (2775 x3d-toggle) & /var/log/x3d-toggle
│   ├── x3d-toggle.desktop
│   ├── x3d-toggle.install
│   ├── x3d-toggle-web.service
│   └── x3d-toggle.service
│
├── framework/                                        # Build & Code-Generation Scripts (moved from scripts/framework/)
│   ├── assets.sh
│   ├── ccd.sh
│   ├── config.sh
│   ├── ebpftool.sh                                   # (Phase 11 ToDo: run bpftool gen skeleton build/bpf.o > build/bpf.skel.h)
│   ├── framework.sh
│   ├── kdialog.sh                                    # Builds/stages KDialog, x3d-sni & Plasma 6 Plasmoid (for x3d-toggle-qt6)
│   ├── qt6.sh                                        # Builds x3d-toggle-qt6 GUI expansion (Qt6 + Plasma + KDialog)
│   ├── gtk.sh                                        # Builds x3d-toggle-gtk4 GUI expansion (GTK4 + Zenity)
│   ├── webserver.sh
│   ├── irq.sh
│   ├── policies.sh
│   └── xui.sh                                        # Generates build/xui.{c,h} & xui_tokens.json (preloaded in base CLI)
│
├── src/
│   ├── core/                                         # Freestanding Model Backend (!GUI_BUILD)
│   │   ├── aod.c                                     # Preserve Phase 3 AOD-WMI guardrails verbatim
│   │   ├── affinity.c
│   │   ├── error.c
│   │   ├── games.c
│   │   ├── irq.c                                     # Preserve Phase 3 MSI-X / CodeQL fixes verbatim
│   │   ├── libc.c
│   │   ├── network.c                                 # [NEW] Factored out of socket.c: NET_APPLY_PRESET + net.ipv4.* sysctls
│   │   ├── profiles.c                                # [NEW] Named profile snapshots (list/save/load/delete/overwrite/backup/purge) & PROC_RULE
│   │   ├── scheduler.c                               # Includes BORE/NMI + SET_ASPM + /dev/cpu_dma_latency persistent FD guard
│   │   ├── status.c                                  # Supports preloaded XUI terminal output + machine-readable --json / --porcelain
│   │   ├── stress.c
│   │   ├── sysfs.c
│   │   └── systemd.c                                 # Includes UNIT_BOOT_ENABLE (systemctl enable|disable x3d-toggle.service)
│   │
│   ├── cli/                                          # Command Line Interface Base (!GUI_BUILD, XUI preloaded)
│   │   ├── cli.c                                     # CLI parser, XUI output, isatty() detection, --json/--porcelain, POLLIN watch stream
│   │   ├── dialog.c                                  # Interactive XUI TUI prompts (auto-suppressed when !isatty())
│   │   ├── misc.c
│   │   ├── toggle.c
│   │   └── run.c
│   │
│   ├── ipc/                                          # Shared IPC & Privilege Fallback Subsystem (!GUI_BUILD)
│   │   ├── socket.c                                  # Thin UNIX domain socket transport (request/response + event stream)
│   │   ├── transport.c                               # 3-tier failover: socket -> fixed udev-backed direct op -> exact service unit + one retry
│   │   └── worker.c                                  # Unified X3dIpc client (folds in gui_ipc.c)
│   │
│   ├── runtime/                                      # Automation Daemon Backend (!GUI_BUILD)
│   │   ├── engine/
│   │   │   ├── bpf/
│   │   │   │   ├── bpf.c
│   │   │   │   ├── bpf.h -> ../../../../build/bpf.h
│   │   │   │   ├── bpf-user.c                        # (Phase 11 ToDo: migrate from bpf_object__open_file(bpf.o) to bpf.skel.h + fix teardown/EINTR)
│   │   │   │   ├── bpf-user.h
│   │   │   │   └── vmlinux.h
│   │   │   ├── polling/
│   │   │   │   ├── polling.c                         # Includes Phase 6 Load / Polling Hysteresis state machine
│   │   │   │   └── polling.h
│   │   │   ├── cppc.c                                # Includes SET_DYNAMIC_EPP & SET_FLOOR_FREQ (CAP_DYNAMIC_EPP, CAP_FLOOR_FREQ)
│   │   │   ├── modes.c                               # Includes CLOCK_MONOTONIC switching latency timing
│   │   │   └── steam.h
│   │   ├── config.c                                  # DaemonConfig (preserve Phase 3 IPC consolidation + extend HYST_*/network/profile fields)
│   │   ├── service.c                                 # Automated Daemon for the X3D Toggle
│   │   ├── server.c                                  # Headless CLI backend server (UNIX socket + watch event fan-out)
│   │   ├── session.c                                 # 0-byte placeholder: runtime server lifecycle (D9)
│   │   └── server.json
│   │
│   └── frontend/
│       ├── common/                                   # Shared toolkit-agnostic C layer (preloaded XUI in CLI + shared by GTK4/Qt6 via extern "C")
│       │   ├── model.c                               # Shared MVC state, capability bitmask & IPC telemetry parser
│       │   ├── model.h
│       │   ├── xui_adapter.c                         # Preloaded into base CLI (x3d-toggle) & shared across GUI expansions
│       │   ├── xui_adapter.h
│       │   ├── buttons.c                             # [NEW] Consolidated declarative buttons: Reset, External (LACT/CoreCtrl),
│       │   ├── buttons.h                             #       Systemd Unit Boot Persistence, Advanced, Developer, Debug, UI Override
│       │   └── cards/                                # [NEW] Streamlined declarative 25-card catalog + runtime user drop-in loader
│       │       ├── cards.c                           # CardSpec registry (built-in + runtime drop-ins), page-group lookup & populate dispatcher
│       │       ├── cards.h                           # Shared CardSpec structs + extern descriptors for all 25 built-in cards
│       │       ├── card_loader.c                     # [NEW] Freestanding INI/key-value parser for /etc/x3d-toggle.d/cards.d/*.conf & ~/.config/x3d-toggle/cards.d/*.conf
│       │       ├── card_loader.h                     # [NEW] Runtime drop-in card loader & PolicyKit security validator API
│       │       ├── card_switcher.c                   # Quick Mode Switcher (dedicated header for reuse in dashboard/detached/tray)
│       │       ├── card_switcher.h
│       │       ├── card_gpu.c                        # GPU Dashboard
│       │       ├── card_cpu.c                        # CPU Dashboard / Hardware Status
│       │       ├── card_irq.c                    # Pinning / Affinity Topology Map
│       │       ├── card_aod.c                        # AOD-WMI Interface
│       │       ├── card_status.c                     # Daemon Service Status
│       │       ├── card_system.c                     # System Profile
│       │       ├── card_about.c                      # Program and Author Information
│       │       ├── card_modes.c                      # Manual CCD Hardware Mode Control
│       │       ├── card_vectors.c                    # IRQ Vector Control
│       │       ├── card_topology.c                    # CCD / Die Topology Map
│       │       ├── card_verification.c               # Live IRQ / CCD Readout
│       │       ├── card_behavior.c                   # Daemon Service Behavior Settings
│       │       ├── card_lifecycles.c                 # Daemon Service Lifecycle Modes
│       │       ├── card_networking.c                 # Network / Server Settings (TCP congestion, buffers, presets)
│       │       ├── card_hysteresis.c                 # Load / Polling Hysteresis Logic (Start/Stop, Bearing, Baselines)
│       │       ├── card_kernel.c                     # Kernel Settings (all 10 controls kept: BORE/NMI + ASPM + DMA Latency + THP)
│       │       ├── card_clang.c                      # Clang-Tidy Static Analysis (all 7 toggles in 3+3+1 centered grid)
│       │       ├── card_valgrind.c                   # Valgrind Runtime Analysis
│       │       ├── card_cppcheck.c                   # Bug Hunter
│       │       ├── card_logger.c                     # Journal Maintenance / Rotation Settings / Audits
│       │       ├── card_games.c                      # Game Detection Profile Management
│       │       ├── card_manager.c                    # System Process Profile / Snapshot Management
│       │       ├── card_interface.c                  # Theme Manager
│       │       └── card_options.c                    # Desktop Widgets (Pin-to-Desktop / Native Plasma 6 Plasmoid) & SNI + Conflict Check
│       │
│       ├── gtk4/                                     # Optional GUI Expansion Package (x3d-toggle-gtk4 — paired with Zenity support)
│       │   ├── core/                                 # Toolkit-agnostic C views/controllers (api_headers.h + common/*.h)
│       │   │   ├── gtk.c                             # Bootstrap + --pin-desktop CLI option routing
│       │   │   ├── controller.c                      # Polling timers, IPC dispatch & uniform Dirty-State nav/close guard
│       │   │   ├── controller.h
│       │   │   ├── popups.c
│       │   │   ├── popups.h
│       │   │   ├── widgets.c                         # Universal presenter mapping cardSPEC/buttonSPEC -> opaque ui_* widgets
│       │   │   ├── widgets.h
│       │   │   ├── linker.c                          # 10 pgMODULE descriptors
│       │   │   ├── linker.h
│       │   │   ├── frame.c                           # Main window frame, 9 sidebar pages + 2 standalone dashboard views (zero pages/* includes)
│       │   │   ├── frame.h
│       │   │   ├── detached.c                        # Pathway A: Detached "Pin to Desktop" widget (--pin-desktop, ~/.config/x3d-toggle/gui.conf, autostart)
│       │   │   └── detached.h
│       │   ├── api/                                  # ONLY dir allowed to include gtk4/adwaita/glib headers
│       │   │   ├── api_headers.h                     # Pure C opaque facade API (stdlib headers only; neutral ui_* shell/widget/dirty-state ops)
│       │   │   ├── api_common.c                      # AdwApplication, GType registration, GResource/CSS, timers, X11 STICKY/BELOW hints
│       │   │   ├── api_widgets.c                     # Quarantined Phase 3 GObjects (X3dCurrent/Staged/Immediate/DangerWidget) + primitive builders
│       │   │   └── api_popups.c                      # AdwAlertDialog (non-deprecated adw_dialog_present), secondary AdwWindows + Zenity hooks
│       │   ├── pages/                                # Thin page containers mounting common/{cards/,buttons.h} via core/widgets.h (zero gtk_/adw_/g_)
│       │   │   ├── pg_config.{c,h}
│       │   │   ├── pg_cpu.{c,h}
│       │   │   ├── pg_service.{c,h}
│       │   │   ├── pg_dashboard.{c,h}
│       │   │   ├── pg_dev.{c,h}
│       │   │   ├── pg_extras.{c,h}
│       │   │   ├── pg_gpu.{c,h}
│       │   │   ├── pg_profile.{c,h}
│       │   │   ├── pg_thread.{c,h}
│       │   │   └── pg_widgets.{c,h}
│       │   ├── popups/                               # Toolkit-agnostic popups (zero gtk_/adw_/g_)
│       │   │   ├── popup_baselines.{c,h}
│       │   │   ├── popup_docs.{c,h}
│       │   │   ├── popup_profiles.{c,h}
│       │   │   ├── popup_style.{c,h}
│       │   │   └── popup_topology.{c,h}
│       │   └── resources/                            # Preserve Phase 3 W3C CSS themes & .ui verbatim
│       │       ├── theme.css
│       │       ├── theme-imperial.css
│       │       ├── theme-lact.css
│       │       ├── theme-adaptive.css
│       │       ├── gtk.gresource.xml
│       │       └── x3d-toggle.ui
│       │
│       ├── zenity/                                   # Bundled in x3d-toggle-gtk4 optional GUI expansion (Pure C Zenity support)
│       │   ├── x3d-toggle-zenity
│       │   ├── x3d-toggle-zenity.desktop
│       │   └── gtk_zenity.{c,h}
│       │
│       ├── qt6/                                      # Optional GUI Expansion Package (x3d-toggle-qt6 — builds out-of-tree in build/frontends/qt6/)
│       │   ├── lib/
│       │   │   ├── main.cpp
│       │   │   ├── controller.{cpp,hpp}
│       │   │   ├── view.{cpp,hpp}
│       │   │   └── widgets.{cpp,hpp}                 # [NEW] Universal Qt6 presenter/formatter parsing common/{cards/,buttons.h} natively
│       │   │
│       │   ├── pages/                                # [NEW] Thin Qt6 page containers mirroring gtk4/pages/
│       │   │   ├── pg_config.{cpp,hpp}
│       │   │   ├── pg_cpu.{cpp,hpp}
│       │   │   ├── pg_service.{cpp,hpp}
│       │   │   ├── pg_dashboard.{cpp,hpp}
│       │   │   ├── pg_dev.{cpp,hpp}
│       │   │   ├── pg_extras.{cpp,hpp}
│       │   │   ├── pg_gpu.{cpp,hpp}
│       │   │   ├── pg_profile.{cpp,hpp}
│       │   │   ├── pg_thread.{cpp,hpp}
│       │   │   └── pg_widgets.{cpp,hpp}
│       │   │
│       │   ├── popups/                               # [NEW] Modular Qt6 dialogs mirroring gtk4/popups/
│       │   │   ├── popup_baselines.{cpp,hpp}
│       │   │   ├── popup_docs.{cpp,hpp}
│       │   │   ├── popup_profiles.{cpp,hpp}
│       │   │   ├── popup_style.{cpp,hpp}
│       │   │   └── popup_topology.{cpp,hpp}
│       │   │
│       │   └── CMakeLists.txt
│       │
│       ├── kdialog/                                  # Bundled in x3d-toggle-qt6 optional GUI expansion (Native Plasma 6 + KDialog support)
│       │   ├── x3d-toggle-kdialog
│       │   ├── x3d-toggle-kdialog.desktop
│       │   ├── qt_kdialog.{cpp,hpp}
│       │   ├── sni/                                  # [NEW] Lightweight StatusNotifierItem tray helper (bin/x3d-sni, Obsidian/Imperial/Breeze presets)
│       │   │   ├── sni.c
│       │   │   └── sni.h
│       │   │
│       │   └── plasmoid/                             # [NEW] Pure declarative native Plasma 6 QML Applet (installed via kpackagetool6)
│       │       └── org.x3d_toggle.plasmoid/
│       │           ├── metadata.json                 # KPackageStructure: Plasma/Applet, X-Plasma-API-Minimum-Version: 6.0
│       │           └── contents/
│       │               └── ui/
│       │                   └── main.qml
│       │
│       └── webserver/                                # Optional Pure-Go //go:embed Web Server (x3d-toggle-web, zero cgo)
│           ├── go.mod
│           ├── cmd/
│           │   └── x3d-toggle-web/
│           │       └── main.go                       # Thin CLI/server bootstrapper ONLY
│           │
│           ├── web/                                  # [NEW] Embedded static frontend assets (//go:embed)
│           │   ├── embed.go
│           │   ├── index.html
│           │   ├── app.css
│           │   └── app.js
│           │
│           └── core/
│               ├── tokens.go                         # Uses //go:embed xui.json
│               ├── xui.json                          # * .gitignore file (staged from build/xui.json by framework/webserver.sh)
│               ├── http/                             # [NEW] HTTP route handlers, JSON API & SSE telemetry stream
│               │   ├── router.go
│               │   ├── handlers.go
│               │   └── sse.go
│               │
│               └── translation/                      # Direct UNIX socket + /usr/bin/x3d-toggle Polkit fallback
│
├── CODE_OF_CONDUCT.md
├── compile_commands.json                             # * .gitignore file (generated; untracked)
├── CONTRIBUTING.md
├── deploy.sh
├── install.sh
├── LICENSE
├── Makefile
├── meson.build
├── README.md
├── setup.sh
└── uninstall.sh
```

## 3. Hard Architectural, Decoupling & Feature Constraints

1. **Pure `include/libc.h`, Preloaded XUI in Base CLI & Freestanding `GUI_BUILD` Boundary:**

   * Move `PART_DUAL`, `PART_CACHE`, `PART_FREQ`, and `affinity_*` into `include/affinity.h`; move `sysctl_read`, `sysctl_write`, `priority`, `udelay`, and `sysfs.c` declarations into `include/sysfs.h`. Keep only pure POSIX/syscall primitives (including `isatty()`, `poll()`/`POLLIN`, `geteuid()`, `access()`, `clock_gettime()`) in `include/libc.h`.

   * Compile `src/core/`, `src/runtime/`, `src/ipc/`, `src/cli/`, `build/xui.c`, `src/frontend/common/` (including `xui_adapter.c`, `buttons.c`, `cards/`, `card_loader.c`), `extras/dev/dev-diagnostics.c`, and `extras/stubs/` **without** `-DGUI_BUILD`, GTK4, GLib, or Qt6 flags. Preload/link `build/xui.c` and `src/frontend/common/xui_adapter.c` directly into the base `bin/x3d-toggle` CLI install so XUI works out-of-the-box with zero GUI dependencies. Apply `-DGUI_BUILD` exclusively on translation units linking GTK4/Adwaita or Qt6.

2. **Shared `src/frontend/common/` Layer, 25 Built-In Cards, User Drop-In Loader & Consolidated `buttons.{c,h}`:**

   * **Declarative Card Engine (`cards.{c,h}`):** Define plain-C `CardSpec` structs tagged with `CardWidgetMode` (`CARD_MODE_CURRENT`, `CARD_MODE_STAGED`, `CARD_MODE_IMMEDIATE`, `CARD_MODE_DANGER` — mapping 1:1 to the 4 native `X3d*Widget` classes in GTK4 and equivalent styled containers in Qt6), `CardPageId`, `cap_mask`, `origin` (`BUILTIN`/`SYSTEM_DROPIN`/`USER_DROPIN`), `detached_allowed`, and `CardItem` primitives (telemetry rows, toggles, sliders, dropdowns, 3-col centered toggle grids, topology maps, monospace audit/log blocks).

   * **Runtime User-Extensible Drop-In Cards (`card_loader.{c,h}` + `config/cards.d/`):** Freestanding INI/key-value parser scanning `/etc/x3d-toggle.d/cards.d/*.conf` and `$XDG_CONFIG_HOME/x3d-toggle/cards.d/*.conf` (`~/.config/x3d-toggle/cards.d/*.conf`) and appending validated `CardSpec` entries into `cards.c` so end users can add custom system-setting cards without writing C/GTK/Qt or recompiling. Enforce strict PolicyKit drop-in security: allowlisted read probes (`/sys/class/hwmon/`, `/sys/devices/`, `/proc/` with `..` rejected), allowlisted `ipc_proto.h` commands, and unprivileged `fork`/`execve` actions ONLY—reject arbitrary root writes and zero `system()`/`popen()`/`sh -c`.

   * **Consolidated Buttons (`buttons.{c,h}`):** Single clean module (\~200–300 LOC) covering Reset, External launchers (LACT, CoreCtrl — `PATH`-probed, `fork`/`execve`), Systemd Unit Boot Persistence toggle, Advanced/Developer/Debug toggles, and confirm-gated destructive `EMERGENCY OVERRIDE`.

   * Wrap all `common/*.h`, `common/cards/*.h`, `include/ipc*.h`, and `extras/stubs/stubs_core.h` in `#ifdef __cplusplus extern "C" { #endif`.

3. **God-File Mode: DISABLED & Opaque GTK4 Facade (`src/frontend/gtk4/api/`):**

   * `api_headers.h` includes **only** `<stdbool.h>`, `<stddef.h>`, `<stdint.h>` and exposes strictly opaque handles (`UiApp *`, `UiWin *`, `UiWidget *`, `UiToastHost *`, `UiDialog *`, `UiTimerId`) and plain-C callbacks (`void *userdata`).

   * `api/api_widgets.c` houses the **4 native `GObject`/`GtkWidget` subclasses** behind neutral internal types (`UiCurrentWidget`, `UiStagedWidget`, `UiImmediateWidget`, `UiDangerWidget`) with their exact `.current-widget`/`.staged-widget`/`.immediate-widget`/`.danger-widget` CSS nodes, `dirty` property, CTA bar, 6-virtual-col/3-item grid, and `AdwAlertDialog` confirmation. The public facade exposes only `ui_*` handles/functions (`ui_current_widget_new`, `ui_staged_widget_new`, `ui_staged_widget_set_dirty`, `ui_staged_widget_apply`, `ui_tree_has_dirty`, `ui_immediate_widget_new`, `ui_danger_widget_new`). Existing `X3d*`/`x3d_*` widget names remain only in the Phase 6 compatibility bridge and are not public API.

   * `core/controller.c` implements the uniform **Dirty-State Safeguard & Save Failure Guard** strictly through `api_headers.h` (walking dirty `UiWidget *` containers on the active page, prompting via `ui_confirm_dialog()`, calling `ui_staged_trigger_apply()`, and aborting page navigation/close if any apply handler returns `false`).

   * Apply `pkg-config --cflags gtk4 libadwaita-1` **exclusively** to `src/frontend/gtk4/api/*.c` and `build/gtk-resources.c`. Every `.c` file in `gtk4/{core,pages,popups}/`, `common/`, and `extras/stubs/` must compile with **zero** GTK4/Adwaita/GLib include flags.

   * Keep every page in `gtk4/pages/pg_*.c` and `qt6/pages/pg_*.cpp` thin (\~50–150 LOC) by delegating card/button presentation to `gtk4/core/widgets.{c,h}` and `qt6/lib/widgets.{cpp,hpp}`.

4. **Unified IPC, 3-Tier Failover & Headless Server CLI:**

   * Single schema in `include/ipc_proto.h` covering both request/response commands and push-based event streaming (`watch` / `sse.go`).

   * 3-tier failover in `src/ipc/transport.c`: (1) UNIX socket `/run/x3d-toggle/x3d-toggle.ipc` → (2) a fixed, table-mapped direct `src/core/sysfs.c` operation after any required peer-context Polkit check and only if the target is root/udev writable → (3) exact `x3d-toggle.service` start through systemd/Polkit and one retry; the base CLI is never executed as an elevated helper.

   * Headless server CLI in `src/cli/cli.c` + `src/core/status.c` + `src/runtime/server.c`:

     * Default terminal output renders preloaded XUI formatting.

     * `--json` (strict JSON, zero ANSI/XUI codes, `jq`/Prometheus ready) and `--porcelain` (stable `key=value` lines).

     * `isatty(STDOUT_FILENO)` & `isatty(STDIN_FILENO)` check auto-suppressing `dialog.c`/TUI prompts & ANSI escapes when piped/non-interactive and returning deterministic `include/error.h` exit codes.

     * `x3d-toggle watch` (and `watch --json` NDJSON) keeping the UNIX socket open via `poll(POLLIN)` (zero polling loops) to stream live eBPF process triggers and CCD shifts `tail -f` style.

5. **Phase 6 Backend Feature Specifications (Factored in Phase 8, Wired in Phase 9):**

   * **Network (`src/core/network.c`, `include/network.h`):** Factor `ADVANCED_SET net.ipv4.*` out of `socket.c` and add `NET_APPLY_PRESET <stock|1g|2.5g>` (`tcp_congestion_control`, `rmem_max`, `wmem_max`, `tcp_rmem`, `tcp_wmem`, `netdev_max_backlog`, `tcp_max_syn_backlog`, `tcp_slow_start_after_idle`, `tcp_ecn`, `tcp_keepalive_{time,intvl,probes}`).

   * **Profile Manager (`src/core/profiles.c`, `include/profiles.h`):** System-wide named profile snapshots in `/etc/x3d-toggle.d/profiles/<name>.conf` (writable by `x3d-toggle` group via `packaging/tmpfiles.conf`, shared across CLI/daemon/GUI): `PROFILE list|save|load|delete|overwrite|backup|purge [name]`, `PROC_RULE add|remove|list` (`[PROCESS_RULES]` → cgroup v2 `cache`/`frequency` routing via `affinity.c`), and `EMERGENCY OVERRIDE` full reset + profile wipe.

   * **CPU Extensions (`src/runtime/engine/cppc.c`, `packaging/sysfs.rules`):** `SET_DYNAMIC_EPP <0|1>` (`/sys/devices/system/cpu/amd_pstate/dynamic_epp`, `CAP_DYNAMIC_EPP`) and `SET_FLOOR_FREQ <cpu|all> <khz>` (`/sys/devices/system/cpu/cpu*/cpufreq/amd_pstate_floor_freq`, `CAP_FLOOR_FREQ`).

   * **Load / Polling Hysteresis (`src/runtime/engine/polling/polling.{c,h}`, `src/runtime/config.c`):** `HYST_START_STOP`, `HYST_BEARING`, `HYST_UP_THRESH`, `HYST_DOWN_THRESH`, `HYST_COOLDOWN_S`, `HYST_SAMPLE_MS` via `SET_CONFIG HYST_*` (auto-reloaded with `poll_now = 1`).

   * **Kernel & Service Extensions (`src/core/scheduler.c`, `src/core/systemd.c`):** `SET_ASPM <policy>` (`/sys/module/pcie_aspm/parameters/policy`), `SET_DMA_LATENCY <0|1>` (persistent FD holding `int32_t 0` on `/dev/cpu_dma_latency`), `UNIT_BOOT_ENABLE <0|1>` (`systemctl enable|disable x3d-toggle.service`).

   * **Developer Audits (`extras/dev/dev-diagnostics.c`, `src/runtime/engine/modes.c`):** `SET_LATENCY_TIMER <0|1>`, `GET_SWITCH_LATENCY` (`CLOCK_MONOTONIC` $\Delta\text{ns}$ around `amd_x3d_mode` write/verify), and side-effect-free `DRY_RUN <target>`.

   * **Dual-Pathway Desktop Widgets & Companion Dialogs (Packaged Inside Their Respective GUI Expansions):**

     * *Pathway A (`x3d-toggle-gtk4` — GTK4 + Zenity):* `x3d-toggle-gui --pin-desktop` (`src/frontend/gtk4/core/detached.{c,h}`), persisting `PINNED_ENABLED`, `PINNED_MODULES`, and geometry in `~/.config/x3d-toggle/gui.conf`, toggling `~/.config/autostart/x3d-toggle-pinned.desktop`, applying X11 `_NET_WM_STATE_STICKY`/`_NET_WM_STATE_BELOW` in `api/api_common.c` with Wayland `GtkWindowHandle` fallback, plus bundled pure-C Zenity support (`src/frontend/zenity/gtk_zenity.{c,h}`, `bin/x3d-toggle-zenity`).

     * *Pathway B (`x3d-toggle-qt6` — Qt6 + Native Plasma 6 & KDialog):* Native QML Plasma 6 applet (`src/frontend/kdialog/plasmoid/org.x3d_toggle.plasmoid/` installed to `/usr/share/x3d-toggle/plasmoids/` and toggled via `kpackagetool6 --type Plasma/Applet --install|--remove`), lightweight `x3d-sni` tray helper (`src/frontend/kdialog/sni/`, `Obsidian`/`Imperial`/`Breeze Symbolic` icon presets), and `bin/x3d-toggle-kdialog` (`qt_kdialog.{cpp,hpp}`).

## 4. Split Packaging Layout (`packaging/PKGBUILD`)

Preserve existing install paths (`/etc/x3d-toggle.d/`, `/etc/x3d-toggle.d/profiles/`, `/etc/x3d-toggle.d/cards.d/`, `/usr/lib/x3d-toggle/`, `/usr/share/doc/x3d-toggle/`, `x3d -> x3d-toggle`, Polkit/udev/systemd/sysusers/tmpfiles, man page, assets) with a clean 5-package Arch split (`x3d-toggle` base CLI with XUI preloaded, optional `x3d-toggle-dev`, optional `x3d-toggle-web`, and mutually exclusive optional GUI expansions `x3d-toggle-gtk4` and `x3d-toggle-qt6`): Root paths (/usr/lib/x3d-toggle/ and /etc/x3d-toggle.d/) are preserved. Their subdirectories mirror the source tree: /usr/lib/x3d-toggle/framework/ and /usr/lib/x3d-toggle/extras/toolsets/ replace scripts/framework/ and scripts/tools/.

| Split Package | Role & Contents | `depends` | `optdepends` | `provides` / `conflicts` |
| ----- | ----- | ----- | ----- | ----- |
| `x3d-toggle` *(base)* | **Base CLI install (XUI preloaded):** `x3d-toggle-runtime`, `x3d-toggle` (+ `x3d` symlink, XUI & `xui_adapter` compiled in), `x3d-toggle-run`, `bpf.o` *(embedded in `x3d-toggle-runtime` after Phase 11)*, `config/*.conf`, `config/cards.d/example.card.conf.disabled`, `config/profiles/`, `docs/CUSTOM_CARDS.md`, `framework/`, `extras/toolsets/` (`reset.sh`, `networking.sh`, `coredump.sh`, `archive.sh`, `rotate.sh`, `diagnostics.c`), Polkit/udev/systemd/sysusers/tmpfiles, man page, assets | `polkit`, `systemd-libs` | `x3d-toggle-gtk4` *(GTK4 + Zenity GUI)*, `x3d-toggle-qt6` *(Qt6 + Plasma/KDialog GUI)*, `x3d-toggle-web` *(Web UI)*, `x3d-toggle-dev` *(Optional developer environment)* | — |
| `x3d-toggle-dev` *(optional)* | **Optional Developer Environment:** `extras/dev/` (including `dev-diagnostics.c` and `dev-toolsets/`: `debug.sh`, `clang.sh`, `cppcheck.sh`, `shellcheck.sh`, `valgrind.sh`, `lint-common.sh`, `codeql/`), `extras/stubs/`, `extras/dev/sdk/x3d-toggle.pc`, `include/ipc*.h`, protocol docs | `x3d-toggle` | — | None |
| `x3d-toggle-web` *(optional)* | **Optional Web Interface:** `bin/x3d-toggle-web` (Go `//go:embed`), `packaging/x3d-toggle-web.service` | `x3d-toggle` | — | None |
| `x3d-toggle-gtk4` *(optional GUI)* | **Optional GUI Expansion (GTK4 + Zenity support):** `bin/x3d-toggle-gui` (GTK4 + `--pin-desktop`), `bin/x3d-toggle-zenity`, `x3d-toggle-zenity.desktop`, `x3d-toggle.desktop`, GTK assets | `x3d-toggle`, `gtk4`, `libadwaita` | `zenity` *(Zenity dialog backend)*, `x3d-toggle-dev` *(Dev audits/linters)*, `x3d-toggle-web` | `provides=('x3d-toggle-gui')`, `conflicts=('x3d-toggle-gui' 'x3d-toggle-qt6')` | 
| `x3d-toggle-qt6` *(optional GUI)* | **Optional GUI Expansion (Qt6 + Native Plasma 6 & KDialog support):** `bin/x3d-toggle-gui` (Qt6), `bin/x3d-toggle-kdialog`, `x3d-toggle-kdialog.desktop`, `bin/x3d-sni`, `/usr/share/x3d-toggle/plasmoids/org.x3d_toggle.plasmoid/`, `x3d-toggle.desktop`, Plasma assets | `x3d-toggle`, `qt6-base` | `kdialog` *(KDialog backend)*, `plasma-workspace` *(Native Plasma 6 Plasmoid & SNI tray)*, `x3d-toggle-dev` *(Dev audits/linters)*, `x3d-toggle-web` | `provides=('x3d-toggle-gui')`, `conflicts=('x3d-toggle-gui' 'x3d-toggle-gtk4')` | 

Base ships reset.sh, networking.sh, coredump.sh, archive.sh, and rotate.sh (runtime callers). Dev ships debug.sh, clang.sh, cppcheck.sh, shellcheck.sh, valgrind.sh, lint-common.sh, codeql/, and dev-diagnostics.c.

* **Conflict, Optional-Dev, `pkg_base` & Centralized Artifact Containment Rules:**

  * Never inspect `$XDG_CURRENT_DESKTOP` inside `PKGBUILD`. Enforce Qt6 vs. GTK4 mutual exclusion strictly via `provides`/`conflicts`, and reserve `$XDG_CURRENT_DESKTOP` auto-selection solely for interactive `install.sh` / `setup.sh`.

  * Keep `x3d-toggle-dev` strictly optional (`optdepends` only); the Dev page in `x3d-toggle-gtk4` / `x3d-toggle-qt6` probes for installed dev toolsets at runtime and degrades gracefully when `x3d-toggle-dev` is not installed.

  * **Repository Rename & `pkg_base` Parameterization:** Ensure `packaging/PKGBUILD` (including `url`, `source` tarball URLs, and `$srcdir/$pkgbase-$pkgver` extraction paths), `Makefile` (preserving the `pkg_base` variable rather than hardcoding names), `meson.build`, and `deploy.sh` target the renamed `X3D-Toggle` / `x3d-toggle` repository with zero remaining `-main` strings.

  * **Centralized `build/pkg/` & `build/src/` Artifact Containment (Zero Artifacts in `packaging/`):** Keep `packaging/` strictly source-only. Permanently wire all `makepkg` invocations in `Makefile` and `deploy.sh` to run from `packaging/` with `BUILDDIR="$PWD/../build/src" PKGDEST="$PWD/../build/pkg" SRCDEST="$PWD/../build/src" SRCPKGDEST="$PWD/../build/src" LOGDEST="$PWD/../extras/dev/logging/logs" makepkg -Cc` (ensuring `build/pkg/`, `build/src/`, and `extras/dev/logging/logs/` exist beforehand). Never drop `.SRCINFO` into `packaging/`—always redirect `makepkg --printsrcinfo > "$PWD/../build/pkg/.SRCINFO"` (and stage from `build/pkg/.SRCINFO` whenever publishing to an AUR repository). Ensure `packaging/PKGBUILD` references only `$srcdir` and `$pkgdir` (never `$startdir` or `../` relative paths) so out-of-tree `BUILDDIR` builds always succeed cleanly.

## 5. Atomic Execution Phases (10 Restructure Phases + Post-Restructure Phase 11 ToDo)

Execute **strictly one phase per pass**. Do not read files outside the active phase's `Scope`. Do not advance until the phase's verification gate passes.

### Phase 1 — Mechanical Tree Migration (`git mv`), `-main` Repo Rename Audit, Symlinks & `.gitignore`

* **Scope:** Directory structure, `git mv` per Section 0 map, `assets/x3d-*`, `framework/`, `extras/`, `config/{profiles,cards.d}/`, `packaging/`, `docs/LAYOUT.md`, `.gitignore`, plus a repo-wide scrub of vestigial `-main` strings (preserving `pkg_base` in makefiles). **Zero C logic edits.**

* **Actions:** Move existing files cleanly with `git mv`; fix `src/runtime/engine/bpf/bpf.h -> ../../../../build/bpf.h`; verify `include/{ccd,xui}.h -> ../build/{ccd,xui}.h`; delete stale `src/gui/qt6/build/`, legacy `packaging/{pkg,src}/`, any stray `packaging/.SRCINFO`, and duplicate root `vmlinux.h` if redundant; relocate or clear `packaging/tarballs/` so compiled packages consolidate under `build/pkg/`, source tarballs/staging under `build/src/`, and build logs under `extras/dev/logging/logs/`; audit the entire repository for any vestigial `x3d-toggle-main` / `X3D-Toggle-Main` references (scripts, URLs, `PKGBUILD`, `Makefile` keeping `pkg_base`, configs, IDE/sandbox JSON, docs) and switch them to `x3d-toggle` (or `$(pkg_base)` / `$pkgbase`); normalize the moved frontend names to `gtkWINDOW`, `guiIPC`, `stagedWIDGET`, `themePREFS`, `gtkWIDGET`, `gtkBOX`, `pgMODULE`, `pgCTX`, `gpuINFO`, and `gtkVIEW`; keep the native `X3dStagedWidget` GObject class behind the `stagedWIDGET` alias and do not create `X3DgtkIpc`, because IPC must not encode which GUI toolkit won host selection; update `.gitignore` (`bin/*`, `build/*`, `build/pkg/`, `build/src/`, `extras/dev/logging/{audits,coredumps,logs}/*`, `docs/SCRATCHPAD.md`, `src/frontend/webserver/core/xui.json`, `packaging/{pkg,src,tarballs}/`, `packaging/.SRCINFO`, `packaging/*.pkg.tar.*`, `packaging/*.tar.*`, `packaging/*.log`).

* **Verify:** `git status` confirms clean renames and zero tracked/untracked artifacts in `packaging/`; `grep -rniE --exclude-dir=.git --exclude="datacube_repository_restructuring_prompt.md" "x3d-toggle-main" .` → **0 matches**; `rg -nP '\b(X3dGuiIpc|X3DgtkIpc|gtkIPC|X3dGuiThemePrefs|ThemePrefs|X3DgtkView|X3dGuiView|X3dPageModule|PageModule|X3dPageCtx|PageCtx|X3dGpuInfo|GPUinfo|StagedWidget|staged_widget)\b' src/frontend/{gtk4,qt6}` → **0 matches**; all symlinks resolve (`find include src -type l ! -exec test -e {} \; -print` outputs empty after codegen).

### Phase 2 — Pure `include/libc.h` Decoupling & Freestanding Base CLI (XUI Preloaded)

* **Scope:** `include/{libc,affinity,sysfs}.h`, `src/core/`, `src/runtime/`, `src/cli/`, `src/frontend/common/xui_adapter.{c,h}`, `framework/xui.sh`, and base `Makefile` rules for `bin/x3d-toggle-runtime`, `bin/x3d-toggle`, `bin/x3d-toggle-run`.

* **Actions:** Extract `PART_*`/`affinity_*` → `include/affinity.h` and `sysctl_*`/`priority`/`udelay` → `include/sysfs.h`; ensure pure POSIX primitives (`isatty`, `poll`/`POLLIN`, `geteuid`, `access`, `clock_gettime`) exist in `libc.{c,h}`; preload/link `build/xui.c` + `src/frontend/common/xui_adapter.c` directly into base `bin/x3d-toggle`; update `#include` paths in core/runtime/cli.

* **Verify:**

  * `grep -rnE "affinity_|PART_DUAL|sysctl_|udelay|priority\(" include/libc.h` → **0 matches**.

  * `bin/x3d-toggle-runtime`, `bin/x3d-toggle` (with preloaded XUI), and `bin/x3d-toggle-run` compile cleanly **without** `-DGUI_BUILD`, GTK4, GLib, or Qt6 flags.

### Phase 3 — Unified IPC, 3-Tier Failover & Headless Server CLI

* **Scope:** `include/ipc.h`, `include/ipc_proto.h`, `src/ipc/{socket,transport,worker}.c`, `src/cli/cli.c`, `src/core/status.c`, `src/runtime/server.c`.

* **Actions:** Keep `guiIPC` as a toolkit wrapper but make `src/ipc/worker.c` the only raw transport owner; finalize `include/ipc_proto.h` with a complete privilege table and event subscription contract; implement bounded 3-tier failover in `transport.c` (UNIX socket → fixed allowlisted `sysfs.c` operation after any required Polkit check → exact `x3d-toggle.service` start through systemd/Polkit and one retry); derive peer PID/UID/start time with `SO_PEERCRED`, apply fixed no-exec command actions for dangerous domains, and implement `--json`/`--porcelain`, `isatty()` non-interactive suppression + `error.h` exit codes, and `POLLIN` streaming `x3d-toggle watch` (+ `watch --json` NDJSON). Never authorize a production exec action for `/usr/bin/x3d-toggle`.

* **Verify:**

  * `bin/x3d-toggle status --json | jq .` parses cleanly with zero ANSI escapes; `--porcelain` emits clean `key=value` lines.

  * `bin/x3d-toggle status </dev/null | cat` never invokes `dialog.c`.

  * `bin/x3d-toggle watch --json` streams NDJSON via `poll(POLLIN)` and exits cleanly on `SIGINT`/`SIGTERM`.
  * Every accepted IPC command has one privilege-table entry; dangerous entries are independently authorized for the peer PID; slow/partial clients, helper timeouts, and subscriber backpressure cannot block the daemon event loop; no setuid or exec-policy elevation exists for `bin/x3d-toggle`.

### Phase 4 — Shared `src/frontend/common/` Layer, 25 Cards, `card_loader` & `extras/stubs/stubs_core`

* **Scope:** `src/frontend/common/`, `config/cards.d/example.card.conf.disabled`, `extras/stubs/stubs_core.{c,h}`, the Phase 4 source/ABI test target, and the explicit install path for the disabled example.

* **Actions:** Implement `model.{c,h}`, consolidated `buttons.{c,h}`, `cards/cards.{c,h}`, `cards/card_switcher.{c,h}`, all 24 named `cards/card_*.c`, and `cards/card_loader.{c,h}`. The 25 built-ins are the switcher plus the 24 named card modules. Preserve all 10 Kernel controls and all 7 Clang-Tidy plus 7 Cppcheck toggles. Public Phase 4 symbols use toolkit-neutral tags (`model_*`, `button_*`, `card_*`, `cards_*`), not `x3d_`/`X3d*` API prefixes.

  Consume the completed Phase 3 IPC/Polkit layer as-is: shared actions and `card_loader.c` validate exact commands with `ipc_command_spec()` / `ipc_command_validate()`; UI data never selects an action ID, executable, sysfs write path, or systemd unit. `PROFILE`, raw-device writes, and Phase 8-only commands are unavailable until their backend phase lands—do not invent or silently substitute IPC verbs. Drop-ins may replace a system custom card with the same custom ID, but never replace a built-in ID; user cards cannot use `danger` mode, arbitrary writes, or arbitrary executables. `StubNotifyFn` replaces `AdwToastOverlay *`, fixed C arrays replace GLib containers, and GTK-only pinned-window/toast lifecycle stays out of `stubs_core`.

* **Verify:**

  * `grep -rnE "system\(|popen\(|/bin/sh|sh -c" src/frontend/common/cards/card_loader.c` → **0 matches**.

  * Every `.c` in `src/frontend/common/`, `src/frontend/common/cards/`, and `extras/stubs/` compiles to `.o` with **zero** GTK4/Adwaita/GLib/Qt6 flags and without `-DGUI_BUILD`; public headers also pass a C++ `extern "C"` syntax check.

  * A focused test proves exactly 25 unique built-in cards, the full Kernel/Clang inventories, valid drop-in loading, system/user custom-card precedence, and rejection of traversal, arbitrary writes, shell execution, `danger` mode, unsupported `PROFILE`/raw writes, unknown commands, and non-allowlisted launchers.

### Phase 5 — GTK4 Opaque Facade (`src/frontend/gtk4/api/`) Preserving Native Widget Semantics

* **Scope:** `src/frontend/gtk4/api/{api_headers.h,api_internal.h,api_common.c,api_widgets.c,api_popups.c}`, `src/frontend/gtk4/resources/`, the narrow `pages/pg_widgets.{c,h}` compatibility bridge, and isolated API tests/build rules.

* **Actions:** Author a stdlib-only public `api_headers.h` with opaque `uiAPP`, `uiWINDOW`, `uiWIDGET`, `uiDIALOG`, `uiTOAST`, `uiTIMER`, `uiSLIDER`, C callback types, and neutral `ui_*` functions. Keep every GTK/Adwaita/GObject/GDK declaration in private `api_internal.h`. Move the four native widget classes, their exact CSS nodes, CTA/dirty/apply/cancel/default/close behavior, centered-grid primitives, slider synchronization, and dirty-tree traversal into `api_widgets.c`. Keep only a thin compatibility adapter in `pages/pg_widgets.{c,h}` for still-unmigrated Phase 6 callers; do not expose the legacy `X3d*`/`x3d_*` aliases through `api_headers.h`.

  Implement `AdwApplication` lifecycle wrappers, GType registration, GResource text access, W3C CSS/theme providers, owned timers, and X11 `_NET_WM_STATE_STICKY`/`_BELOW` hints in `api_common.c`. On Wayland/non-X11, desktop-hint calls return an explicit unsupported result instead of fabricating success. Implement `AdwAlertDialog` (`adw_dialog_present`), secondary `AdwWindow` shells, toast delivery, resource reads, and a callback-based external-dialog/Zenity hook in `api_popups.c`; the facade must not construct or execute shell commands.

* **Verify:**

  * `api_headers.h` parses cleanly with C11 and C++17 using **zero** GTK/pkg-config flags; it contains no `Gtk*`, `Adw*`, `GObject`/`GCallback`/`gpointer`, `x3d_`, or `X3d*` public declarations.

  * An isolated `gtk-api-check` target compiles every `api/*.c` with GTK/libadwaita flags, compiles the `pg_widgets` compatibility bridge, generates `build/gtk-resources.c`, and validates `x3d-toggle.ui` XML.

  * A libadwaita-initialized smoke test loads the UI resource and proves current activation, failed apply preserving dirty state, successful apply clearing it, default/cancel behavior, dirty-tree traversal, danger confirmation, timer ownership, resource/CSS access, window/dialog/toast construction, and explicit non-X11 hint behavior.

### Phase 6 — Optional GTK4 GUI Expansion (`gtk4/{core,pages,popups}/`, `--pin-desktop` & Bundled Zenity Support)

* **Scope:** `src/frontend/gtk4/{core,pages,popups}/`, the narrow neutral shell/control additions needed in `src/frontend/gtk4/api/`, `src/frontend/zenity/`, `Makefile`, `framework/gtk.sh`, tests, packaging desktop entries, and directly related frontend architecture docs.

* **Inputs locked by earlier phases:** Phase 4's `modelSTATE`, 25-entry `cardREGISTRY`, `cardSPEC`, `cardITEM`, `buttonSPEC`, validated `card_loader`, and toolkit-free `StubState` are authoritative. Phase 5's stdlib-only `api_headers.h` and opaque `ui_*` handles own every GTK/Adwaita/GObject/GDK type and all four native dirty-state widget modes. Phase 6 must consume these contracts rather than re-create model, command, loader, config, or widget state.

* **Actions:**

  * Implement `core/widgets.{c,h}` as the only presenter from `cardSPEC`/`buttonSPEC` to `ui_*`. Render every `cardMODE` and `cardITEM_KIND`, load valid system/user drop-in cards through `card_loader_load_default`, preserve explicit capability/backend gating, and apply exclusively through `cards_apply_item` or `button_execute`. A tiny fixed table may handle documented frontend-only local actions such as `desktop-options/pin-desktop`; custom cards must never select it. Phase 8 `CARD_BIND_STUB` controls stay disabled when no frontend/backend implementation exists.

  * Replace the old GObject/GLib `guiIPC` implementation with a pure-C owner around Phase 4 `modelSTATE`. Keep the required `guiIPC`, `pgCTX`, `pgMODULE`, `gpuINFO`, `themePREFS`, and opaque `gtkVIEW` names, but expose no GTK/GLib types through them. Add only stdlib/opaque `ui_*` operations in `api_headers.h` for the root shell, sidebar/stack navigation, neutral controls, values/callbacks, text, and popups; all GTK implementation remains inside `api/`.

  * Refactor `gtk.c`, `view.c`, `frame.c`, `controller.c`, `linker.c`, and `popups.c` into toolkit-free orchestration. Preserve one uniform dirty-state guard for apply/cancel/default, navigation, and close: an uncertain or failed save preserves staged state and never automatically replays. Poll/model refresh remains deadline-bounded, cancellable, non-overlapping, and treats daemon timeout/offline state explicitly.

  * Reduce all ten `pages/pg_*.{c,h}` slices (including the embedded `pg_widgets` desktop section) and all five `popups/*.{c,h}` implementations to thin containers/specialized read-only telemetry samplers over `modelSTATE`, `cardSPEC`, `StubState`, and the presenter. Delete every Phase 5 compatibility alias, including `X3d*`, `X3D*`, `x3d_*`, stale `gui_*` module/popup names, and direct GTK/Adwaita/GLib/GObject calls.

  * Implement `--pin-desktop` in `detached.{c,h}` as a user-only frontend path: allowlisted `cardSPEC.detached_allowed` module IDs, bounded `~/.config/x3d-toggle/gui.conf` values, sanitized geometry, an exact argv-style autostart entry, and Phase 5 X11 sticky/below hints with an explicit unsupported result on Wayland. No shell, Polkit, service, or privileged filesystem operation is involved.

  * Migrate all remaining non-UI placeholders to `extras/stubs/stubs_core.h`. Delete `core/stubs.{c,h}` only after its toast, detached-window, dry-run, profile, SNI, and emergency-override responsibilities are owned by the facade, presenter, `detached`, `StubState`, or a fixed `buttonSPEC`.

  * Implement `src/frontend/zenity/gtk_zenity.{c,h}` and `x3d-toggle-zenity` as bounded pure C. Permit only fixed operations, bounded text/title values, a fixed `/usr/bin/zenity` executable, fixed argv, process-group deadlines, and explicit canceled/unavailable/timeout/error results. Never expose a shell or arbitrary executable/path through the helper.

  * Build `build/frontends/gtk4/x3d-toggle-gui` out-of-tree and copy it to `bin/x3d-toggle-gui`; build `bin/x3d-toggle-zenity` separately. Wire `framework/gtk.sh`, dependencies, and package/install metadata explicitly (no install globs), while retaining GTK/Qt mutual exclusion at host install.

* **Verify:**

  * The following return **zero matches** in `src/frontend/gtk4/{core,pages,popups}/`: toolkit/GLib includes or types (`Gtk`, `Adw`, `GObject`, `GCallback`, `GParamSpec`, `gpointer`, `gboolean`, `guint`, `gchar`, `g_signal_`, `g_timeout_`, `g_source_`, `g_ptr_array_`, `g_string_`), legacy frontend tags (`X3d`, `x3d_`, `X3Dgtk`, stale `gui_*` aliases), and shell/elevation escapes (`pkexec`, `system`, `popen`, `/bin/sh -c`, `g_spawn_command_line`).

  * Every `.c` in `gtk4/{core,pages,popups}/` compiles with C11 plus standard/common/API include paths and **zero** GTK4/Adwaita/GLib pkg-config flags. `api_headers.h` and Phase 6 public module headers also pass C++17 syntax/ABI checks with no toolkit flags.

  * Tests prove all 25 built-ins plus valid drop-ins reach the presenter; unsupported/Phase 8 entries remain disabled; failed or uncertain apply preserves dirty state and blocks save/navigation/close; successful apply/cancel/default and interval teardown are correct; CPU/GPU read-only telemetry remains pure C; pinned config/autostart and Zenity argument/process deadlines are bounded.

  * `make test-gtk`, the full `make gtk` flow, resource/XML validation, `bin/x3d-toggle-gui --help/--version`, an Xvfb/GTK-test launch with the daemon unavailable, and a DESTDIR/package smoke all pass. GUI and Zenity outputs remain unprivileged 0755 binaries with no capability/setuid bits.

### Phase 7 — Optional Qt6 GUI Expansion (Qt6 + Native Plasma 6 & KDialog Support) & Go `//go:embed` Webserver

* **Scope:** `src/frontend/qt6/`, `src/frontend/kdialog/{sni,plasmoid}/`, `src/frontend/webserver/`, `framework/{qt6,kdialog,webserver}.sh`.

* **Actions:** Wire out-of-tree `build/frontends/qt6/` with `widgets.{cpp,hpp}` consuming `common/{cards/,buttons.h}`, plus thin `qt6/pages/` and `qt6/popups/`. Bundle Pathway B native Plasma 6 QML applet (`org.x3d_toggle.plasmoid/{metadata.json,contents/ui/main.qml}`), `sni/sni.{c,h}` (`bin/x3d-sni`), and `bin/x3d-toggle-kdialog` into the `x3d-toggle-qt6` build flow (`framework/qt6.sh` + `framework/kdialog.sh`). Wire `src/frontend/webserver/` (`go.mod`, thin `cmd/x3d-toggle-web/main.go`, `web/`, `core/{tokens.go,http/,translation/}`) with `framework/webserver.sh` staging `core/xui.json` from `build/xui.json` and building `CGO_ENABLED=0` → `bin/x3d-toggle-web`.

* **Verify:** Qt6 builds out-of-tree in `build/frontends/qt6/`; `bin/x3d-toggle-kdialog` and `bin/x3d-sni` compile cleanly; `go build` succeeds with `CGO_ENABLED=0` and embedded `xui.json` + `web/`.

### Phase 8 — Backend Factoring (Phase 6 Leftovers: Network, Profiles, Hysteresis, CPU, Kernel & Audits)

* **Scope:** `src/core/{network,profiles,scheduler,systemd}.c`, `include/{network,profiles,cppc}.h`, `src/runtime/config.c`, `src/runtime/engine/{cppc,modes}.c`, `src/runtime/engine/polling/polling.{c,h}`, `extras/dev/dev-diagnostics.c`, `src/ipc/socket.c`, `packaging/{sysfs.rules,tmpfiles.conf}`.

* **Actions:** Factor `ADVANCED_SET net.ipv4.*` out of `socket.c` into `src/core/network.c` (+ `NET_APPLY_PRESET`); implement `src/core/profiles.c` (`/etc/x3d-toggle.d/profiles/`, `PROFILE *`, `PROC_RULE *`, `EMERGENCY OVERRIDE` wipe); implement hysteresis state machine in `polling.c` (`HYST_*` in `config.c`); implement `SET_DYNAMIC_EPP` & `SET_FLOOR_FREQ` in `cppc.c`; add `SET_ASPM`, `/dev/cpu_dma_latency` FD guard (`scheduler.c`), and `UNIT_BOOT_ENABLE` (`systemd.c`); add `CLOCK_MONOTONIC` switching latency timer (`modes.c`) + `GET_SWITCH_LATENCY` / `DRY_RUN` (`extras/dev/dev-diagnostics.c`).

* **Verify:**

  * `grep -rnE "libdbus|sd-bus|sd_bus|dbus_bus" src/core/ src/runtime/ src/ipc/ src/cli/ src/frontend/common/ src/frontend/gtk4/ include/ packaging/` → **0 matches**.

  * `bin/x3d-toggle-runtime` and `bin/x3d-toggle` compile freestanding (`!GUI_BUILD`) and pass smoke tests for `PROFILE list`, `NET_APPLY_PRESET`, `DRY_RUN`, and `GET_SWITCH_LATENCY`.

### Phase 9 — Frontend De-Stubbing (Wire Live Daemon IPC into `common/` & Optional GUI Expansions)

* **Scope:** `src/frontend/common/{model.c,buttons.c,cards/*.c}`, `src/frontend/gtk4/core/{controller,widgets,detached}.c`, `src/frontend/qt6/lib/controller.cpp`, `extras/stubs/stubs_core.{c,h}`.

* **Actions:** Replace quarantined Phase 6 stub calls (Hysteresis, Profiles & Process Rules, Dynamic EPP & Floor Freq, TCP/Network presets, ASPM & DMA Latency, Systemd boot toggle, native Plasma 6 Plasmoid `kpackagetool6` & SNI toggles, and Latency/Dry-Run audits) with live `X3dIpc` daemon calls in `common/model.c` and card handlers; ensure Dev page degrades gracefully when optional `x3d-toggle-dev` is absent; retain `extras/stubs/stubs_core.{c,h}` strictly as an optional dry-run/dev harness.

* **Verify:** Both GTK4 and Qt6 `bin/x3d-toggle-gui` builds link and exercise live IPC commands with zero broken stub symbols; Dirty-State Safeguard & Save Failure Guard aborts navigation on simulated IPC failure.

### Phase 10 — Build Systems, 5-Package Split `PKGBUILD`, Custom Cards Documentation & Full Linter/Audit Gate

* **Scope:** `Makefile`, `meson.build`, `deploy.sh`, `framework/*.sh`, `install.sh`, `uninstall.sh`, `packaging/PKGBUILD`, `docs/ARCHITECTURE.md`, `docs/CUSTOM_CARDS.md`, `config/cards.d/example.card.conf.disabled`, `README.md`, `docs/x3d-toggle.1.md`, and `popups/docs` viewer entries.

* **Actions:**

  1. Finalize all targets in `Makefile` (preserving `pkg_base` parameterization throughout), `meson.build`, `deploy.sh`, and `framework/*.sh`, and wire the 5-package Arch split `PKGBUILD` (`x3d-toggle` base with XUI preloaded, optional `x3d-toggle-dev`, optional `x3d-toggle-web`, optional `x3d-toggle-gtk4` with Zenity support, and optional `x3d-toggle-qt6` with native Plasma 6 & KDialog support). Permanently configure `Makefile` and `deploy.sh` to build packages out-of-tree via `BUILDDIR="$PWD/../build/src" PKGDEST="$PWD/../build/pkg" SRCDEST="$PWD/../build/src" SRCPKGDEST="$PWD/../build/src" LOGDEST="$PWD/../extras/dev/logging/logs" makepkg -Cc` and redirect `.SRCINFO` generation to `makepkg --printsrcinfo > "$PWD/../build/pkg/.SRCINFO"` so `packaging/` stays completely free of build scratch directories, `.SRCINFO`, logs, and tarballs.

  2. Update `docs/ARCHITECTURE.md` to match the finalized tree and `X3D-Toggle` / `x3d-toggle` repository naming.

  3. **Author `docs/CUSTOM_CARDS.md` (grounded 1:1 in the final wired `card_loader.c` & `cards.h` implementation):**

     * **Drop-in Directories & Precedence:** System-wide `/etc/x3d-toggle.d/cards.d/*.conf` vs. per-user `$XDG_CONFIG_HOME/x3d-toggle/cards.d/*.conf` (`~/.config/x3d-toggle/cards.d/*.conf`), override priority, and enabling/disabling via `.conf` vs. `.conf.disabled`.

     * **Complete INI Key & Primitive Reference:** Exact keys parsed by `card_loader.c` (`id`, `title`, `page` values matching `CardPageId`, `mode` values matching `CardWidgetMode`—`current`/`staged`/`immediate`/`danger`, `detached`, `cap_mask`, and every supported `item.*` type: read-only sensor/sysfs probe, toggle, slider, dropdown, monospace audit/log block, action button).

     * **PolicyKit & Security Rules:** Explicit allowed vs. rejected table (allowlisted `/sys/class/hwmon/`, `/sys/devices/`, `/proc/` read probes with `..` traversal rejection; allowlisted `ipc_proto.h` commands; unprivileged `fork`/`execve` user commands—explaining why raw root writes, `sh -c`, `system()`, and `popen()` are rejected).

     * **Copy-Paste Working Examples:** (a) Read-only `hwmon`/sensor telemetry card, (b) Staged daemon IPC setting card, (c) Detached (`--pin-desktop` / Plasmoid-compatible) quick-action card, plus a brief contributor note on registering a compiled built-in C card in `src/frontend/common/cards/cards.c`.

     * **Validation & Troubleshooting:** How to test/validate a `.conf` card (dry-run/loader diagnostics), common rejection reasons, and confirming identical rendering across GTK4, Qt6, and `--pin-desktop`.

     * Sync `config/cards.d/example.card.conf.disabled` with `docs/CUSTOM_CARDS.md`, install `docs/CUSTOM_CARDS.md` to `/usr/share/doc/x3d-toggle/CUSTOM_CARDS.md` in `x3d-toggle`, register it in the GUI `popups/docs` viewer, and link to it from `README.md` and `docs/x3d-toggle.1.md`.

  4. Run the configured clang, cppcheck, shellcheck, and valgrind developer checks.

* **Verify:** Clean `Makefile` and `meson` builds pass across base CLI (XUI preloaded), optional GTK4+Zenity expansion, optional Qt6+Plasma/KDialog expansion, and Go web targets; `grep -rniE --exclude-dir=.git --exclude="datacube_repository_restructuring_prompt.md" "x3d-toggle-main" .` → **0 matches** (confirming zero vestigial `-main` references remain and `pkg_base` / `$pkgbase` / `x3d-toggle` are used consistently); every INI key and `page`/`mode` value documented in `docs/CUSTOM_CARDS.md` and `config/cards.d/example.card.conf.disabled` matches the exact parser tokens in `src/frontend/common/cards/card_loader.c` (and parses cleanly in a drop-in smoke test); running `cd packaging && BUILDDIR="$PWD/../build/src" PKGDEST="$PWD/../build/pkg" SRCDEST="$PWD/../build/src" SRCPKGDEST="$PWD/../build/src" LOGDEST="$PWD/../extras/dev/logging/logs" makepkg -Cc` and `makepkg --printsrcinfo > "$PWD/../build/pkg/.SRCINFO"` (plus `namcap` if available) reports clean `provides`/`conflicts`, zero file collisions between split packages, and leaves `packaging/` completely free of `src/`, `pkg/`, `.SRCINFO`, tarballs, and logs (`git status --ignored packaging/`); configured developer checks pass cleanly.

* **HARD STOP:** Stop here and hand off to the user for manual testing and verification of the completed restructure before touching Phase 11.

### Phase 11 — \[POST-RESTRUCTURE TODO — MANUAL GATE\] Fix eBPF Loader (`bpf.skel.h`) & Lifecycle / Polling-Fallback Bug

* **Gate:** **DO NOT EXECUTE** until Phases 1–10 are 100% complete and the user has manually verified the restructured build/runtime and explicitly authorized Phase 11.

* **Scope:** `framework/ebpftool.sh`, `src/runtime/engine/bpf/{bpf.c,bpf-user.c,bpf-user.h,bpf.skel.h}`, `src/runtime/service.c`, `Makefile`, `meson.build`, `packaging/PKGBUILD`, `install.sh`, `uninstall.sh`, `docs/ARCHITECTURE.md`.

* **Problems to Fix:**

  1. **Fragile Runtime `bpf.o` Loading:** `src/runtime/engine/bpf/bpf-user.c` currently loads `bpf.o` from disk at runtime (`bpf_object__open_file("/usr/lib/x3d-toggle/bpf.o", NULL)`) and manually queries programs and maps by string names (`"handle_exec"`, `"handle_exit"`, `"events"`).

  2. **Post-First-Run Fallback to Polling:** eBPF works on initial build/first run, then fails to re-attach or silently drops to polling on subsequent runs—audit and eliminate stale `/sys/fs/bpf/` pins (`EEXIST`), leaked/uncleaned `bpf_link` or `ring_buffer` handles on exit, and `ring_buffer__poll()` treating `-EINTR` / `-EAGAIN` as fatal errors.

* **Actions:**

  1. **Skeleton Codegen:** Update `framework/ebpftool.sh`, `Makefile`, and `meson.build` to generate `build/bpf.skel.h` from `build/bpf.o` using `bpftool gen skeleton build/bpf.o > build/bpf.skel.h` (and add symlink `src/runtime/engine/bpf/bpf.skel.h -> ../../../../build/bpf.skel.h` or expose `build/` in include paths).

  2. **Migrate `bpf-user.c` to Type-Safe Skeleton:** `#include "bpf.skel.h"` and replace `bpf_object__open_file()` + string lookups (`"handle_exec"`, `"handle_exit"`, `"events"`) with compile-time type-safe libbpf skeleton calls (`bpf_bpf__open()`, `bpf_bpf__load()`, `bpf_bpf__attach()`, `bpf_bpf__destroy()`, referencing `skel->progs.handle_exec`, `skel->progs.handle_exit`, and `skel->maps.events` directly) so the eBPF bytecode is embedded directly into `bin/x3d-toggle-runtime`.

  3. **Harden Attach/Teardown, Pinning & `ring_buffer__poll()` Loop:**

     * **Zero Stale Pins / Clean FD Ownership:** Do not pin links or maps under `/sys/fs/bpf/` unless strictly required (kernel auto-detaches unpinned `bpf_link` FDs even after `SIGKILL`); if any legacy pins exist under `/sys/fs/bpf/x3d*`, explicitly unlink stale pins before attach.

     * **Deterministic Teardown:** Ensure `ring_buffer__free(rb)` and `bpf_bpf__destroy(skel)` execute on every error path, `SIGINT`/`SIGTERM` shutdown, and config reload (`SIGHUP`) with pointers nulled afterward so double-free or leaked links are impossible.

     * **`-EINTR` / `-EAGAIN` Handling:** In the `ring_buffer__poll()` loop, explicitly retry on `err == -EINTR` (unless shutdown flag is set) and `err == -EAGAIN` instead of treating signal interruption as a fatal eBPF error that forces fallback to polling.

     * **Diagnostics & Limits:** Ensure `RLIMIT_MEMLOCK` (on older kernels) and required capabilities (`CAP_BPF`, `CAP_PERFMON` / `CAP_SYS_ADMIN`) are checked, and log exact `libbpf_strerror()` / `errno` diagnostics on every failure stage (`open`, `load`, `attach`, `ring_buffer__new`, `poll`) instead of silently dropping to polling.

  4. **Cleanup Obsolete Disk `bpf.o` Installs:** Remove the runtime installation of `/usr/lib/x3d-toggle/bpf.o` from `packaging/PKGBUILD`, `install.sh`, and `uninstall.sh` (keeping `build/bpf.o` strictly as a build-time intermediate artifact) and update `docs/ARCHITECTURE.md`.

* **Verify:**

  * `grep -rnE "bpf_object__open_file|/usr/lib/x3d-toggle/bpf\.o" src/runtime/ packaging/ install.sh uninstall.sh` → **0 matches**.

  * `bin/x3d-toggle-runtime` compiles cleanly with embedded `build/bpf.skel.h`, attaches `handle_exec`/`handle_exit`, and streams `events` with no external `bpf.o` on disk.

  * **Multi-Restart Stability Gate:** Start `x3d-toggle-runtime`, verify live eBPF events, stop cleanly (`SIGTERM`), restart, trigger `SIGHUP`/signal interrupts, kill abruptly (`SIGKILL`), and restart again across 3+ consecutive runs—confirm eBPF stays attached and streaming every time with **zero** `EEXIST` errors, **zero** leaked links/pins, and **zero** unexpected fallback to polling.