# CHANGELOG.md

## v2.2.0 - Unified Frontends, Internal `libc`, Per-Process Policies & AMD GPU IRQ Steering

### Features Introduced
* **Per-Process Workload Policy Engine (`x3d-toggle run` / `x3d-toggle-run`):** Launch concurrent workloads on opposite CCDs without forcing a global mode switch via four built-in profiles (`gaming`, `unrestricted`, `frequency`, `workstation`) applying deterministic `sched_setaffinity`, `sched_setscheduler`, `setpriority`, and `ioprio_set`, with `--profile`, `--global`, and `--no-irq` flags plus `[PROCESS_RULES]` fallback.
* **Pure AMD (`amdgpu`) GPU IRQ CCD-Mask Steering & Audit:** Automatically steers `amdgpu` interrupts across the full frequency CCD mask (`ccd_freq_mask`) in `cache` mode and restores the full CPU mask (`0-(N-1)`) in `frequency`/`dual`/`default`/`auto`/`reset` modes or when `--no-irq` is passed; surfaces inline `GPU IRQs` steering verdicts (`FULL MASK`, `FREQUENCY CCD`, `CACHE CCD`, `CUSTOM / MIXED`, `NO GPU IRQS`) and live `irqbalance` status in `x3d-toggle status` (human, `--json`, `--porcelain`) and `x3d-toggle irq-status`.
* **Qt6 / Plasma Visual Parity & Shared Frontend Common:** Unified card layout rules (`cards_item_is_pill`, dynamic 3-column pill grids, internal card titles) and shared 7-mode telemetry visualizer (`telemetry_visual.{c,h}`) consumed identically by both GTK4 and Qt6 (`SweepButton`, `theme.cpp`, `popup_telemetry.cpp`), plus restored v1.2 animal iconography in `x3d-toggle-kdialog`.
* **Zero-D-Bus `sched_ext` Detection, BORE Gating & External SCX Launcher:** Reads `/sys/kernel/sched_ext/{state,enable_seq,root/ops}` and `/proc/self/sched` (`ext.enabled`) on each telemetry tick without D-Bus or subprocesses; exposes `sched_ext_supported`, `sched_ext_active`, `sched_ext_partial`, and `sched_ext_ops` across IPC and `x3d-toggle status` (human, `--json`, `--porcelain`); skips fair-class BORE/CFS sysctl writes while full-switch `sched_ext` is loaded while preserving saved config and auto-recovering on watchdog fallback; adds `Kernel Settings` status banners, BORE control dimming (`Expose Unsupported Options` override), Dashboard `Scheduler Mode` `+ scx:<ops>` suffix, and GUI-only `$PATH` discovery (`scx-manager`, `cachyos-kernel-manager`) with detached user-session launch in both GTK4 and Qt6.
* **Zero-D-Bus Service Conflict Detection (`irqbalance`, `ananicy-cpp`, `gamemoded` Renice):** Detects active host conflicts via Cgroup v2 `cgroup.procs` and `/proc/[0-9]*/comm` fallback plus `gamemode.ini` merge parsing (`renice > 0`); surfaces `irqbalance_active`, `ananicy_cpp_active`, and `gamemode_renice_active` across IPC, `x3d-toggle status`, conditional amber **Service Conflicts** banner in `Service Settings`, and inline warning badges in `Thread Settings → IRQ Vectors` and `Profile Manager → Per-Process Workload Policies`.
* **Customizable Card Repositioning & Layout Persistence:** Added **Card Behavior** (`card_layout.c`) in `Extras` with **Card Columns** (1–4) and **Card Repositioning**, enabling title-bar hold-to-grab drag-and-drop reordering and empty-column drop zones persisted in `~/.config/x3d-toggle/card-layout.conf` across both GTK4 and Qt6.
* **True Native SNI Theming, Symbolic Icons & Optional KDE Plasma 6 Plasmoid:** Removed global `qApp->setStyleSheet()`/custom SNI QSS and CSS overrides (`sniSystemStyleSheet`, `k_sni_system_css`, KDE config color scraping) so tray popovers and context menus inherit native desktop theming in `"system"` mode (`Tray & Popover Theme = System Theme`), with opt-in `"user"` mode persisted in `~/.config/x3d-toggle/sni.conf` (`SNI_THEME_MODE`); installed 4 Freedesktop `-symbolic` status SVGs (`x3d-toggle{,-cache,-freq,-attention}-symbolic.svg`) into `hicolor/scalable/status/`; added an optional isolated native KDE Plasma 6 Plasmoid package (`x3d-toggle-plasmoid`, `org.x3dtoggle.plasmoid`, Qt6 QML IPC plugin `org.x3dtoggle.ipc`) using atomic `flock` collision suppression (`$XDG_RUNTIME_DIR/x3d-toggle/plasmoid.lock`) without adding any D-Bus service.
* **Six-Package Distribution Split:** Clean `x3d-toggle` (base), `x3d-toggle-gtk4`, `x3d-toggle-qt6` (stripped of Plasma/Kirigami/QML dependencies), `x3d-toggle-plasmoid` (optional Plasma 6 applet), `x3d-toggle-web`, and `x3d-toggle-dev` packaging with `INSTALL_DEV ?= 0` so default `make install` installs the base runtime/CLI only unless opted into Developer Mode.

### Improvements and Refinements
* **Non-TTY / Piped / `NO_COLOR` CLI Output Hygiene:** Added `xui_use_color()` and `xui_use_emoji()` in `framework/xui.sh` to suppress ANSI escapes and substitute ASCII tags (`[OK]`, `[ERR]`, `[WARN]`, `[INFO]`) when output is piped/redirected, when `NO_COLOR` is set, or when `TERM=dumb`.
* **Desktop UI Polish (GTK4 & Qt6):** Prevented main Dashboard status cards from stretching vertically, nested **Real-Time Observer** and **Analyze Crash CoreDumps** on a single horizontal row inside **Live Diagnostics & Crash Dumps** on `Developer Options`, raised disabled sidebar CTA button contrast across all four themes, and locked `"Analyze and Present Report"` to single-line centered rendering.
* **Internalized Standard Library (`libc.h` / `libc.c`):** Eliminated external system library `#include <...>` dependencies across `src/core/`, `src/cli/`, `src/ipc/`, `src/runtime/` (isolating OpenSSL/pthread lifecycle into `src/runtime/session.{c,h}` and removing empty `server.json`), and all of `src/frontend/common/`.
* **Bootstrap Entry Fix:** Fixed `_start` in `src/core/libc.c` to invoke `runtime_entry` directly instead of resolving the legacy `daemon` symbol.
* **Installer & Deploy Polish:** Silenced interactive `setup.sh` menu prompts during non-interactive `deploy.sh` runs and moved the post-install setup banner to the end of `make install`.

## v2.0.1 - Security Notice, eBPF & GTK4 Polish

### Improvements and Refinements
* Added prominent Linux-only security notice to `README.md` warning against unofficial Windows `.exe`/`.zip` clones, updated organization clone URLs, and removed duplicate service setup text.
* Enabled `-g` debug/BTF info when compiling `bpf.o` in `Makefile`.
* Polished GTK4 hero banner styling (`x3d-toggle-hero.png`), updated header classes in `x3d-toggle.ui`, and displayed `DESKTOP` when ACPI `platform_profile` is `N/A`.
* Updated AUR split `PKGBUILD` and `.SRCINFO` for `v2.0.1`.

## v2.0.0 - Community Edition Release

### Features Introduced

### Improvements and Refinements

### Notes

### Known Bugs

**Copyright ©️ 2026 Pyrotiger - distributed under the GPLv3 License**

* See `LICENSE` for more information.
