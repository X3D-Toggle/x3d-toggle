# **X3D Toggle — UI Architecture & Layout Specification**

## **Global Contracts & Controls**

* **Universal frontend shell:** GTK4 and Qt6 use the same fixed sidebar,
  header, dashboard hero, two-column summary grid, full-width Extras cards,
  control rows, internal card titles, 3-column pill grids (`cards_item_is_pill`),
  and bottom Apply/Cancel/Default rail. Obsidian, Imperial,
  LACT, light, dark, and system selections are user theme preferences that
  change palette, font, and icon treatment without changing layout geometry.
* **Shared Frontend Common (`src/frontend/common/`):** All files in `src/frontend/common/` (`model`, `cards/`, `buttons`, `cpu_telemetry`, `gpu_telemetry`, `telemetry_visual`, `desktop_session`) rely exclusively on X3D Toggle's internal `libc.h` layer with zero direct system library includes, guaranteeing zero card/visualizer duplication across frontends.
* **Frontend MVC Architecture (`src/frontend/gtk4/`):**
  * **Shared model (`src/frontend/common/model.{c,h}`):** Pure-C `modelSTATE` owns bounded runtime IPC parsing, status/topology/AOD state, and aggregate policy/floor/desktop lookup. `core/client.{c,h}` owns the serialized `guiIPC` request queue and local `gtk.conf` preferences without exposing GObject state.
  * **Declarative presenter (`core/widgets.{c,h}`):** The only mapping from Phase 4 `cardSPEC`, `cardITEM`, and `buttonSPEC` to opaque GTK facade widgets. The presenter owns page/card/control state, capability/backend gating, dirty aggregation, and fixed apply/action dispatch.
  * **Toolkit facade (`gtk4/api/`):** The only directory allowed to include GTK/Adwaita/GLib/GObject/GDK. `api_headers.h` exposes stdlib-only opaque types and semantic `app_`, `shell_`, `window_`, `dialog_`, `widget_`, and `control_` operations; `api_internal.h` remains private.
  * **Thin views (`pages/` and `popups/`):** Pure-C containers select a `cardPAGE` or read-only popup model. They may provide UI-only CPU/GPU sampling but cannot select runtime commands, own GTK objects, or perform direct privileged writes.
  * **Controller (`core/{frame,controller,linker,view}.{c,h}`):** Owns shell/page lifecycle, navigation, the uniform dirty-state save guard, cancellable timers, capability-gated sidebar rows, and offline/timeout presentation.
  * **Live frontend policy:** Production GTK/Qt code consumes aggregate `POLICY_STATUS`, floor, and per-UID desktop snapshots through the common model. `StubState` is limited to optional tests; a control remains disabled unless a backend or fixed frontend-only action is implemented.
  * **Bootstrap (`core/gtk.c`):** Runs the `gtkAPP`, loads the card registry/drop-ins and GUI preferences, builds the shell/model/controller, and routes `--pin-desktop`.
* **Optional Qt6, KDialog, and web consumers:** Qt6 renders the exact same `cardSPEC`/`buttonSPEC`
  contracts through its native C++ presenter (`theme.cpp`, `widgets.cpp`, `SweepButton`,
  and `popup_telemetry.cpp` consuming `telemetry_visual.{c,h}` for full 7-mode `QPainter`
  visual parity with GTK4) and performs every blocking IPC action off the GUI thread.
  `x3d-toggle-kdialog` preserves the classic v1.2 animal iconography (`🐇`/`🐆`/`🐻`/`🦎`/`🫎`/`🐘`).
  The web path is split into an embedded runtime HTTPS API (`server.c` + isolated `session.c`)
  and a separate Go `//go:embed` HTTPS remote UI; the Go process proxies fixed
  backend routes and never opens the runtime Unix socket or selects raw commands.
* **Opaque Widget Modes:**
  * **Current (`.current-widget`):** Read-only live card with optional activation callback.
  * **Staged (`.staged-widget`):** Buffers values and preserves `dirty` after failed apply; Cancel repopulates from the model, Default marks staged values dirty, and Apply only clears dirty after every fixed operation succeeds.
  * **Immediate (`.immediate-widget`):** Applies a changed control immediately and restores the last valid value on failure.
  * **Danger (`.danger-widget`):** High-contrast action with an opaque confirmation dialog.
  * **Capability/Backend gating:** `cards_populate` and the presenter combine the card/item capability masks, `modelSTATE.force_unsupported`, and `backend_ready`. They never invent IPC commands for visible-but-unavailable controls.
* **Universal Sidebar CallToAction Bar (\*CallToAction\*):** Placed at the bottom of the navigation sidebar beneath a horizontal divider, with each action rendered as a full-width stacked bar (`Apply`, then `Cancel`, then `Default`) using balanced disabled contrast so inactive buttons blend cleanly with all four themes. Automatically hidden on the **Y-Cruncher** page (which owns its own dedicated `Start Run` / `Cancel / Abort` controls).
  * **Apply:** Commits all dirty staged widgets on the active page to the system (closes standalone System Profile view on success).
  * **Cancel:** Discards staged edits on the active page and restores active runtime values (keeps standalone views open).
  * **Default:** Loads stock/default values into all staged widgets on the active page without committing to sysfs/runtime.
  * **Close *(Standalone View Add-on)*:** Runs Cancel semantics and closes the standalone view (shown only on standalone Dashboard subviews).
* **Content Width & Button Proportions:** Non-Y-Cruncher pages cap maximum content width at `1360 px` to prevent ultrawide 21:9/32:9 stretching, and standalone action buttons (`LACT`, `CoreCtrl`, `Precision Boost`, `Management`, `Emergency Override`) use scoped widths rather than stretching edge-to-edge.
* **Sidebar Structure & Dividers:**
  * `Dashboard` -> `CPU` -> `GPU` -> *[Divider]* -> `Service Settings` -> *(nested sub-items: `Advanced Config`, `Thread Settings`, `Developer Options`)* -> *[Divider]* -> `Profile Manager` -> `Y-Cruncher` -> `Extras` -> *[Divider]* -> Universal `*CallToAction*` (`Apply` / `Cancel` / `Default`).
* **Popout Telemetry Visualizers:** Clicking directly on any live telemetry dashboard card (**CPU Dashboard**, **GPU Dashboard**, or Dashboard **Power & Current Limits Status**) or its bordered **`Live CPU Stats`** / **`Live GPU Stats`** header pill button launches a detached live visualizer window (backed by shared `src/frontend/common/telemetry_visual.{c,h}` in both GTK4 and Qt6) supporting 7 switchable modes: **Text**, **Graph**, **Pie**, **Chart**, **Breakdown**, **Polygon**, and **Concentric Ring**.
* **Control Primitives:**
  * **\-Toggle:** Touchscreen-friendly button enveloping the label; flips between passive and active theme colors. Staged inside Staged Widgets; immediate inside Immediate Widgets.
  * **\-LiveToggle:** Immediate-widget toggle behavior—applies on press, no Apply required.
  * **\-PopUp:** Button launching a self-contained secondary window (terminal, viewer, topology map, etc.).
  * **\-Number:** Numeric spin/stepper input (- / \+).
  * **\-Slider:** Paired horizontal slider bar + two-way synchronized numeric input field + unit suffix (`control_slider_new()`).
  * **\-InputField / \-Dropdown:** Standard staged inputs.
* **Nested Section Grid Rules:**
  * 3-column nested option grids justified to the scaled page.
  * Rows with fewer than 3 items (-Toggle and \-PopUp) are centered and justified cleanly across normal and narrow widths.
* **Dirty-State Safeguard:** Switching pages or closing with unapplied staged changes presents an opaque save/discard/cancel dialog. Save completes only after every presenter apply succeeds; an IPC timeout, uncertainty, or other failure retains the staged values and the current page. No automatic replay occurs.

## **1\. Dashboard *(Compact Non-Stretching 2-Column Status Grid)***

* **Title Banner** *(Top)*
* **Service Status Widget** *(Current Widget — fixed compact height; links to Service Settings)*
  * Service Status, IPC Status, eBPF Health, Process Tracked, Scheduler Mode *(appends `+ scx:<ops>` when a `sched_ext` scheduler is active, e.g., `ACTIVE (eBPF + scx:lavd)`)*
* **Hardware Status Widget** *(Current Widget — fixed compact height; links to Hardware Modes standalone view; selecting a mode applies, updates status, and closes view; active mode shows active color)*
  * v-Cache Mode, Boost Mode, CCD State, CCD0 State, CCD1 State
* **System Profile Widget** *(Current Widget — fixed compact height; links to System Profile standalone view)*
  * Driver Mode, EPP Profile, Dynamic EPP Status, Governor, SMT Status, Platform
* **Power & Current Limits Status Widget** *(Current Widget — fixed compact height; always displays live telemetry regardless of WMI presence; reports `ONLINE` when `amd-wmi-aod` is hooked and `OFFLINE` otherwise; clicking the card pops out the live AOD Telemetry Visualizer)*
  * PPT, TDC, EDC, DRAM Speed, CPU Throttled, AOD Status

## **2\. CPU**

* **CPU Dashboard Widget** *(Current Widget — live CPU load, per-CCD load, average/peak clocks, `k10temp`/`zenpower` temps, PPT power, active profile; clicking the card pops out the live CPU Telemetry Visualizer)*
* **System Profile Widget** *(Staged Widget — nested section)*
  * Driver Mode \-Dropdown
  * Scaling Governor \-Dropdown
  * EPP Profile \-Dropdown
  * Dynamic EPP (dynamic\_epp) \-Toggle *(new — probe /sys/devices/system/cpu/amd\_pstate/dynamic\_epp or dynamic EPP support; automatically lock/dim the EPP Profile dropdown when enabled)*
  * Precision Boost \-Toggle
  * Per-Core Frequency Floor (amd\_pstate\_floor\_freq) \-PopUp *(new — gate behind sysfs existence check)*
  * **Left-aligned:** Save Profile / Load Profile *(live runtime-owned operations)*
* **Hardware Modes Widget** *(Immediate Widget — nested section; pressing applies immediately and highlights active mode)*
  * Cache \-Toggle
  * Cache (`--no-irq`) \-Toggle *(forces Cache CCD while keeping full CPU mask for AMD GPU IRQs)*
  * Frequency \-Toggle
  * Dual \-Toggle
  * Default \-Toggle
  * Auto/Reset \-Toggle

## **3\. GPU**

* **GPU Dashboard Widget** *(Current Widget — live telemetry stream with GPU selector; clicking the card pops out the live GPU Telemetry Visualizer)*
* **Launcher Buttons** *(Seated directly below GPU Widget; app title only, no subtext)*

## **4\. Service Settings**

* **Service Conflicts Banner** *(Conditional Amber Warning Card — pinned at the top of the left column above Service Behavior ONLY when `irqbalance`, `ananicy-cpp`, or active `gamemoded` renicing (`renice > 0`) is detected; completely hidden when zero conflicts exist)*
* **Service Behavior Widget** *(Staged Widget — nested section)*
  * Polling Interval \-Slider
  * Load Threshold \-Slider
  * Watch Mode \-Toggle
  * Detection Level \-Dropdown
  * Fallback Profile \-Dropdown
  * State \-Dropdown
  * eBPF Scheduler \-Toggle
  * \*CallToAction\*
* **Lifecycle Modes Widget** *(Immediate Widget — nested section)*
* **Systemd Unit / Service Boot Persistence** \-LiveToggle
* **Advanced Options** \-LiveToggle *(exposes `Advanced Configuration` and `Thread Settings` nested under `Service Settings`; disabling `Advanced Options` resets all IRQ vector options to disabled and `Affinity Level` to Automatic)*

## **5\. Profile Manager**

* **Per-Process Workload Policies** *(Staged Widget — shared `card_policy.c` across GTK4/Qt6; displays an inline amber warning badge whenever `ananicy-cpp` or active GameMode renicing is detected)*
  * Default Run Policy \-Dropdown *(`Gaming`, `Unrestricted`, `Frequency`, `Workstation`)*
  * Global Wrapper (`--global`) \-Toggle
  * Bypass GPU IRQs (`--no-irq`) \-Toggle
* **Process Profile** *(Nested section — live bounded process rules)*
* **Games Profile** *(Nested section — displays clean `Built-in: <N>  •  Custom: <M>` trigger counts)*
* **Management** \-PopUp *(live profile/process-rule operations)*
  * Backup
  * Save Configuration to Named Profile
  * Restore Configuration from Saved Profile
  * Delete
  * Overwrite

## **6\. Advanced Config *(Gated behind Advanced Options — nested under Service Settings)***

* **AOD Controls (AMD-WMI-AOD)** *(Staged Widget — nested at the very top of Advanced Configuration; capability-gated behind `CAP_AOD` / `Force Show Unsupported Options`; enforces dynamic runtime `*_min`/`*_max` firmware guardrails on probe/profile-load/apply, fails closed per knob if a `*_min` or `*_max` file is absent, treats `ppt`/`tdc`/`edc` as write-only without read-back, and opens a modal notice window stating **"Please Restart to Apply Firmware Settings"** upon Apply)*
  * PPT \-Slider *(slider + synced input field, `W`)*
  * TDC \-Slider *(slider + synced input field, `A`)*
  * EDC \-Slider *(slider + synced input field, `A`)*
  * Mem Clock \-Slider *(slider + synced input field, `MHz`)*
  * IRQ / Firmware SMT \-Toggle *(capability-gated behind `CAP_AOD_SMT`)*
* **Load / Polling Hysteresis Logic** *(Staged Widget — nested section; placeholder stub until Phase 6)*
  * Start/Stop \-Number
  * Bearing \-Slider *(slider + synced input field, `%`)*
  * Baselines \-PopUp *(Up-Threshold, Down-Threshold, Cooldown Timer, Sample Window)*
* **Network Settings** *(Staged Widget — nested section)*
  * **Performance & Throughput:**
    * Default QDisc \-InputField
    * TCP Congestion Control \-Dropdown *(new — probe /proc/sys/net/ipv4/tcp\_available\_congestion\_control)*
    * Throughput Buffer Preset \-Dropdown *(new — Stock, 1 Gbps, 2.5+ Gbps; applies matched rmem\_max, wmem\_max, tcp\_rmem, tcp\_wmem, netdev\_max\_backlog, tcp\_max\_syn\_backlog tuple)*
    * TCP Fast Open \-Number
    * TCP Slow Start After Idle \-Toggle *(new — 0 \= off/active, 1 \= stock)*
    * TCP ECN \-Toggle *(new — 1 \= on, 2 \= fallback/default)*
    * 5G / CGNAT Keepalive \-Toggle *(new — bundles tcp\_keepalive\_time=120, intvl=30, probes=3)*
    * NIC Coalescing Hints \-Toggle
  * **Security & Filtering:**
    * Reverse Path Filter \-Number
    * Accept Source Route \-Toggle
  * **Remote Management:**
    * HTTPS Web Server \-Toggle *(toggles `SERVER_ENABLED` live via `SET_CONFIG` + `server_reload()`)*
    * Server IP Address \-InputField
    * Server Port \-InputField
    * SSH Mode \-Dropdown
* **Kernel Settings** *(Staged Widget — nested section)*
  * **Conditional `sched_ext` Status Banner:** Displays an amber warning banner when full-switch `sched_ext` is loaded (`Active sched_ext scheduler detected (<ops>) — BORE fair-class tunables are bypassed while loaded.`) and dims/disables the four BORE controls (`Burst Penalty Offset`, `CFS Bandwidth Slice`, `Sched BORE`, `Burst Inheritance`) while keeping non-fair-class controls interactive; displays a cyan info badge and keeps BORE controls interactive in partial mode. `Expose Unsupported Options` unlocks dimmed BORE controls while keeping the banner visible.
  * Sched BORE \-Toggle
  * Burst Penalty Offset \-Number
  * Burst Inheritance \-Toggle
  * CFS Bandwidth Slice (BORE Scheduler Tunables) \-Number
  * VM Max Map Count \-InputField
  * Split-Lock Mitigation \-Toggle
  * NMI Watchdog \-Toggle
  * PCIe ASPM Policy \-Dropdown
  * CPU DMA Latency / Deep C-State Guard \-Toggle
  * Transparent Huge Pages \-Dropdown
  * **Optional External SCX Manager Launcher** *(GUI-only popout button pinned at the bottom of the card; probes `$PATH` for `scx-manager` → `⧉ SCX Manager`, falling back to `cachyos-kernel-manager` → `⧉ Kernel & SCX Manager`; visible only when `sched_ext` is supported and a binary resolves, or disabled with tooltip `No external SCX manager found in PATH` under `Expose Unsupported Options`; spawns detached inside the user session)*
* **Developer Mode** \-LiveToggle *(exposes Developer Options)*

## **7\. Thread Settings *(Gated behind Advanced Options — nested under Service Settings between Advanced Config and Developer Options)***

* **Live IRQ / CCD Verification Readout Banner** *(Current Widget — 3-column × 3-row readout showing `IRQ Affinity`, live CCD/core bindings for `GPU`, `NVMe`, `USB`, `NIC`, `Audio`, inline AMD `GPU Steering` verdict, and live `irqbalance` status)*
* **IRQ Vectors Widget** *(Staged Widget — nested section; all vector options default to disabled and are reset to disabled when `Advanced Options` is disabled; displays an inline amber warning badge at the top of the card whenever `irqbalance.service` is active)*
  * **Hardware Affinity Controls:**
    * IRQ Subsystem \-Toggle *(default: disabled)*
    * GPU Interrupts \-Toggle *(default: disabled)*
    * NVMe Storage \-Toggle *(default: disabled)*
    * USB Controllers \-Toggle *(default: disabled)*
    * Network Interfaces \-Toggle *(default: disabled)*
    * Audio Devices \-Toggle *(default: disabled)*
* **Pinning / Affinity Topology Map** *(Staged Widget)*
  * Affinity Level \-Dropdown *(Automatic / By Die / Manual; defaults to Automatic and resets to Automatic when `Advanced Options` is disabled)*
  * Topology Pin/Bind Map \-PopUp *(polls/refreshes while window is open)*
    * amd\_pstate\_prefcore\_ranking Readout *(new — live CPPC preferred-core rank per core)*
    * Core Pin Map

## **8\. Developer Options *(Gated behind Developer Options — nested under Service Settings)***

* **Live Diagnostics & Crash Dumps Widget** *(Immediate Card — nests Real-Time Observer \-PopUp and Analyze Crash CoreDumps \-Button side-by-side on a single horizontal row)*
* **Clang-Tidy Static Analysis Widget** *(Nested section)*
  * Diagnostics \-Toggle, Bugprone \-Toggle, Modernize \-Toggle, Readability \-Toggle, Performance \-Toggle, Portability \-Toggle, Analyzer \-Toggle
  * Analyze and Present Report \-PopUp *(single-line centered action button)*
* **Cppcheck Bug Hunting Widget** *(Nested section)*
  * All Cppcheck Checks \-Toggle, Warning Messages \-Toggle, Coding Style Checks \-Toggle, Performance Suggestions \-Toggle, Portability Warnings \-Toggle, Informational Messages \-Toggle, Unused Functions and Variables \-Toggle
  * Analyze and Present Report \-PopUp *(single-line centered action button)*
* **Valgrind Runtime Analysis Widget** *(Nested section)*
  * Analysis Mode \-Dropdown, Leak Kinds \-Dropdown, High CPU Overhead / Origin Tracking \-Toggle
  * Analyze and Present Report \-PopUp *(single-line centered action button)*
* **Debug Logging** \-LiveToggle
* **Journal Maintenance** *(Nested section)*
  * Archive Session \-PopUp, Manual Rotation \-PopUp
* **Journal Rotation Settings** *(Staged Widget — nested section)*
  * Retention Days \-Number, Max Size \-InputField
  * \*CallToAction\*
* **Audits** *(Nested section)*
  * Timer Measuring Switching Latency \-LiveToggle *(new)*
  * Hardware 'Dry Run' Mode \-PopUp *(new)*
* **UI Overrides Footer Widget** *(Staged Widget)*
  * Force Show Unsupported Options (Disables Discovery Logic) \-Toggle
  * \*CallToAction\*

## **9\. Y-Cruncher *(Dedicated Runner Page — hides sidebar global CallToAction)***

* **Mode & Global Execution Controls** *(Left column; expands vertically when maximized)*
  * Operation Mode, Skip Startup Warnings, Process Priority, Memory Limit, tucked/dimmed Thread Count (`Auto` + spinbox), CPU Affinity / CCD Pinning, `Start Run` / `Cancel / Abort`, `Export .cfg Profile` / `Load .cfg Profile`, and `Open Log Directory`
* **Benchmark / Stress Parameters & Telemetry Output** *(Right column; expands vertically when maximized)*
  * Dynamic operation parameters (e.g., Digit Size, Computation Mode, Output Digits, Validation File)
  * **Telemetry & Live Output:** Status badge, progress bar, compact 2×2 metric tiles (`COMPUTE`, `WALL`, `EFFICIENCY`, `PEAK RAM`), validation/hardware summary line, and collapsible **Raw Output Log** disclosure pane
* **Y-Cruncher Engine Footer** *(Pinned full-width bottom footer showing binary path, version, build, and dispatched ISA)*

## **10\. Extras**

* **Interface Theme** *(Staged Widget — nested section)*
  * Main Theme \-Dropdown, Color \-Dropdown, Font \-Dropdown, Size (ptx) \-Number, Widget Update Interval (ms) \-Number *(250–5000 ms live telemetry cadence)*
* **Card Behavior** *(Staged Widget — shared `card_layout.c` across GTK4/Qt6)*
  * Card Columns \-Dropdown *(1, 2, 3, or 4 columns)*
  * Card Repositioning \-Toggle *(enables title-bar hold-to-grab drag-and-drop card reordering and placement into empty column drop zones; per-page column layouts persist in `~/.config/x3d-toggle/card-layout.conf`)*
* **Desktop Widgets & Status Notifier Item** *(Staged Widget — shared `card_options.c` across GTK4/Qt6)*
  * Pin to Desktop \-Toggle
  * KDE6 Plasma Widget (Plasmoid) \-Toggle *(installs/manages `org.x3dtoggle.plasmoid` when `x3d-toggle-plasmoid` is present)*
  * Status Notifier (SNI) \-Toggle *(auto-suppressed when `org.x3dtoggle.plasmoid` holds `$XDG_RUNTIME_DIR/x3d-toggle/plasmoid.lock`)*
  * Tray & Popover Theme \-Dropdown (`System Theme` default with zero custom QSS/CSS, or `User-Defined Theme`; persisted to `~/.config/x3d-toggle/sni.conf` and `DESKTOP_SET SNI_THEME_MODE`)
  * SNI Status Badge \-Toggle, SNI Rich Tooltip \-Toggle, and Configure SNI Theme & Tooltip \-PopUp
* **Document Viewer** \-PopUp
  * README, Help, Great Book of Insults, Manpage, Architecture, Disclaimer, License, etc
* **About** *(2-Line Full-Width Footer Card pinned at the bottom of Extras)*
  * Line 1: `X3D Toggle  v2.2.0  •  Author: Pyrotiger`
  * Line 2: `Release Year: 2026  •  License: GPLv3`
* **EMERGENCY OVERRIDE Widget** *(Nested section; steady high-contrast danger border; gated behind confirmation prompt before resetting all states to defaults, returning control to drivers, and erasing saved profiles)*
