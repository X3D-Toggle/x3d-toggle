# ARCHITECTURE.md

## AMD x3D V-Cache Technology Optimizer

### Toggle Control - Community Edition

* Pure POSIX C implementation for backend
* Modular Structure
  * Achieved by vertical Model-View-Controller Hierarchy
* Policy of Least Privilege (udev via MAC)
* Mode switching is automated via Daemon which compliments the native CPPC
    driver
  * fallback Polling Heuristics Logic
  * eBPF deterministic detection
  * Gamelist database
* Providing fast CLI command to switch vcache persistent modes
* Providing user with optional graphical UX experiences
  * XUI - CLI environment
  * Logging Ability
* UNIX Domain Socket for IPC
* Polkit for fallback conditions

```text
x3d-toggle
├── assets /
│   ├── x3d-amd.svg
│   ├── x3d-ryzen.jpeg
│   ├── x3d-ryzen.jpg
│   ├── x3d-ryzenlogo.svg
│   ├── x3d-ryzen.svg
│   ├── x3d-toggle.jpg
│   ├── x3d-toggle.png
│   ├── x3d-hero.png
│   ├── x3d-toggle.svg
│   └── fonts /
│       ├── Cinzel-VariableFont_wght.ttf
│       ├── Inter-Italic-VariableFont_opsz,wght.ttf       
│       ├── Inter-VariableFont_opsz,wght.ttf
│       └── ShareTechMono-Regular.ttf
│
├── bin / * .gitignore individual files              # Compiled Binaries
│   ├── x3d-toggle-runtime                                        Daemon (Controller) Binary
│   ├── x3d-toggle-gui                                    GTK/Qt6 Frontend Binary (optional + conflict check)
│   ├── x3d-toggle-kdialog                                KDialog Frontend Binary (optional)
│   ├── x3d-toggle-zenity                                 Zenity Frontend Binary (optional)             
│   ├── x3d-toggle-run                                    Runner Binary
│   ├── x3d-toggle                                        Toggle Binary
│   └── x3d-toggle-web                                    Web Interface Binary (optional)
│   
├── build / * .gitignore individual files            # Build / Generated Artifacts
│   ├── bpf.o
│   ├── bpf.skel.h
│   ├── bpf.skel.c
│   ├── bpf.skel.lo
│   ├── ccd.c
│   ├── ccd.h
│   ├── config.h
│   ├── server.json
│   ├── daemon.conf
│   ├── irq_rules.stamp
│   ├── vmlinux.h                                    # Ensure -Ibuild is passed 
│   ├── tokens.json                                  # XUI Token
│   ├── gtk_resources.c
│   ├── xui.c                                        # Preloaded/compiled into base x3d-toggle CLI & shared by frontends
│   ├── frontends /
│   │   ├── xui.json                                 # Generated from webserver.sh (symlinked to staged file in webserver/core)
│   │   ├── xui.h                                    # Core XUI abstraction
│   │   ├── gtk /                                    # Out-of-tree GTK4 build objects
│   │   └── qt6 /                                    # Out-of-tree Qt6 CMake build dir
│   │
│   └── tarballs /                                    # Compiled Tarballs and source archives
│   
├── config /                                          # Daemon Default Configurations (/etc/x3d-toggle.d/)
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
│   ├── CHANGELOG.md
│   ├── DISCLAIMER
│   ├── LAYOUT.md
│   ├── ROADMAP.md
│   ├── SCRATCHPAD.md   .gitignore file
│   ├── x3d-toggle.1
│   └── x3d-toggle.1.md
│
├── include /                                         # Public & Core Headers
│   ├── aod.h
│   ├── ccd.h -> ../build/ccd.h
│   ├── cli.h
│   ├── cppc.h
│   ├── runtime.h
│   ├── error.h
│   ├── games.h
│   ├── ipc.h
│   ├── ipc_proto.h
│   ├── irq.h
│   ├── libc.h
│   ├── misc.h
│   ├── modes.h
│   ├── scheduler.h
│   ├── server.h
│   ├── status.h
│   ├── systemd.h
│   ├── sysfs.h
│   └── xui.h -> ../build/xui.h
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
│   ├── core /                                        # Freestanding Model Backend
│   │   ├── aod.c
│   │   ├── affinity.c
│   │   ├── error.c
│   │   ├── games.c
│   │   ├── irq.c
│   │   ├── libc.c
│   │   ├── scheduler.c
│   │   ├── status.c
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
│   ├── runtime /                                     # Automation Daemon Backend
│   │   ├── engine
│   │   │   ├── bpf /
│   │   │   │   ├── bpf.{c,h}                             -> ../../../../build/bpf.h
│   │   │   │   ├── bpf-user.{c,h}                    # Uses -Ibuild from bpf.skel.h
│   │   │   │   └── vmlinux.h
│   │   │   │ 
│   │   │   ├── polling /
│   │   │   │   └── polling.{c,h}
│   │   │   │
│   │   │   ├── cppc.c
│   │   │   ├── modes.c
│   │   │   └── steam.h
│   │   │       
│   │   ├── config.c
│   │   ├── service.c
│   │   ├── server.c                    # Headless CLI backend server- UNIX socket
│   │   └── diagnostics.c
│   │   
│   └── frontend /
│       ├── common /
│       │   ├── model.{c,h}
│       │   ├── cards /
│       │   │   ├── cards.{c,h}                       # 25-card registry and pure-C presenter contract
│       │   │   ├── card_loader.{c,h}                 # Bounded INI loader + Phase 3 IPC validation
│       │   │   ├── card_switcher.{c,h}               # Reusable quick mode switcher
│       │   │   ├── card_gpu.c                        # GPU Dashboard
│       │   │   ├── card_cpu.c                        # CPU Dashboard
│       │   │   ├── card_irq.c                        # Pinning / Affinity Topology Map
│       │   │   ├── card_aod.c                        # AOD-WMI Interface
│       │   │   ├── card_status.c                     # Daemon Service Status
│       │   │   ├── card_system.c                     # System Profile
│       │   │   ├── card_about.c                      # Program and Author Information
│       │   │   ├── card_modes.c                      # Manual CCD Hardware Modes
│       │   │   ├── card_vectors.c                    # IRQ Vector Control
│       │   │   ├── card_topology.c                   # CCD / Die Topology Map
│       │   │   ├── card_verification.c               # Live IRQ / CCD Readout
│       │   │   ├── card_behavior.c                   # Daemon Service Behavior
│       │   │   ├── card_lifecycles.c                 # Daemon Lifecycle Modes
│       │   │   ├── card_networking.c                 # Network / Server Settings
│       │   │   ├── card_hysteresis.c                # Load / Polling Hysteresis
│       │   │   ├── card_kernel.c                    # 10 Kernel Controls
│       │   │   ├── card_clang.c                     # 7 Clang-Tidy Toggles
│       │   │   ├── card_valgrind.c                  # Valgrind Runtime Analysis
│       │   │   ├── card_cppcheck.c                  # 7 Cppcheck Toggles
│       │   │   ├── card_logger.c                    # Journal / Audit Controls
│       │   │   ├── card_games.c                     # Game Detection Profile
│       │   │   ├── card_manager.c                   # Process / Snapshot Placeholders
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
│       │   │   ├── ipc.{c,h}                          # Pure-C guiIPC owner over modelSTATE
│       │   │   ├── frame.{c,h}
│       │   │   ├── popups.{c,h}
│       │   │   ├── linker.{c,h}
│       │   │   ├── view.{c,h}                          # Opaque gtkVIEW shell
│       │   │   ├── detached.{c,h}
│       │   │   └── widgets.{c,h}                       # cardSPEC/buttonSPEC -> ui_* presenter
│       │   │
│       │   ├── api /                                 # ONLY dir allowed to include gtk4/adwaita/glib headers
│       │   │   ├── api_headers.h                     # Public stdlib-only opaque ui_* API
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
│       ├── qt6/                                      # KDE/Plasma Qt6 Frontend (Generated from build/qt6/)
│       │   ├── lib/
│       │   │   ├── main.cpp
│       │   │   ├── qt_controller.cpp
│       │   │   ├── qt_controller.hpp
│       │   │   ├── qt_view.cpp
│       │   │   ├── qt_view.hpp
│       │   │   ├── qt_widgets.cpp                    # [NEW] Universal formatter parsing common/{cards,buttons}/ natively
│       │   │   └── qt_widgets.hpp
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
│       │   ├── popups/                               # [NEW] Modular Qt6 dialogs mirroring gtk4/popups/
│       │   │   ├── baselines.cpp
│       │   │   ├── baselines.hpp
│       │   │   ├── docs.cpp
│       │   │   ├── docs.hpp
│       │   │   ├── profiles.cpp
│       │   │   ├── profiles.hpp
│       │   │   ├── style.cpp
│       │   │   ├── style.hpp
│       │   │   ├── topology.cpp
│       │   │   └── topology.hpp
│       │   │
│       │   └── CMakeLists.txt
│       │
│       ├── kdialog/                                  # Optional KDE/Plasma KDialog helper
│       │   ├── x3d-toggle-kdialog.desktop
│       │   ├── qt_kdialog.cpp
│       │   └── qt_kdialog.hpp
│       │
│       ├── zenity/                                   # Optional Non-KDE Zenity helper (Pure C)
│       │   ├── x3d-toggle-zenity.desktop
│       │   ├── gtk_zenity.c
│       │   └── gtk_zenity.h
│       │
│       └── webserver/                                # Pure-Go //go:embed Web Server, zero cgo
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
│               └── translation/                      # Direct UNIX socket + /usr/bin/x3d-toggle Polkit fallback              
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

#### **1. Backend (Model)**

  * The Backend handles all raw interactions with the Linux kernel via the `amd-x3d-vcache` sysfs nodes. It consists of the `x3d-toggle-runtime` (which uses eBPF for zero-latency process detection) and utilizing UNIX socket and `sysfs.c` for the final hardware write-ops.

#### **2. Conductor / Daemon (Controller)**

  *The daemon acts as the centralized brain (Controller). It listens for local IPC requests from frontends and monitors system heuristics (via `src/runtime/engine/polling/`) or BPF events. It decides when to swap CCD priority based on detected "Gaming" vs "Compute" intents.

#### **3. Failsafe & Emergency Restoration**

  * A critical safety layer implemented in `sysfs.c` and enforced by `systemd.c` and `error.c`. If the daemon crashes or encounters terminal hardware state loss, an **async-signal-safe** routine forces the CPU back to "Balanced/Auto" mode using low-level syscalls.

#### **4. XUI (Shared View Layer)**

  * A unique feature of V2 is the **XUI** system. To ensure that the CLI, Daemon, and future WebUI all speak the same "visual language," the UI tokens (icons, colors, and step-formatting) are defined once in `xui.sh`. During compilation, these are injected into shared C headers and source files and the `webserver.sh` transforms/stages the artifacts for Go.

#### **5. Frontend (View)**

  * Frontends are modular and interchangeable. The primary `x3d-toggle` CLI routes commands through an IPC socket (`socket.c`) to the active daemon, ensuring that manual overrides are handled gracefully and persistently.

#### **6. God-File Mode**

  * DISABLED!

#### **Copyright ©️ 2026 Pyrotiger - License: GPLv3**
