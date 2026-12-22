# AMD X3D V-Cache Technology Optimizer - v2.2.0

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](https://github.com/X3D-Toggle/x3d-toggle/blob/main/LICENSE)
[![Platform: Linux Only](https://img.shields.io/badge/Platform-Linux%20Only-red.svg)](https://github.com/X3D-Toggle/x3d-toggle/blob/main/README.md)
[![Architecture: POSIX C](https://img.shields.io/badge/Architecture-POSIX%20C-orange.svg)](https://github.com/X3D-Toggle/x3d-toggle/blob/main/docs/ARCHITECTURE.md)
[![Engine: eBPF](https://img.shields.io/badge/Engine-eBPF-green.svg)](https://github.com/X3D-Toggle/x3d-toggle/blob/main/README.md)

> [!NOTE]
> **X3D Toggle v1.x** is a lightweight CLI/KDialog utility (available in [X3D Toggle v1](https://github.com/pyrotiger/x3d-toggle)), while **v2.x** provides native GTK4/libadwaita, Qt6/Plasma, KDialog, and WebUI frontends backed by an autonomous eBPF/polling runtime service (available in [X3D Toggle v2](https://github.com/X3D-Toggle/x3d-toggle)).

> [!CAUTION]
> **Security Notice — Linux Only (Beware of Fake Windows Releases):**
> **X3D Toggle is strictly a Linux-only application.** There is **no** Windows version, and this project will never distribute Windows executables. AMD develops their own software, **AMD 3D V-Cache Performance Optimizer Driver**, for use on Windows platforms, but it is **NOT** the same program as X3D Toggle.
>
> Any Windows `.exe` or `.zip` files circulating online or hosted on cloned/unofficial repositories claiming to be X3D Toggle are **unofficial, potentially malicious, and must NOT be trusted or executed**.
>
> Only obtain X3D Toggle from this official repository, its official Linux releases (`.pkg.tar.zst` / source), or the official [AUR package](https://aur.archlinux.org/packages/x3d-toggle).

## X3D Toggle - Community Edition

A portable, high-performance utility for managing CCD priority on the AMD Ryzen X3D CPUs utilizing the 3D V-Cache Performance Optimizer under Linux via manual control or automated runtime service.

### 🔭  Overview  🔭

This utility provides native GTK4, Qt6, KDialog, and WebUI dashboards alongside an autonomous runtime service for the `amd_x3d_vcache`, `amd-pstate`, and upcoming `amd-wmi-aod` kernel drivers. It allows for real-time switching of CPU scheduler bias, per-process CCD affinity/scheduler/nice/I/O policies (`x3d-toggle run` / `x3d-toggle-run`), SMT-aware L3 cgroup isolation, BORE/EEVDF tuning, pure-AMD (`amdgpu`) GPU IRQ CCD-mask steering, and scaffolded AMD Overclocking (AOD) WMI controls across the AMD Ryzen X3D lineup:
* **Asymmetric Dual-CCD X3D:** Ryzen 9 9950X3D, 9900X3D, 7950X3D, 7900X3D
* **Symmetric Dual 3D V-Cache:** Ryzen 9 9950X3D2 (192 MB Dual V-Cache)
* **Single-CCD X3D:** Ryzen 7 9850X3D, 9800X3D, 7800X3D (unified V-Cache)

#### The Problem: CPPC Latency & Asymmetry

Current CPPC drivers often fail to switch states deterministically, leading to micro-stutters.

#### The Solution: `x3d-toggle`

* **Freestanding C Core (`libc.c`)**: Core, CLI, IPC, and shared frontend telemetry/card logic rely on X3D Toggle's internal `libc.h` / `libc.c` syscall layer for instant execution and minimal external library dependencies.
* **Automated Runtime Service**: Real-time eBPF or exclusive polling heuristics detect gaming vs compute workloads and steer `amdgpu` IRQs deterministically to the frequency CCD when `cache` mode is active.
* **Zero-D-Bus Conflict & `sched_ext` Awareness**: Pure sysfs/cgroup/`/proc` detection flags conflicting host services (`irqbalance`, `ananicy-cpp`, and active `gamemoded` renicing) and detects live `sched_ext` BPF CPU schedulers (`lavd`, `bpfland`, `rusty`, etc.) to cleanly bypass fair-class BORE sysctl writes while keeping eBPF process tracking, V-Cache switching, and IRQ steering active.
* **Per-Process Workload Policies (`x3d-toggle run` / `x3d-toggle-run`)**: Launch concurrent workloads pinned to opposite CCDs (`gaming`, `unrestricted`, `frequency`, `workstation`) with deterministic `sched_setaffinity`, `sched_setscheduler`, `nice`, and `ioprio` settings without forcing a global mode switch.
* **Manual Modes & `--no-irq`**: Instant user-defined priority via GUI or CLI, with `--no-irq` to opt out of GPU IRQ steering and restore the full CPU IRQ mask.
* **Customizable Multi-Column GUI, Y-Cruncher & Native Tray**: Both GTK4 and Qt6 frontends support configurable card columns (1–4) and title-bar drag-and-drop **Card Repositioning** (persisted across restarts), an integrated **Y-Cruncher** benchmark/stress runner with 2×2 telemetry metric tiles and collapsible raw output log, optional GUI-only launch shortcuts for installed external tools (`LACT`, `CoreCtrl`, `scx-manager`, `cachyos-kernel-manager`), Freedesktop `-symbolic` status tray icons, native system-themed StatusNotifierItem popovers with live XDG **Autostart** sync (and opt-in **User-Defined Theme** persisted in `~/.config/x3d-toggle/sni.conf`), unified `hero.png` window/taskbar icons across Advanced UX, KDialog, and native GTK4/Libadwaita Zenity, and an optional isolated KDE Plasma 6 Plasmoid (`x3d-toggle-plasmoid`) with atomic `flock`-based SNI auto-suppression.
* **Clean Multi-User Logging & Tmpfiles Hygiene**: Runtime-owned system logs stay under `/var/log/x3d-toggle/` (with root-created entries normalized to `x3d-toggle:x3d-toggle`), while unprivileged CLI logs, trace logs, linter audits, and coredumps route cleanly to `$XDG_STATE_HOME/x3d-toggle/`.
* **AMD AOD WMI Ready**: Pre-scaffolded for AMD's new WMI-based Overclocking Driver (`amd-wmi-aod`), unlocking firmware power/clock/SMT tuning automatically once deployed in the host kernel.

### 📜  Prerequisites  📜

* **AMD Ryzen 3D V-Cache Hardware (Required):** Installation and runtime strictly require an AMD Ryzen 3D V-Cache topology (`amd_x3d_vcache` hardware/sysfs node) and intentionally block non-X3D CPUs. Standard non-X3D Ryzen processors are not supported.
* **Linux Kernel**: 6.13 minimum (provides `amd_x3d_vcache` sysfs node); **7.0 – 7.3+** is fully supported and recommended (native EEVDF + modern BORE `sched_burst_penalty_offset` / `sched_burst_inherit_type`, `amd_pstate` active CPPC EPP, and CO-RE eBPF process tracking).
* UEFI Configuration: CPPC Dynamic Preferred Cores set to `[Driver]` (for asymmetric dual-CCD X3D models).
* Build Dependencies: `clang`, `make`, `bpftool` (plus `pkgconf`, `glib2-devel`, `gtk4`, and `libadwaita` for GTK4; `cmake`, `qt6-base`, `qt6-svg`, `layer-shell-qt` for Qt6/KDialog; and `qt6-declarative`, `libplasma`, `kirigami` for the optional Plasma 6 Plasmoid).
* System Dependencies: `polkit`, `libbpf`, `hicolor-icon-theme`.
* GUI Dependencies (Optional): `gtk4` + `libadwaita` (GTK4 frontend), `qt6-base` + `qt6-svg` + `layer-shell-qt` (Qt6 + KDialog/SNI frontend; zero Plasma/Kirigami/QML dependencies), and `x3d-toggle-plasmoid` (`libplasma` + `kirigami` + `qt6-declarative`, optional native KDE Plasma 6 tray applet).
* Firmware Overclocking Interface (Optional): `amd-wmi-aod` kernel module (currently in upstream review; automatically detected when deployed).

### 🛡️  Architecture Security  🛡️

The utility interfaces with the sysfs node at `/sys/devices/platform/AMDI*/amd_x3d_mode` via PolicyKit.

* **C Binary**: Hardware writes are handled by `x3d-toggle` (installed to `/usr/bin`).
* **Polkit**: `/usr/bin/x3d-toggle` remains an unprivileged IPC client. The runtime service authorizes every request through a fixed command table and `SO_PEERCRED`; dangerous hardware, kernel, IRQ, and AOD operations receive an additional no-exec Polkit check. Only the exact runtime/debug units and the scoped `irqbalance.service` lifecycle are authorized for systemd management by `packaging/50-x3d-toggle-service.rules`.

X3D Toggle follows a strict **Model-View-Controller (MVC)** philosophy:

* **Backend (Model):** Native freestanding C core (`src/core/`, internal `libc.h`/`libc.c`) interacting with `sysfs`, `amd_pstate`, `amdgpu` IRQ affinity, and eBPF.
* **Runtime Service (Controller):** Embeds the libbpf skeleton and selects exactly one
  process detector: eBPF when available, otherwise polling as an explicit
  exclusive fallback. It handles IPC requests via UNIX Domain Sockets and optional HTTPS/SSE telemetry.
* **Shared Frontend Common & XUI (View Model):** Common card registry (`src/frontend/common/cards/`), shared CPU/GPU/AOD telemetry and visualizer geometry (`telemetry_visual`), and `framework/xui.sh` iconography synchronized across GTK4, Qt6, KDialog, WebUI, and CLI.
* **Frontends (View):** CLI (`x3d-toggle`), Per-Process Runner (`x3d-toggle-run`), GTK4/libadwaita, Qt6/KDialog/SNI, optional native KDE Plasma 6 Plasmoid (`org.x3dtoggle.plasmoid`), and optional WebUI.

For a deep dive into the system design, see [ARCHITECTURE.md](docs/ARCHITECTURE.md).

### 🖥️  XUI (X3D User Interface)  🖥️

The project utilizes a centralized UI definition system called **XUI**. This ensures that status messages, success/error states, and performance icons remain consistent across all interfaces:

* **Standardized Symbols**: 
  * 🐇 **Rabbit (Cache)**: Optimized for single-threaded gaming latency (CCD0).
  * 🐆 **Cheetah (Frequency)**: Optimized for multi-threaded compute throughput (CCD1).
  * ♊ **Dualize**: Both CCDs active for maximum width.
  * 🦅 **Boost**: High-performance state enabled.
* **Unified Logic**: UI tokens are defined in `framework/xui.sh` and automatically injected into the C backend during the build process, ensuring perfect alignment between the CLI and the background runtime service. Non-TTY/piped output, `NO_COLOR`, and `TERM=dumb` automatically suppress ANSI escapes and replace emoji glyphs with clean ASCII tags (`[OK]`, `[ERR]`, `[WARN]`, `[INFO]`).

### 📦  Installation Methods 📦

#### 1. Arch Linux / CachyOS / Garuda (via AUR — Recommended)

Install directly from the [AUR](https://aur.archlinux.org/packages/x3d-toggle) (`https://aur.archlinux.org/x3d-toggle.git`):

* **Base CLI + Runtime Service only (headless / minimal):**

  ```bash
  paru -S x3d-toggle
  # or
  yay -S x3d-toggle
  ```

Install one or both co-installable desktop frontends:

  ```bash
  paru -S x3d-toggle-gtk4
  # or
  paru -S x3d-toggle-qt6
  ```

Optional packages:

```bash
paru -S x3d-toggle-plasmoid x3d-toggle-dev x3d-toggle-web
```

* **Or build the complete six-package split from the AUR repo:**

  ```bash
  git clone https://aur.archlinux.org/x3d-toggle.git
  cd x3d-toggle
  makepkg -s
  sudo pacman -U \
      x3d-toggle-2.2.0-1-x86_64.pkg.tar.zst \
      x3d-toggle-gtk4-2.2.0-1-x86_64.pkg.tar.zst
  ```

#### 2. Arch Linux / Garuda (via Pre-compiled Pacman Package)

If you download the compiled Arch package directly from the **Releases** page (`.pkg.tar.zst`), you can install it seamlessly using `pacman` without needing to compile it yourself:

```bash
cd ~/Downloads/
sudo pacman -U \
    x3d-toggle-2.2.0-1-x86_64.pkg.tar.zst \
    x3d-toggle-gtk4-2.2.0-1-x86_64.pkg.tar.zst
```

Use the explicit Qt6 package filename instead of the GTK4 filename when
installing Qt6. Add the explicitly named dev or web package only when wanted;
never use a shell glob for package installation.

#### 3. Arch Linux / Garuda (via Local PKGBUILD / Git Clone)

For developers or those wanting to compile directly from the absolute latest commits dynamically. The `makepkg` command automatically builds the C binary and wraps it into a `pacman` installation for you:

```bash
git clone https://github.com/X3D-Toggle/x3d-toggle.git
cd x3d-toggle
./deploy.sh --package
```

#### 4. Manual Build (Make - Debian/Fedora/Ubuntu/Etc)

If you are running a non-Arch distro without `pacman` or `makepkg`:

```bash
git clone https://github.com/X3D-Toggle/x3d-toggle.git
cd x3d-toggle
make
sudo make install setup
# Choose one or both GUI expansions when their development dependencies are present:
sudo make install-gtk4
sudo make install-qt6
# Optional native KDE Plasma 6 system tray applet (requires qt6-declarative/libplasma/kirigami):
sudo make install-plasmoid
# Optional developer toolsets (not installed by default):
sudo make install-dev            # or: sudo make install INSTALL_DEV=1
# Automated deployment supports --plasmoid / --no-plasmoid flags:
sudo ./deploy.sh --plasmoid
```

Build and package outputs can be redirected without modifying the source:

```bash
make build DIR_BUILD=/tmp/x3d-build BIN_DIR=/tmp/x3d-bin
meson setup build/meson
meson compile -C build/meson base
```

### 🎮  Application Usage  🎮

* Launch the GUI/Interface via your application launcher (search for "X3D CCD Control") or execute via terminal:

  ```bash
  x3d-toggle
  ```

* Accepted Application/Desktop Launcher Keywords: `x3d` `x3d-toggle` `vcache` `cpu` `rabbit` `cheetah` `llm` `encode` `streaming` `workload` `compute` `elk`
* **Note on Desktop Shortcuts:** In Arch Linux, packages securely place their `.desktop` files in your Application Launcher (`/usr/share/applications/`), rather than forcing icons onto your physical Desktop. If you prefer a literal shortcut icon on your Desktop, simply run this command:

  ```bash
  cp /usr/share/applications/x3d-toggle.desktop ~/Desktop/ && chmod +x ~/Desktop/x3d-toggle.desktop
  ```

### ⚙️  Background Runtime Service & Utilities  ⚙️

#### Automated Scheduling Service 🎹

Enable the system service to allow the background runtime service to dynamically switch your system between Cache and Frequency profiles based on live workloads:

**Via Systemd:**

```bash
sudo systemctl enable --now x3d-toggle.service
```

**Via X3D CLI (Recommended):**

```bash
x3d-toggle start   # Hard Wake: Enable autostart + Start session
x3d-toggle enable  # Soft Wake: Start session only
```

#### Configuration Overrides  🔧

To fine-tune the runtime service's behavior, edit `/etc/x3d-toggle.d/settings.conf` (or drop-in overrides under `/etc/x3d-toggle.d/`, requires `sudo`) and run `sudo x3d-toggle update` or restart the service.

* **POLLING_INTERVAL:** Adjust how frequently the runtime service checks for state changes in seconds (Default: 3).
* **LOAD_THRESHOLD:** Set the CPU usage percentage required to trigger Cheetah/Frequency mode (Default: 50).
* **DETECTION_LEVEL:** Select the detection strictness used by the freestanding eBPF (`sched_process_exec`) / `/proc` polling engine to trigger Gaming/Rabbit mode (Default: `2`, matching the GUI's **Detection Level**):
  * Mode `1` (**Strict (Steam/GameMode)**): Triggers only on explicit Steam/GameMode workloads and exact configured entries.
  * Mode `2` (**Loose**): Broadly matches active processes tracked via live eBPF events or exclusive `/proc` polling against the built-in and custom game trigger lists in `/etc/x3d-toggle.d/games.conf` (and `/etc/x3d-toggle.d/runtime.conf`).

* **Note:** After editing, restart the runtime service to apply changes:

   ```bash
   sudo systemctl restart x3d-toggle.service
   ```

### ⚡  AMD Overclocking (AOD) WMI Support  ⚡

X3D Toggle supports AMD's new Linux **AMD Overclocking Driver (`amd-wmi-aod`)**, which bridges Ryzen platform firmware tuning to `sysfs` over ACPI WMI (GUID `95F20B61-3D44-41F8-87E1-03CBF94C4E8F`):

* **Upstream Status & Conditional Scaffolding:** `amd-wmi-aod` is currently in upstream Linux kernel review. X3D Toggle is already scaffolded end-to-end (runtime IPC caching, `tmpfiles.d`/udev group provisioning, and GTK4/Qt6 UI via `src/frontend/common/cards/`) and performs a runtime host feature check so AOD controls activate seamlessly as soon as the WMI interface is present in your kernel.
* **Live Dashboard Telemetry (Active Today):** A dedicated **Power & Current Limits** widget on the dashboard displays real-time **PPT**, **TDC**, **EDC**, and **Mem Clock** telemetry (plus **AOD Status**) regardless of whether `amd-wmi-aod` is loaded yet; clicking it routes to **AOD Controls** when the WMI driver is present (or displays an upstream-review status view until your kernel includes it).
* **Firmware Tuning Controls (Unlocked with `amd-wmi-aod` + Advanced Options):** Provides paired slider + manual numeric inputs and one-click CPU stock defaults for **PPT Limit (W)**, **TDC Limit (A)**, **EDC Limit (A)**, and **Mem Clock (MHz)**, plus a conditional **IRQ SMT** widget inside **AOD Controls**. *(Because AOD updates UEFI setup variables, a system reboot is required for firmware changes to take effect.)*

### 🎛️  Per-Process Workload Policies & Pure-AMD GPU IRQ Steering  🎛️

Run concurrent workloads on opposite CCDs without forcing a global mode switch via `x3d-toggle run` or the standalone `x3d-toggle-run` wrapper:

```bash
x3d-toggle run --profile gaming -- ./game-binary        # V-Cache CCD, SCHED_OTHER, nice -5, BE/0
x3d-toggle run --profile unrestricted -- ./game-binary  # All cores free, SCHED_OTHER, nice -1, BE/0
x3d-toggle run --profile frequency -- ./render-job      # Frequency CCD, SCHED_OTHER, nice 0, BE/0
x3d-toggle run --profile workstation -- make -j16       # Frequency CCD, SCHED_BATCH, nice +5, BE/4
```

* **Global Mode & IRQ Steering:** Pass `--global` to request a global mode switch before launching, or `--no-irq` on `run` / `cache` / `frequency` / `dual` / `swap` to skip GPU IRQ steering and restore the full CPU IRQ mask (`0-(N-1)`).
* **Pure AMD (`amdgpu`) IRQ Steering & Audit:** In `cache` mode with IRQ steering enabled, `amdgpu` interrupts are steered across the full frequency CCD mask (`ccd_freq_mask`), keeping V-Cache cores free of GPU IRQ jitter; switching to `frequency`/`dual`/`default`/`auto`/`reset` restores the full CPU mask.
* **Live Audit & Conflict Guardrails:** `x3d-toggle status` (human, `--json`, `--porcelain`) and `x3d-toggle irq-status` report inline `GPU IRQs` steering state (`FULL MASK`, `FREQUENCY CCD`, `CACHE CCD`, `CUSTOM / MIXED`, `NO GPU IRQS`), zero-D-Bus service conflict warnings (`irqbalance`, `ananicy-cpp`, and `gamemoded` with `renice > 0`), and live `sched_ext` host scheduler status (`sched_ext_supported`, `sched_ext_active`, `sched_ext_partial`, `sched_ext_ops`).

### 🧩  `sched_ext` Coexistence & External SCX Launcher  🧩

X3D Toggle automatically detects active Linux `sched_ext` BPF CPU schedulers via zero-D-Bus sysfs (`/sys/kernel/sched_ext/{state,enable_seq,root/ops}`) and `/proc/self/sched` (`ext.enabled`) checks:

* **Automatic BORE Write-Safety:** While a full-switch `sched_ext` scheduler is loaded (`sched_ext_active=true`, `sched_ext_partial=false`), `x3d-toggle-runtime` skips fair-class BORE/CFS sysctl writes while preserving saved BORE settings and keeping eBPF tracking, `amd_x3d_vcache` switching, and GPU IRQ steering active. If a kernel watchdog aborts or unloads `sched_ext`, saved BORE settings automatically re-apply on the next telemetry tick without restarting the runtime service.
* **Partial-Mode Discrimination:** Partial-switch `sched_ext` schedulers (`ext.enabled : 0` for fair-class tasks) keep BORE tunables active and editable while displaying a partial-mode indicator in CLI and GUI.
* **Optional GUI Launcher:** When `sched_ext` is supported and `scx-manager` or `cachyos-kernel-manager` is found in `$PATH`, the GTK4 and Qt6 frontends surface a detached user-session launch button inside **Advanced Config → Kernel Settings** (`x3d-toggle-runtime` and the CLI remain completely isolated and unaware of external GUI managers).

### 📟  CLI Command Lifecycle  📟

* Review [x3d-toggle.1](docs/x3d-toggle.1) for more information
* Review [CUSTOM_CARDS.md](docs/CUSTOM_CARDS.md) before authoring a
  `/etc/x3d-toggle.d/cards.d/*.conf` or per-user drop-in card.

### 🚮  Uninstallation  🚮

To uninstall all binaries and assets, run the following:

```bash
cd /path/to/x3d-toggle
sudo make purge
```

---

### 🤝  Credits & Acknowledgments  🤝

* AMD — For the development of the X3D V-Cache technology.
* GrandBIRDLizard & Unixcraft Studios — For technical insights on sysfs node utilization, per-process CCD policies, GPU IRQ management, and architectural guidance ([X3Dctl](https://github.com/Unixcraft-Studios/X3Dctl)).
* LACT, CoreCtrl, `scx-manager`, and `cachyos-kernel-manager` are independent third-party projects; X3D Toggle is not affiliated with them and only provides optional GUI launch shortcuts when they are already installed in `$PATH`.

### ⚖️  Legal Disclaimer & Liability Limitation  ⚖️

**USE AT YOUR OWN RISK.** This utility interfaces directly with the Linux kernel and hardware sysfs nodes to modify CPU core scheduling and cache prioritization. By executing these scripts, deploying this package, or utilizing this software in any capacity, you acknowledge and agree to the following:

* **Warranty Voidance:** Manipulating CPU hardware states, frequencies, or standard driver behaviors outside of default operational parameters may void your processor or motherboard manufacturer warranties.
* **Liability:** The author and contributors shall not be held liable for any direct, indirect, incidental, special, exemplary, or consequential damages (including, but not limited to, hardware degradation, catastrophic system failure, data loss, or thermal issues) arising in any way out of the use of this software, even if advised of the possibility of such damage. The software is provided "as is" without any implied warranty.
* **Trademark:** AMD, Ryzen, and 3D V-Cache are trademarks of Advanced Micro Devices, Inc. This project is an independent community-led utility and is not affiliated with, endorsed by, or sponsored by AMD.
* See [DISCLAIMER](docs/DISCLAIMER) for more information.

**Copyright ©️ 2026 Pyrotiger - distributed under the GPLv3 License**

* See [LICENSE](LICENSE) for more information.

### Third-Party Integration Notice (`y-cruncher`)

`y-cruncher` is developed and copyrighted by Alexander J. Yee (http://www.numberworld.org/y-cruncher/) and is used under its applicable licensing terms. `x3d-toggle` does not bundle, modify, or redistribute the `y-cruncher` binary; users supply and install their own licensed copy externally (Supported Version: `v0.8.7`). By invoking `y-cruncher` through `x3d-toggle`, you assume all responsibility for compliance with `y-cruncher`'s license terms and indemnify X3D-Toggle and its authors/contributors from any liability, damages, hardware instability, or third-party claims arising from its execution or stress testing.
