# ARCHITECTURE.md

## AMD x3D V-Cache Technology Optimizer

### Toggle Control - Community Edition

* Pure freestanding C implementation for core, CLI, IPC, runtime, and shared frontend common (`include/libc.h` + `src/core/libc.c` syscall wrappers)
* Modular Structure
  * Achieved by vertical Model-View-Controller Hierarchy
* Policy of Least Privilege (udev via MAC)
* Mode switching is automated via the Runtime Service which complements the native CPPC
    driver
  * fallback Polling Heuristics Logic
  * eBPF deterministic detection
  * Gamelist database
  * Pure AMD (`amdgpu`) GPU IRQ CCD-mask steering (`cache` -> frequency CCD mask; `frequency`/`dual`/`default`/`auto`/`reset` or `--no-irq` -> full CPU mask)
* Per-process workload policy engine (`src/core/policy.c`, `x3d-toggle run`, `x3d-toggle-run`) applying deterministic CCD affinity, `sched_setscheduler`, `setpriority`, and `ioprio_set` across `gaming`, `unrestricted`, `frequency`, and `workstation` profiles without forcing global mode switches
* Providing fast CLI command to switch vcache persistent modes
* Providing user with optional graphical UX experiences
  * XUI - CLI environment
  * GTK4/libadwaita, Qt6, KDialog (with animal iconography), native SNI (Freedesktop `-symbolic` icons + zero-QSS/CSS system theming), optional KDE Plasma 6 Plasmoid (`org.x3dtoggle.plasmoid`), and Go WebUI frontends sharing common cards and visualizer geometry
  * Logging Ability
* UNIX Domain Socket for IPC
* Polkit for fallback conditions
* Optional Developer Environment (`INSTALL_DEV ?= 0`; installed only via `make install-dev`, `INSTALL_DEV=1`, `deploy.sh --dev|--full`, or `setup.sh` Developer Mode)

## Phase 10 Distribution Layout

The Arch split has six explicit package owners. Plasma/Kirigami/QML dependencies
are isolated exclusively inside the optional `x3d-toggle-plasmoid` package so
`x3d-toggle-qt6` stays lightweight (`qt6-base`, `qt6-svg`, `layer-shell-qt`):

| Package | Owned payload |
| --- | --- |
| `x3d-toggle` | Base CLI/runtime, XUI, generated configuration, cards/profiles, system policies/services, framework/base tools, shared assets, main `x3d-toggle.desktop`, `hicolor/256x256/apps/x3d-toggle-hero.png`, Freedesktop `-symbolic` status icons (`hicolor/scalable/status/`), man page, and `CUSTOM_CARDS.md` |
| `x3d-toggle-dev` | Developer toolsets, debug observer unit, and its dedicated Polkit rule |
| `x3d-toggle-web` | Go HTTPS remote UI and `x3d-toggle-web.service` |
| `x3d-toggle-gtk4` | `x3d-toggle-gtk4`, native GTK4/Libadwaita `x3d-toggle-zenity`, and Zenity desktop entry |
| `x3d-toggle-qt6` | `x3d-toggle-qt6`, KDialog (`x3d-toggle-kdialog`), pure-C `x3d-sni` tray launcher, and KDialog desktop entry |
| `x3d-toggle-plasmoid` | Optional native KDE Plasma 6 KPackage (`org.x3dtoggle.plasmoid`) and Qt6 QML IPC plugin (`org.x3dtoggle.ipc` / `libx3dtoggle_ipc_plugin.so`) |

Base `x3d-toggle` owns `/usr/share/applications/x3d-toggle.desktop` and the
hicolor `x3d-toggle-hero.png` icon so `x3d-toggle-gtk4` and `x3d-toggle-qt6`
remain cleanly co-installable with zero file overlap. Build roots are
overridable; package staging uses explicit per-package Make targets
(`install-base`, `install-dev`, `install-gtk4`, `install-qt6`,
`install-plasmoid`, `install-web`) and never discovers install files with shell
globs. When `org.x3dtoggle.plasmoid` is active, it holds an atomic `flock` on
`$XDG_RUNTIME_DIR/x3d-toggle/plasmoid.lock` so standalone Qt6/GTK4 SNI trays
automatically suppress duplicate icons without introducing any D-Bus service.

```text
x3d-toggle
├── assets /
│   ├── amd.svg
│   ├── ryzen.jpeg
│   ├── ryzen.jpg
│   ├── ryzenlogo.svg
│   ├── ryzen.svg
│   ├── logo.jpg
│   ├── logo.png
│   ├── hero.png
│   ├── logo.svg
│   └── fonts /
│       ├── Cinzel-VariableFont_wght.ttf
│       ├── Inter-Italic-VariableFont_opsz,wght.ttf       
│       ├── Inter-VariableFont_opsz,wght.ttf
│       └── ShareTechMono-Regular.ttf
│
├── bin / * .gitignore individual files              # Compiled Binaries
│   ├── x3d-toggle-runtime                                Runtime Service (Controller) Binary
│   ├── x3d-toggle-gtk4                                   GTK4/Libadwaita Frontend Binary (optional, co-installable)
│   ├── x3d-toggle-qt6                                    Qt6 Frontend Binary (optional, co-installable)
│   ├── x3d-toggle-kdialog                                KDialog Frontend Binary (optional)
│   ├── x3d-sni                                           Pure-C StatusNotifierItem Tray Launcher (optional)
│   ├── x3d-toggle-zenity                                 Native GTK4/Libadwaita Zenity Control Panel (optional)
│   ├── x3d-toggle-run                                    Runner Binary
│   ├── x3d-toggle                                        Toggle Binary
│   └── x3d-toggle-web                                    Go HTTPS Remote UI Binary (optional)
│   
├── build / * .gitignore individual files            # Build / Generated Artifacts
│   ├── bpf.o                                         # Build-only BTF object
│   ├── bpf.skel.h                                    # Embedded into runtime
│   ├── ccd.c
│   ├── ccd.h
│   ├── config.h
│   ├── runtime.conf
│   ├── irq_rules.stamp
│   ├── vmlinux.h                                     # Selected build root BTF
│   ├── tokens.json                                  # XUI Token
│   ├── gtk_resources.c
│   ├── xui.c                                        # Preloaded/compiled into base x3d-toggle CLI & shared by frontends
│   ├── frontends /
│   │   ├── xui.json                                 # Generated from webserver.sh (symlinked to staged file in webserver/core)
│   │   ├── xui.h                                    # Core XUI abstraction
│   │   ├── gtk /                                    # Out-of-tree GTK4 build objects
│   │   └── qt6 /                                    # Out-of-tree Qt6 CMake build dir
│   │
│   ├── src /                                         # Out-of-tree makepkg staging/source
│   └── pkg /                                         # Out-of-tree packages + .SRCINFO
│   
├── config /                                          # Runtime Default Configurations (/etc/x3d-toggle.d/)
│   ├── games.conf
│   ├── irq.conf
│   ├── networking.conf
│   ├── advanced.conf
│   └── settings.conf
│   
├── extras /   
│   ├── dev /                                         # Developer Environment (optional)
│   │   ├── dev-install.sh
│   │   ├── dev-README.md
│   │   ├── dev-uninstall.sh
│   │   ├── logging /   .gitignore individual files   # Journaling and Auditing Dumps
│   │   │   ├── audits /
│   │   │   ├── coredump /
│   │   │   └── logs /
│   │   │
│   │   ├── sandbox /                                 # Sandboxed Installation Environment (optional)
│   │   │   └── ide-install.json
│   │   │
│   │   └── sdk /                                     # [NEW] x3d-toggle.pc.in, IPC protocol docs
│   │    
│   ├── stubs /                                       # [NEW] Toolkit-agnostic Phase 6 stubs & dry-run harness
│   │    └──  stubs_core.c / stubs_core.h
│   │
│   └── toolsets /                                    # Toolbox - assortment of developer toolsets
│       ├── archive.sh
│       ├── coredump.sh
│       ├── debug.sh
│       ├── reset.sh
│       ├── rotate.sh
│       ├── networking.sh
│       └── codeql /    .gitignore folder
│           ├── codeql-config.yml
│           └── install-deps.sh
│    
├── docs /                                            # Documentation Vault
│   ├── ARCHITECTURE.md
│   ├── CUSTOM_CARDS.md
│   ├── CHANGELOG.md
│   ├── DISCLAIMER
│   ├── LAYOUT.md
│   ├── ROADMAP.md
│   ├── SCRATCHPAD.md   .gitignore file
│   ├── x3d-toggle.1
│   └── x3d-toggle.1.md
│
├── include /                                         # Public & Core Headers
│   ├── affinity.h
│   ├── aod.h
│   ├── ccd.h -> ../build/ccd.h
│   ├── cli.h
│   ├── cppc.h
│   ├── desktop.h
│   ├── detection.h
│   ├── runtime.h
│   ├── error.h
│   ├── games.h
│   ├── ipc.h
│   ├── ipc_proto.h
│   ├── irq.h
│   ├── libc.h                                        # Internal syscall/stdlib layer (incl. sched/prio/ioprio)
│   ├── misc.h
│   ├── modes.h
│   ├── network.h
│   ├── policy.h                                      # Per-process workload policy engine API
│   ├── profiles.h
│   ├── scheduler.h
│   ├── server.h
│   ├── status.h
│   ├── systemd.h
│   ├── sysfs.h
│   └── xui.h -> ../build/xui.h
│   
├── packaging /                                       # System Integration
│   ├── 50-x3d-service.rules
│   ├── org.x3d_toggle.commands.policy                # Authorization-only IPC actions
│   ├── x3d-toggle-debug.service                      # Optional service-owned dev observer
│   ├── PKGBUILD
│   ├── sysfs.rules
│   ├── sysusers.conf
│   ├── tmpfiles.conf
│   ├── x3d-toggle.desktop
│   ├── x3d-toggle.install           
│   ├── x3d-toggle-web.service
│   ├── x3d-toggle.service
│   
├── framework /                                       # Scripts to build and generate aspects of program
│   ├── assets.sh
│   ├── ccd.sh
│   ├── config.sh
│   ├── ebpftool.sh
│   ├── framework.sh                                  # Master Orchestator of Scripts
│   ├── kdialog.sh
│   ├── qt6.sh
│   ├── gtk.sh
│   ├── webserver.sh
│   ├── irq.sh
│   ├── policies.sh
│   └── xui.sh
│      
├── src /
│   ├── core /                                        # Freestanding Model Backend (internal libc.h only)
│   │   ├── aod.c
│   │   ├── affinity.c
│   │   ├── desktop.c                                  # Per-UID desktop widget & SNI policy persistence
│   │   ├── error.c
│   │   ├── games.c
│   │   ├── irq.c                                      # Pure AMD (amdgpu) IRQ CCD-mask steering & audit
│   │   ├── libc.c                                     # _start -> runtime_entry bootstrap + Linux x86-64 syscalls
│   │   ├── network.c                                  # Fixed transactional network presets
│   │   ├── policy.c                                   # Per-process workload profiles (gaming/unrestricted/frequency/workstation)
│   │   ├── profiles.c                                 # Atomic profiles and process-rule routing
│   │   ├── scheduler.c                                # BORE/EEVDF profiles, ASPM/DMA latency, and sched_ext BORE bypass/re-apply
│   │   ├── status.c                                   # Telemetry snapshot, zero-D-Bus service conflict detection, and sched_ext sysfs/proc probe
│   │   ├── stress.c
│   │   ├── sysfs.c
│   │   └── systemd.c
│   │   
│   ├── cli /                                         # Command Line Interface Base
│   │   ├── cli.c
│   │   ├── dialog.c                                  (might be depreciated or replace as linker for xui tokens)
│   │   ├── misc.c
│   │   ├── toggle.c
│   │   └── run.c
│   │   
│   ├── ipc /                                         # Privilege Elevation Subsystem
│   │   ├── socket.c                                      (UNIX domain socket)
│   │   ├── transport.c                                   (layer/fallback)
│   │   └── worker.c                                      (unified IPC client)
│   │   
│   ├── runtime /                                     # Automation Runtime Backend
│   │   ├── engine
│   │   │   ├── bpf /
│   │   │   │   ├── bpf.c                              # Kernel-side tracepoints
│   │   │   │   └── bpf-user.{c,h}                    # Skeleton owner
│   │   │   │ 
│   │   │   ├── polling /
│   │   │   │   └── polling.{c,h}
│   │   │   ├── detection.c                            # Exclusive engine manager
│   │   │   │
│   │   │   ├── cppc.c
│   │   │   ├── modes.c
│   │   │   └── steam.h
│   │   │       
│   │   ├── config.c
│   │   ├── service.c
│   │   ├── server.c                    # IPC subscriber registry + bounded embedded HTTPS backend
│   │   ├── session.{c,h}               # Isolated OpenSSL TLS & POSIX thread lifecycle bridge
│   │   └── diagnostics.c
│   │   
│   └── frontend /
│       ├── common /                                  # Shared pure-C ViewModel & telemetry (internal libc.h only)
│       │   ├── model.{c,h}
│       │   ├── cpu_telemetry.{c,h}                    # Shared CPU/CCD/temp/PPT sampling
│       │   ├── gpu_telemetry.{c,h}                    # Shared DRM/hwmon GPU sampling
│       │   ├── telemetry_visual.{c,h}                 # Shared 7-mode visualizer data & geometry contract
│       │   ├── desktop_session.{c,h}                  # Bounded user-session SNI/Plasmoid realization
│       │   ├── cards /
│       │   │   ├── cards.{c,h}                       # 27-card registry and pure-C presenter contract
│       │   │   ├── card_loader.{c,h}                 # Bounded INI loader + Phase 3 IPC validation
│       │   │   ├── card_switcher.{c,h}               # Reusable quick mode switcher
│       │   │   ├── card_policy.c                     # Per-process workload policies (gaming/unrestricted/frequency/workstation)
│       │   │   ├── card_layout.c                     # Card Behavior (columns 1–4 & Card Repositioning)
│       │   │   ├── card_gpu.c                        # GPU Dashboard
│       │   │   ├── card_cpu.c                        # CPU Dashboard
│       │   │   ├── card_irq.c                        # Pinning / Affinity Topology Map
│       │   │   ├── card_aod.c                        # AOD-WMI Interface
│       │   │   ├── card_status.c                     # Service Status
│       │   │   ├── card_system.c                     # System Profile
│       │   │   ├── card_about.c                      # Program and Author Information
│       │   │   ├── card_modes.c                      # Manual CCD Hardware Modes
│       │   │   ├── card_vectors.c                    # IRQ Vector Control
│       │   │   ├── card_topology.c                   # CCD / Die Topology Map
│       │   │   ├── card_verification.c               # Live IRQ / CCD Readout
│       │   │   ├── card_behavior.c                   # Service Behavior
│       │   │   ├── card_lifecycles.c                 # Service Lifecycle Modes
│       │   │   ├── card_networking.c                 # Network / Server Settings
│       │   │   ├── card_hysteresis.c                # Load / Polling Hysteresis
│       │   │   ├── card_kernel.c                    # 10 Kernel Controls
│       │   │   ├── card_clang.c                     # 7 Clang-Tidy Toggles
│       │   │   ├── card_valgrind.c                  # Valgrind Runtime Analysis
│       │   │   ├── card_cppcheck.c                  # 7 Cppcheck Toggles
│       │   │   ├── card_logger.c                    # Journal / Audit Controls
│       │   │   ├── card_games.c                     # Game Detection Profile
│       │   │   ├── card_manager.c                   # Live process/profile management
│       │   │   ├── card_interface.c                 # Theme Manager
│       │   │   └── card_options.c                   # Widgets / SNI + Safety
│       │   │
│       │   ├── buttons.{c,h}                         # Reset, External, Systemd Unit / Service Boot Persistence, Advanced Options, Developer Options, UI Override
│       │   │
│       │   └── xui_adapter.{c,h}                     # XUI frontend for CLI (Standard base package)
│       │
│       ├── gtk4 /                                    # GTK4 Frontend Package (Optional)
│       │   ├── core /                                # Toolkit-agnostic C views/controllers (api_headers.h + xui_adapter.h)
│       │   │   ├── gtk.c
│       │   │   ├── controller.{c,h}
│       │   │   ├── client.{c,h}                       # Pure-C guiIPC owner and serialized request queue
│       │   │   ├── frame.{c,h}
│       │   │   ├── popups.{c,h}
│       │   │   ├── linker.{c,h}
│       │   │   ├── view.{c,h}                          # Opaque gtkVIEW shell
│       │   │   ├── detached.{c,h}
│       │   │   └── widgets.{c,h}                       # cardSPEC/buttonSPEC -> semantic facade presenter
│       │   │
│       │   ├── api /                                 # ONLY dir allowed to include gtk4/adwaita/glib headers
│       │   │   ├── api_headers.h                     # Public opaque app/shell/window/dialog/widget/control API
│       │   │   ├── api_internal.h                    # Private GTK/GObject declarations
│       │   │   ├── api_common.c                      # App lifecycle, resources, CSS, timers, X11 hints
│       │   │   ├── api_widgets.c                     # Native widget modes + primitive builders
│       │   │   └── api_popups.c                      # Adw dialogs/windows/toasts + external hook
│       │   │   
│       │   ├── pages /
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
│       │   │
│       │   ├── popups /
│       │   │   ├── popup_baselines.{c,h}
│       │   │   ├── popup_docs.{c,h}
│       │   │   ├── popup_profiles.{c,h}
│       │   │   ├── popup_style.{c,h}
│       │   │   └── popup_topology.{c,h}
│       │   │
│       │   └── resources/           
│       │       ├── theme.css 
│       │       ├── theme-imperial.css
│       │       ├── theme-lact.css
│       │       ├── theme-adaptive.css
│       │       ├── gtk.gresource.xml
│       │       └── x3d-toggle.ui
│       │
│       ├── qt6/                                      # KDE/Plasma Qt6 Frontend (shared cards + visual parity with GTK4)
│       │   ├── lib/
│       │   │   ├── main.cpp
│       │   │   ├── controller.{cpp,hpp}
│       │   │   ├── theme.{cpp,hpp}                    # Theme palettes & QSS parity with GTK4 themes
│       │   │   ├── view.{cpp,hpp}
│       │   │   └── widgets.{cpp,hpp}                  # Universal presenter (SweepButton, 3-col pill grids, card contracts)
│       │   │
│       │   ├── pages/                                # [NEW] page containers mounting common/{cards,buttons}/ via qt_widgets.hpp
│       │   │   ├── pg_config.cpp
│       │   │   ├── pg_config.hpp
│       │   │   ├── pg_cpu.cpp
│       │   │   ├── pg_cpu.hpp
│       │   │   ├── pg_service.cpp
│       │   │   ├── pg_service.hpp
│       │   │   ├── pg_dashboard.cpp
│       │   │   ├── pg_dashboard.hpp
│       │   │   ├── pg_dev.cpp
│       │   │   ├── pg_dev.hpp
│       │   │   ├── pg_extras.cpp
│       │   │   ├── pg_extras.hpp
│       │   │   ├── pg_gpu.cpp
│       │   │   ├── pg_gpu.hpp
│       │   │   ├── pg_profile.cpp
│       │   │   ├── pg_profile.hpp
│       │   │   ├── pg_thread.cpp
│       │   │   ├── pg_thread.hpp
│       │   │   ├── pg_widgets.cpp
│       │   │   └── pg_widgets.hpp
│       │   │
│       │   ├── popups/                               # Native Qt6 live policy dialogs
│       │   │   ├── popup_baselines.cpp
│       │   │   ├── popup_floor.cpp
│       │   │   ├── popup_profiles.cpp
│       │   │   ├── popup_style.cpp
│       │   │   ├── popup_telemetry.cpp
│       │   │   └── popup_topology.cpp
│       │   │
│       │   └── CMakeLists.txt
│       │
│       ├── kdialog/                                  # Optional KDE KDialog and SNI launcher helper
│       │   ├── x3d-toggle-kdialog.desktop
│       │   ├── qt_kdialog.cpp
│       │   ├── qt_kdialog.hpp
│       │   └── sni/
│       │       ├── sni_launcher.c
│       │       └── sni_launcher.h
│       │
│       ├── plasmoid/                                 # Optional native KDE Plasma 6 Plasmoid & QML IPC plugin
│       │   ├── CMakeLists.txt
│       │   ├── metadata.json                         # KPackage Id: org.x3dtoggle.plasmoid
│       │   ├── plugin/
│       │   │   ├── qmldir                            # Module org.x3dtoggle.ipc 1.0
│       │   │   ├── plugin.cpp
│       │   │   ├── plasmoid_ipc_bridge.cpp           # Background IPC worker + atomic flock guard
│       │   │   └── plasmoid_ipc_bridge.hpp
│       │   ├── contents/
│       │   │   ├── config/
│       │   │   │   ├── config.qml
│       │   │   │   └── main.xml
│       │   │   └── ui/
│       │   │       ├── main.qml
│       │   │       ├── CompactRepresentation.qml
│       │   │       ├── FullRepresentation.qml
│       │   │       └── configGeneral.qml
│       │   └── tests/
│       │       └── plasmoid_ipc_test.cpp
│       │
│       ├── zenity/                                   # Optional Non-KDE Zenity helper (Pure C)
│       │   ├── x3d-toggle-zenity.desktop
│       │   ├── gtk_zenity.c
│       │   └── gtk_zenity.h
│       │
│       └── webserver/                                # Separate Go //go:embed HTTPS remote UI, zero cgo
│           ├── go.mod
│           ├── cmd/
│           │   └── x3d-toggle-web/
│           │       └── main.go                       # Thin CLI/server bootstrapper ONLY
│           ├── web/                                  # [NEW] Embedded static frontend assets (//go:embed)
│           │   ├── embed.go
│           │   ├── index.html
│           │   ├── app.css
│           │   └── app.js
│           └── core/
│               ├── tokens.go                         # Uses //go:embed xui.json
│               ├── xui.json                          # * .gitignore file (staged from build/xui.json by framework/webserver.sh)
│               ├── http/                             # [NEW] HTTP route handlers, JSON API & SSE telemetry stream
│               │   ├── router.go
│               │   ├── handlers.go
│               │   └── sse.go
│               └── translation/                      # Verified HTTPS proxy to embedded runtime backend only
│   
├── CODE_OF_CONDUCT.md
├── compile_commands.json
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
    
### 🧩  Component Breakdown  🧩

#### **1. Backend (Model) & Internal `libc`**

  * The Backend handles all raw interactions with the Linux kernel via `amd-x3d-vcache` sysfs nodes, `amd_pstate`, `amdgpu` IRQ affinity masks, and per-process scheduling syscalls (`sched_setaffinity`, `sched_setscheduler`, `setpriority`, `ioprio_set`).
  * Core, CLI, IPC, runtime (except the isolated OpenSSL/pthread bridge in `src/runtime/session.c`), and `src/frontend/common/` compile against `include/libc.h` / `src/core/libc.c` with zero direct external library `#include <...>` dependencies.
  * `x3d-toggle-runtime` embeds `bpf.skel.h` and prefers eBPF process detection; a failed BPF stage is completely torn down before an exclusive polling-only fallback is selected.
  * `src/core/irq.c` manages pure AMD (`amdgpu`) GPU IRQ steering: `cache` mode steers GPU IRQs across the full frequency CCD mask (`ccd_freq_mask`), while `frequency`, `dual`, `default`, `auto`, `reset`, or `--no-irq` deterministically restore the full CPU mask (`0-(N-1)`). `irq_gpu_audit()` exposes the live steering verdict and zero-D-Bus `irqbalance` status to `x3d-toggle status` and `x3d-toggle irq-status`.
  * `src/core/status.c` performs zero-D-Bus, zero-subprocess host detection on each telemetry tick:
    * **Service Conflict Detection (`status_detect_conflicts`):** Reads Cgroup v2 `cgroup.procs` for `irqbalance.service`, `ananicy-cpp.service`, and per-UID `gamemoded.service` (with `/proc/[0-9]*/comm` fallback), plus merges `/etc/gamemode.ini` and user `gamemode.ini` to flag `gamemode_renice_active` only when `gamemoded` is active and `renice > 0`.
    * **`sched_ext` Detection (`status_detect_sched_ext`):** Reads `/sys/kernel/sched_ext/state`, uses `/sys/kernel/sched_ext/enable_seq` for change-driven `/sys/kernel/sched_ext/root/ops` lookups, and checks `/proc/self/sched` (`ext.enabled : 1`) to distinguish full-switch from partial-mode schedulers.
  * `src/core/scheduler.c` and `src/ipc/socket.c` (`ADVANCED_SET`) bypass fair-class BORE/CFS sysctl writes while full-switch `sched_ext` is active while preserving saved BORE config; `src/runtime/service.c` detects `enabled` → `disabled` watchdog fallbacks on the next polling tick and automatically re-applies saved BORE tunables via `scheduler_reapply_saved_bore()`.
  * `src/core/policy.c` powers `x3d-toggle run` and `x3d-toggle-run`, letting users launch concurrent processes on opposite CCDs (`gaming`, `unrestricted`, `frequency`, `workstation`) without forcing a global mode switch.

#### **2. Conductor / Runtime Service (Controller)**

  *The runtime service acts as the centralized brain (Controller). `detection.c` owns exactly one detector: skeleton-backed BPF events or bounded procfs polling. Common CPU telemetry and hysteresis consume that detector's result, so the two process detectors never run together.

#### **3. Failsafe & Emergency Restoration**

  * A critical safety layer implemented in `sysfs.c` and enforced by `systemd.c` and `error.c`. If the runtime service crashes or encounters terminal hardware state loss, an **async-signal-safe** routine forces the CPU back to "Balanced/Auto" mode using low-level syscalls.

#### **4. XUI (Shared View Layer)**

  * A unique feature of V2 is the **XUI** system. To ensure that the CLI, Runtime Service, and WebUI all speak the same "visual language," the UI tokens (icons, colors, and step-formatting) are defined once in `framework/xui.sh`. During compilation, these are injected into shared C headers and source files (`build/xui.{c,h}`), and `framework/webserver.sh` stages the JSON tokens for Go. `xui_use_color()` and `xui_use_emoji()` automatically strip ANSI escapes and fall back to ASCII tags (`[OK]`, `[ERR]`, `[WARN]`, `[INFO]`) for non-TTY/piped streams, `NO_COLOR`, or `TERM=dumb`.

#### **5. Frontend (View)**

  * Frontends are modular and interchangeable. The primary `x3d-toggle` CLI routes commands through an IPC socket (`socket.c`) to the active runtime service, ensuring that manual overrides are handled gracefully and persistently.
  * Both GTK4 and Qt6 desktop frontends share persistent per-column card layout preferences (`~/.config/x3d-toggle/card-layout.conf`) with title-bar drag-and-drop **Card Repositioning**, and perform GUI-only `$PATH` discovery and detached user-session launching for optional external tools (`LACT`, `CoreCtrl`, `scx-manager`, `cachyos-kernel-manager`) without exposing external GUI knowledge to `x3d-toggle-runtime` or the CLI.

#### **6. God-File Mode**

  * DISABLED!

#### **Copyright ©️ 2026 Pyrotiger - License: GPLv3**
