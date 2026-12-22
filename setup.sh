#!/bin/sh
## `setup.sh`
## Interactive Post-Installation Setup Guide for X3D Toggle.
## Configures user preferences, runtime state, and all settings.conf variables.
## Must be run as root after the package is installed.
## Usage: sudo make setup

set -e
export X3D_EXEC=1
export X3D_SETUP=1
GTK_INSTALLED="${X3D_GTK_BUILT:-0}"
QT6_INSTALLED="${X3D_QT6_BUILT:-0}"
ZENITY_INSTALLED="${X3D_ZENITY_BUILT:-0}"
KDIALOG_INSTALLED="${X3D_KDIALOG_BUILT:-0}"
GUI_INSTALLED="${X3D_GUI_BUILT:-0}"
DEFAULT_UX_CHOICE="${X3D_DEFAULT_UX:-qt6}"
DEFAULT_GUI_CHOICE="${X3D_DEFAULT_GUI:-kdialog}"
: "${UP:=↑}"
: "${RIGHT:=→}"
: "${DOWN:=↓}"
: "${LEFT:=←}"
: "${MIN_REGULAR_UID:=1000}"

if [ -f "./framework/framework.sh" ]; then
    . "./framework/framework.sh"
elif [ -f "/usr/lib/x3d-toggle/framework/framework.sh" ]; then
    . "/usr/lib/x3d-toggle/framework/framework.sh"
else
    echo "⚠️  Warning: framework.sh not found. Proceeding with standard terminal I/O."
    XOUT="❌"; WARN="⚠️"; ALRIGHT="✔️"; QUERY="❓"; ROCKET="🚀"; GEAR="⚙️"; RELOAD="🔄"; INFO="🌐"
    printf_step() { printf "  > %s\n" "$*"; }
    printf_step_no_nl() { printf "  > %s" "$*"; }
    printf_center() { echo "=== $* ==="; }
    printf_br() { echo ""; }
    printf_divider() { echo "----------------------------------------"; }
fi

: "${SEQ_UP:=$(printf '\033[A')}"
: "${SEQ_RIGHT:=$(printf '\033[C')}"
: "${SEQ_DOWN:=$(printf '\033[B')}"
: "${SEQ_LEFT:=$(printf '\033[D')}"

if [ "$(id -u)" -ne 0 ]; then
    printf_step "${XOUT} Error: setup.sh must be run with sudo/root privileges."
    printf_step "Try: sudo make setup"
    exit 1
fi

CONF_FILE="${X3D_CONF:-/etc/x3d-toggle.d/settings.conf}"

if [ ! -f "$CONF_FILE" ]; then
    printf_step "${WARN} Configuration file not found at $CONF_FILE."
    printf_step "Installation not detected. Running installer..."
    if [ -f "./install.sh" ]; then
        sh ./install.sh
        if [ ! -f "$CONF_FILE" ]; then
             printf_step "${XOUT} Error: Installation failed to create configuration."
             exit 1
        fi
        . "$CONF_FILE"
    else
        printf_step "${XOUT} Error: ./install.sh not found. Please run 'make install'."
        exit 1
    fi
fi

. "$CONF_FILE"

if [ "${X3D_SYSTEM_SYNCED:-0}" != "1" ]; then
    printf_step "${RELOAD} Syncing system identity and hardware permissions..."
    systemd-sysusers
    systemd-tmpfiles --create "/usr/lib/tmpfiles.d/x3d-toggle-tmpfiles.conf"
    udevadm control --reload-rules
    udevadm trigger
    systemctl daemon-reload
    printf_step "2,${ALRIGHT} System synchronized."
fi

set_config() {
    _key="$1"
    _val="$2"
    _temp_file="${CONF_FILE}.tmp"
    _found=0
    while IFS= read -r _l_line || [ -n "$_l_line" ]; do
        case "$_l_line" in
            "${_key}="*)
                echo "${_key}=${_val}"
                _found=1
                ;;
            *) echo "$_l_line" ;;
        esac
    done < "$CONF_FILE" > "$_temp_file"
    if [ "$_found" -eq 0 ]; then
        echo "${_key}=${_val}" >> "$_temp_file"
    fi
    if ! mv -f "$_temp_file" "$CONF_FILE"; then
        _err_msg="setup.sh failed to write configuration key: $_key"
        x3d-toggle ux-log "$_err_msg" 2>/dev/null || true
        printf '%s\n' "$_err_msg" >&2
        command -v logger >/dev/null 2>&1 && logger -t x3d-toggle-setup "$_err_msg" || true
        printf_step "${XOUT} Error: Failed to write to $CONF_FILE"
    fi

    # Keep /etc/x3d-toggle.d/runtime.conf synchronized with settings.conf
    _runtime_conf="/etc/x3d-toggle.d/runtime.conf"
    _legacy_runtime_conf="/etc/x3d-toggle.d/daemon.conf"
    if [ -f "$_legacy_runtime_conf" ]; then
        if [ ! -f "$_runtime_conf" ]; then
            install -m0600 "$_legacy_runtime_conf" "$_runtime_conf"
        fi
        rm -f "$_legacy_runtime_conf"
    fi
    if [ -f "$_runtime_conf" ]; then
        _d_tmp="${_runtime_conf}.tmp"
        _d_found=0
        _d_in_sec=0
        while IFS= read -r _d_line || [ -n "$_d_line" ]; do
            case "$_d_line" in
                "["*|"    ["*)
                    if [ "$_d_in_sec" -eq 0 ] && [ "$_d_found" -eq 0 ]; then
                        printf "%s=%s\n\n" "$_key" "$_val"
                        _d_found=1
                    fi
                    _d_in_sec=1
                    printf "%s\n" "${_d_line#    }"
                    ;;
                "${_key}="*|"    ${_key}="*)
                    if [ "$_d_in_sec" -eq 0 ] && [ "$_d_found" -eq 0 ]; then
                        printf "%s=%s\n" "$_key" "$_val"
                        _d_found=1
                    fi
                    ;;
                *)
                    printf "%s\n" "${_d_line#    }"
                    ;;
            esac
        done < "$_runtime_conf" > "$_d_tmp"
        if [ "$_d_found" -eq 0 ]; then
            printf "%s=%s\n" "$_key" "$_val" >> "$_d_tmp"
        fi
        chmod 0600 "$_d_tmp" 2>/dev/null || true
        if id -u x3d-toggle >/dev/null 2>&1 && getent group x3d-toggle >/dev/null 2>&1; then
            chown x3d-toggle:x3d-toggle "$_d_tmp" 2>/dev/null || true
        fi
        mv -f "$_d_tmp" "$_runtime_conf"
    fi
}

resolve_actual_user() {
    ACTUAL_USER="${SUDO_USER:-}"
    if [ -z "$ACTUAL_USER" ] || [ "$ACTUAL_USER" = "root" ]; then
        LOGNAME_USER="$(logname 2>/dev/null || true)"
        if [ -n "$LOGNAME_USER" ] && [ "$LOGNAME_USER" != "root" ] && id "$LOGNAME_USER" >/dev/null 2>&1; then
            ACTUAL_USER="$LOGNAME_USER"
        fi
    fi
    if [ -z "$ACTUAL_USER" ] || [ "$ACTUAL_USER" = "root" ]; then
        ACTUAL_USER="$(awk -F: -v min_uid="$MIN_REGULAR_UID" '($3 >= min_uid) && ($1 != "nobody") && ($7 !~ /(nologin|false)$/) { print $1; exit }' /etc/passwd)"
    fi
    if [ -n "$ACTUAL_USER" ] && id "$ACTUAL_USER" >/dev/null 2>&1; then
        ACTUAL_GROUP="$(id -gn "$ACTUAL_USER")"
    else
        ACTUAL_USER=""
        ACTUAL_GROUP=""
    fi
}

run_framework_script() {
    _script_name="$1"
    if [ -f "./framework/$_script_name" ]; then
        X3D_EXEC=1 sh "./framework/$_script_name"
        return $?
    elif [ -f "/usr/lib/x3d-toggle/framework/$_script_name" ]; then
        X3D_EXEC=1 sh "/usr/lib/x3d-toggle/framework/$_script_name"
        return $?
    fi
    return 1
}

probe_host_ui() {
    HOST_HAS_GTK4=0
    if command -v pkg-config >/dev/null 2>&1 && pkg-config --exists gtk4 libadwaita-1 gio-unix-2.0 2>/dev/null; then
        HOST_HAS_GTK4=1
    fi
    HOST_HAS_QT6=0
    if command -v cmake >/dev/null 2>&1 && command -v pkg-config >/dev/null 2>&1 &&
       pkg-config --exists Qt6Core Qt6Widgets 2>/dev/null; then
        HOST_HAS_QT6=1
    fi
    HOST_HAS_QML=0
    if command -v cmake >/dev/null 2>&1 && command -v pkg-config >/dev/null 2>&1 &&
       pkg-config --exists Qt6Core Qt6Qml 2>/dev/null; then
        HOST_HAS_QML=1
    fi
    HOST_HAS_WEB=0
    if command -v go >/dev/null 2>&1 && command -v openssl >/dev/null 2>&1; then
        HOST_HAS_WEB=1
    fi
    _de="${XDG_CURRENT_DESKTOP:-${DESKTOP_SESSION:-}}"
    if [ -z "$_de" ] && [ -n "$ACTUAL_USER" ]; then
        if pgrep -u "$ACTUAL_USER" -x plasmashell >/dev/null 2>&1; then
            _de="KDE"
        elif pgrep -u "$ACTUAL_USER" -x gnome-shell >/dev/null 2>&1; then
            _de="GNOME"
        fi
    fi
    HOST_PREFER_KDE=0
    case "$_de" in
        *KDE*|*kde*|*Plasma*|*plasma*|*LXQt*|*lxqt*) HOST_PREFER_KDE=1 ;;
    esac
    if [ "$HOST_PREFER_KDE" -eq 0 ] && [ "$HOST_HAS_GTK4" -eq 0 ] && [ "$HOST_HAS_QT6" -eq 1 ]; then
        HOST_PREFER_KDE=1
    fi
}

quick_setup() {
    _mode="$1"
    case "$_mode" in
        "y") _m_text="FULL (All Packages + Dev)"; _dev=1; _int=1; _full=1 ;;
        "n") _m_text="MINIMAL (Basic Config - No UX/GUI)"; _dev=0; _int=0; _full=0 ;;
        "s") _m_text="STANDARD (Host-Probed Suite - No Dev)"; _dev=0; _int=1; _full=0 ;;
        "l") _m_text="DEV-MINIMAL (Developer Tools Only - No UX/GUI)"; _dev=1; _int=0; _full=0 ;;
    esac
    printf_step "${GEAR} Running Quick Setup: $_m_text"

    set_config "EBPF_ENABLE" "1"
    set_config "DETECTION_LEVEL" "2"
    set_config "POLLING_INTERVAL" "3"
    set_config "LOAD_THRESHOLD" "50"
    set_config "AFFINITY_LEVEL" "0"
    set_config "FALLBACK_PROFILE" "default"
    set_config "ADVANCED_CONFIG_ENABLE" "$_dev"
    set_config "DEV_ENABLE" "$_dev"
    set_config "DEBUG_ENABLE" "$_dev"
    set_config "DEFAULT_LAUNCH" "ux"
    if [ "$_dev" = "1" ] && [ ! -f "/usr/lib/x3d-toggle/extras/dev/dev-toolsets/debug.sh" ] && [ -f "./Makefile" ]; then
        make install-dev DESTDIR="" >/dev/null 2>&1 || printf_step "2,${WARN} Optional developer environment install skipped."
    fi

    resolve_actual_user
    if [ "$_int" = "1" ]; then
        # Desktop Integration
        if [ -n "$ACTUAL_USER" ]; then
            _u_home="$(getent passwd "$ACTUAL_USER" 2>/dev/null | cut -d: -f6)"
            [ -n "$_u_home" ] || _u_home="$(awk -F: -v u="$ACTUAL_USER" '$1 == u { print $6; exit }' /etc/passwd 2>/dev/null)"
            _d_dir="${_u_home:+$_u_home/Desktop}"
            if [ -n "$_d_dir" ] && [ -d "$_d_dir" ] && [ -f "/usr/share/applications/x3d-toggle.desktop" ]; then
                cp "/usr/share/applications/x3d-toggle.desktop" "$_d_dir/"
                chown "$ACTUAL_USER:$ACTUAL_GROUP" "$_d_dir/x3d-toggle.desktop"
                chmod 755 "$_d_dir/x3d-toggle.desktop"
                if command -v gio >/dev/null 2>&1; then
                    sudo -u "$ACTUAL_USER" gio set "$_d_dir/x3d-toggle.desktop" metadata::trusted true 2>/dev/null || true
                fi
                printf_step "2,${ALRIGHT} Desktop icon created."
            fi
        fi

        probe_host_ui
        if [ "${X3D_GUI_HANDLED:-0}" = "1" ]; then
            [ -x "/usr/bin/x3d-toggle-gtk4" ] && GTK_INSTALLED=1
            [ -x "/usr/bin/x3d-toggle-qt6" ] && QT6_INSTALLED=1
            [ -x "/usr/bin/x3d-toggle-zenity" ] && ZENITY_INSTALLED=1
            [ -x "/usr/bin/x3d-toggle-kdialog" ] && KDIALOG_INSTALLED=1
        elif [ "$_full" = "1" ]; then
            # Full suite: install all available UX/GUI packages; default qt6 + kdialog
            if [ "$HOST_HAS_GTK4" -eq 1 ]; then
                if run_framework_script "gtk.sh"; then
                    GTK_INSTALLED=1
                    ZENITY_INSTALLED=1
                else
                    printf_step "${WARN} GTK4 UX installer failed."
                fi
            fi
            if [ "$HOST_HAS_QT6" -eq 1 ]; then
                if run_framework_script "qt6.sh"; then
                    QT6_INSTALLED=1
                else
                    printf_step "${WARN} Qt6 UX installer failed."
                fi
                if run_framework_script "kdialog.sh"; then
                    KDIALOG_INSTALLED=1
                else
                    printf_step "${WARN} KDialog/SNI installer failed."
                fi
            fi
            if [ "$HOST_PREFER_KDE" -eq 1 ] && [ "$HOST_HAS_QML" -eq 1 ]; then
                run_framework_script "plasmoid.sh" || printf_step "${WARN} Plasma 6 Plasmoid installer failed."
            fi
            [ "$QT6_INSTALLED" -eq 1 ] && DEFAULT_UX_CHOICE="qt6" || { [ "$GTK_INSTALLED" -eq 1 ] && DEFAULT_UX_CHOICE="gtk4"; }
            [ "$KDIALOG_INSTALLED" -eq 1 ] && DEFAULT_GUI_CHOICE="kdialog" || { [ "$ZENITY_INSTALLED" -eq 1 ] && DEFAULT_GUI_CHOICE="zenity"; }
        else
            # Standard suite: probe host environment to pick matching UX (gtk4/qt6) and Simple GUI (kdialog/zenity)
            if [ "$HOST_PREFER_KDE" -eq 1 ] && [ "$HOST_HAS_QT6" -eq 1 ]; then
                printf_step "2,${INFO} Host KDE/Plasma environment detected — installing Qt6 UX and KDialog GUI."
                if run_framework_script "qt6.sh"; then
                    QT6_INSTALLED=1
                    DEFAULT_UX_CHOICE="qt6"
                fi
                if run_framework_script "kdialog.sh"; then
                    KDIALOG_INSTALLED=1
                    DEFAULT_GUI_CHOICE="kdialog"
                fi
                if [ "$HOST_HAS_QML" -eq 1 ]; then
                    run_framework_script "plasmoid.sh" || true
                fi
            elif [ "$HOST_HAS_GTK4" -eq 1 ]; then
                printf_step "2,${INFO} Host GTK environment detected — installing GTK4 UX and Zenity GUI."
                if run_framework_script "gtk.sh"; then
                    GTK_INSTALLED=1
                    ZENITY_INSTALLED=1
                    DEFAULT_UX_CHOICE="gtk4"
                    DEFAULT_GUI_CHOICE="zenity"
                fi
            elif [ "$HOST_HAS_QT6" -eq 1 ]; then
                printf_step "2,${INFO} Qt6 framework detected — installing Qt6 UX and KDialog GUI."
                if run_framework_script "qt6.sh"; then
                    QT6_INSTALLED=1
                    DEFAULT_UX_CHOICE="qt6"
                fi
                if run_framework_script "kdialog.sh"; then
                    KDIALOG_INSTALLED=1
                    DEFAULT_GUI_CHOICE="kdialog"
                fi
            else
                printf_step "2,${NOTICE} No GTK4/Qt6 development headers found — CLI XUI dashboard (-status) will be used."
            fi
        fi

        [ "$GTK_INSTALLED" -eq 1 ] || [ "$QT6_INSTALLED" -eq 1 ] && GUI_INSTALLED=1
        if command -v update-desktop-database >/dev/null 2>&1; then
            update-desktop-database -q /usr/share/applications 2>/dev/null || true
        fi
        if command -v gtk-update-icon-cache >/dev/null 2>&1 && [ -d /usr/share/icons/hicolor ]; then
            gtk-update-icon-cache -q -t -f /usr/share/icons/hicolor 2>/dev/null || true
        fi
        set_config "DEFAULT_UX" "$DEFAULT_UX_CHOICE"
        set_config "DEFAULT_GUI" "$DEFAULT_GUI_CHOICE"
        set_config "DEFAULT_LAUNCH" "ux"

        # Group Configuration
        if [ -n "$ACTUAL_USER" ] && [ "$ACTUAL_USER" != "root" ]; then
            usermod -aG x3d-toggle "$ACTUAL_USER"
            printf_step "2,${ALRIGHT} User '$ACTUAL_USER' added to 'x3d-toggle' group."
        fi

        # Runtime Service Autostart (restart so freshly written runtime.conf is loaded)
        set_config "RUNTIME_STATE" "default"
        systemctl enable x3d-toggle.service || :
        systemctl restart x3d-toggle.service || :
        sleep 2
        if systemctl is-active --quiet x3d-toggle.service; then
            printf_step "2,${ALRIGHT} Runtime service activated and autostart enabled."
        else
            printf_step "2,${WARN} Warning: Runtime service failed to start. Check 'journalctl -u x3d-toggle'."
            set_config "RUNTIME_STATE" "manual"
        fi
    else
        set_config "DEFAULT_UX" "$DEFAULT_UX_CHOICE"
        set_config "DEFAULT_GUI" "$DEFAULT_GUI_CHOICE"
    fi

    if [ "${X3D_DEPLOY:-0}" != "1" ]; then
        printf_br
        printf_divider
        printf_center "${GEAR} Setup Complete! ${GEAR}"
        printf_center "Settings saved to $CONF_FILE"
        if [ "$GUI_INSTALLED" -eq 1 ]; then
            printf_br
            printf_center "${GEAR} Launch Advanced UX via 'x3d-toggle ux' (or 'x3d-toggle')."
        fi
        if [ "$KDIALOG_INSTALLED" -eq 1 ] || [ "$ZENITY_INSTALLED" -eq 1 ]; then
            printf_br
            printf_center "${GEAR} Launch Simple GUI via 'x3d-toggle gui' ('kdialog' / 'zenity')."
        fi
        printf_signature
    fi
    exit 0
}

if [ -n "$X3D_SETUP_MODE" ]; then
    _key="CI_AUTO"
    case "$X3D_SETUP_MODE" in
        full) _key="$SEQ_UP" ;;
        standard) _key="$SEQ_RIGHT" ;;
        minimal) _key="$SEQ_DOWN" ;;
        dev) _key="$SEQ_LEFT" ;;
    esac
else
    printf_br
    printf_center "${ROCKET} X3D Toggle Interactive Setup Guide ${ROCKET}"
    printf_divider

    printf_step "Press ${UP}    for FULL SUITE CONFIGURATION (Defaults + YES to all + DEV)"
    printf_step "Press ${RIGHT} for STANDARD SUITE CONFIGURATION (Defaults + YES to all - NO DEV)"
    printf_step "Press ${DOWN}  for MINIMAL SUITE CONFIGURATION (Defaults + NO to all - NO DEV)"
    printf_step "Press ${LEFT}  for DEV-MINIMAL SUITE CONFIGURATION (Minimal Defaults + DEVELOPER MODE)"
    printf_step "Press ${COLOR_RED}[ENTER]${COLOR_RESET} for INTERACTIVE SETUP AND CONFIGURATION"
    printf_br

    _old_stty=$(stty -g)
    trap 'stty "$_old_stty"' EXIT INT TERM HUP
    stty -icanon -echo min 1 time 30
    _key=$(dd bs=3 count=1 2>/dev/null)
    stty "$_old_stty"
    trap - EXIT INT TERM HUP
fi

if [ "$_key" = "$SEQ_UP" ]; then quick_setup "y"
elif [ "$_key" = "$SEQ_DOWN" ]; then quick_setup "n"
elif [ "$_key" = "$SEQ_RIGHT" ]; then quick_setup "s"
elif [ "$_key" = "$SEQ_LEFT" ]; then quick_setup "l"
fi

printf_step "This wizard will configure your runtime service preferences."
printf_step "Target Configuration: $CONF_FILE"
printf_br

printf_step "[1] Workload Detection Engine"
printf_step "2,eBPF is highly recommended for zero-overhead kernel-level scheduling."
printf_step "2,Procfs polling is a fallback for incompatible kernels."
printf_step_no_nl "${QUERY} Enable eBPF Scheduler? (Highly Recommended) [Y/n] "
read -r opt_ebpf
case "$opt_ebpf" in
    [Nn]*) set_config "EBPF_ENABLE" "0" ;;
    *)     set_config "EBPF_ENABLE" "1" ;;
esac
printf_br

printf_step "[2] Detection Level"
printf_step "2,Strict (1): Only respects explicit gamemode/steam launches."
printf_step "2,Loose  (2): Aggressively scans high-load .desktop apps."
printf_step_no_nl "${QUERY} Set detection level [1/2] (Default: 2): "
read -r opt_detect
case "$opt_detect" in
    1) set_config "DETECTION_LEVEL" "1" ;;
    *) set_config "DETECTION_LEVEL" "2" ;;
esac
printf_br

printf_step "[3] Performance Thresholds"
printf_step "2,Polling Interval (1-10s): How often the runtime service checks activity."
printf_step_no_nl "${QUERY} Set Polling Interval [Default: 3]: "
read -r opt_poll
[ -z "$opt_poll" ] && opt_poll="${POLLING_INTERVAL:-3}"
set_config "POLLING_INTERVAL" "$opt_poll"

printf_step "2,Load Threshold (10-90%): Total CPU usage required to trigger throughput mode."
printf_step_no_nl "${QUERY} Set Compute Load Threshold [Default: 50]: "
read -r opt_load
[ -z "$opt_load" ] && opt_load="${LOAD_THRESHOLD:-50}"
set_config "LOAD_THRESHOLD" "$opt_load"
printf_br

printf_step "[4] Core Affinity Management"
printf_step "2,Auto   (0): Sysfs caching only. OS handles thread priority."
printf_step "2,By Die (1): Strictly maps detected games to the 3D V-Cache CCD."
printf_step "2,Manual (2): Uses custom defined affinity mask."
printf_step_no_nl "${QUERY} Set Affinity Mode [0/1/2] (Default: 0): "
read -r opt_affinity
case "$opt_affinity" in
    1) set_config "AFFINITY_LEVEL" "1" ;;
    2) 
       set_config "AFFINITY_LEVEL" "2" 
       printf_step_no_nl "2,${QUERY} Enter Manual Affinity Mask (e.g., 0-7,16-23): "
       read -r opt_mask
       set_config "AFFINITY_MASK" "$opt_mask"
       ;;
    *) set_config "AFFINITY_LEVEL" "0" ;;
esac
printf_br

printf_step "[5] Fallback Hardware Profile"
printf_step "2,The hardware profile to apply when no games/load are detected."
printf_step "2,Options: cache, frequency, default"
printf_step_no_nl "${QUERY} Set Fallback Profile [Default: default]: "
read -r opt_fallback
case "$opt_fallback" in
    cache|frequency) set_config "FALLBACK_PROFILE" "$opt_fallback" ;;
    *) set_config "FALLBACK_PROFILE" "default" ;;
esac
printf_br

printf_step "[6] Advanced / Developer Options"
printf_step_no_nl "${QUERY} Enable Developer Mode (Extended diagnostics/stress tests)? [y/N] "
read -r opt_dev
case "$opt_dev" in
    [Yy]*)
        set_config "ADVANCED_CONFIG_ENABLE" "1"
        set_config "DEV_ENABLE" "1"
        if [ ! -f "/usr/lib/x3d-toggle/extras/dev/dev-toolsets/debug.sh" ] && [ -f "./Makefile" ]; then
            if make install-dev DESTDIR="" >/dev/null 2>&1; then
                printf_step "2,${ALRIGHT} Optional developer environment installed."
            else
                printf_step "2,${WARN} Optional developer environment install failed."
            fi
        fi
        ;;
    *)
        set_config "DEV_ENABLE" "0"
        ;;
esac

printf_step_no_nl "${QUERY} Enable Debug Logging? [y/N] "
read -r opt_debug
case "$opt_debug" in
    [Yy]*) set_config "DEBUG_ENABLE" "1" ;;
    *)     set_config "DEBUG_ENABLE" "0" ;;
esac
printf_br

# Reliably capture the human user without assuming UID 1000 exists
ACTUAL_USER="${SUDO_USER:-}"

if [ -z "$ACTUAL_USER" ]; then
    LOGNAME_USER="$(logname 2>/dev/null || true)"
    if [ -n "$LOGNAME_USER" ] && [ "$LOGNAME_USER" != "root" ] && id "$LOGNAME_USER" >/dev/null 2>&1; then
        ACTUAL_USER="$LOGNAME_USER"
    fi
fi

if [ -z "$ACTUAL_USER" ]; then
    ACTUAL_USER="$(awk -F: -v min_uid="$MIN_REGULAR_UID" '($3 >= min_uid) && ($1 != "nobody") && ($7 !~ /(nologin|false)$/) { print $1; exit }' /etc/passwd)"
fi

if [ -z "$ACTUAL_USER" ] || ! id "$ACTUAL_USER" >/dev/null 2>&1; then
    echo "❌ Error: Could not determine a valid non-root user for desktop integration."
    exit 1
fi

# Dynamically fetch the primary group and home directory for the user
ACTUAL_GROUP=$(id -gn "$ACTUAL_USER")
ACTUAL_HOME="$(getent passwd "$ACTUAL_USER" 2>/dev/null | cut -d: -f6)"
[ -n "$ACTUAL_HOME" ] || ACTUAL_HOME="$(awk -F: -v u="$ACTUAL_USER" '$1 == u { print $6; exit }' /etc/passwd 2>/dev/null)"
DESKTOP_DIR="${ACTUAL_HOME:+$ACTUAL_HOME/Desktop}"

if [ -n "$DESKTOP_DIR" ] && [ -d "$DESKTOP_DIR" ] && [ -f "/usr/share/applications/x3d-toggle.desktop" ]; then
    printf_step "[7] Desktop Integration"
    printf_step_no_nl "${QUERY} Add X3D Toggle to your Desktop? [y/N] "
    read -r opt_desktop
    case "$opt_desktop" in
        [Yy]*)
            TARGET="$DESKTOP_DIR/x3d-toggle.desktop"
            cp "/usr/share/applications/x3d-toggle.desktop" "$TARGET"
            chown "$ACTUAL_USER:$ACTUAL_GROUP" "$TARGET"
            chmod 0755 "$TARGET"
            printf_step "2,${ALRIGHT} Desktop icon created with safe permissions and owned by $ACTUAL_USER."
            ;;
    esac
    printf_br
fi

if [ -n "$ACTUAL_USER" ] && [ "$ACTUAL_USER" != "root" ]; then
    probe_host_ui
    printf_step "[8] Advanced UX & Simple GUI Frontends (Optional)"
    if [ "${X3D_GTK_BUILT:-0}" = "1" ] && [ -x "/usr/bin/x3d-toggle-gtk4" ]; then
        GTK_INSTALLED=1
        ZENITY_INSTALLED=1
        printf_step "2,${ALRIGHT} GTK4 UX & Zenity GUI already compiled and installed."
    elif [ "$HOST_HAS_GTK4" -eq 1 ]; then
        printf_step_no_nl "${QUERY} Install GTK4 UX & Zenity Simple GUI? [y/N] "
        read -r opt_gtk
        case "$opt_gtk" in
            [Yy]*)
                if run_framework_script "gtk.sh"; then
                    GTK_INSTALLED=1
                    ZENITY_INSTALLED=1
                else
                    printf_step "2,${WARN} GTK4 UX install failed. Skipping."
                fi
                ;;
        esac
    else
        printf_step "2,${NOTICE} GTK4/libadwaita headers not detected — skipping GTK4 UX."
    fi

    if [ "${X3D_QT6_BUILT:-0}" = "1" ] && [ -x "/usr/bin/x3d-toggle-qt6" ]; then
        QT6_INSTALLED=1
        printf_step "2,${ALRIGHT} Qt6 UX already compiled and installed."
    elif [ "$HOST_HAS_QT6" -eq 1 ]; then
        printf_step_no_nl "${QUERY} Install Qt6/Plasma Advanced UX? [y/N] "
        read -r opt_qt6
        case "$opt_qt6" in
            [Yy]*)
                if run_framework_script "qt6.sh"; then
                    QT6_INSTALLED=1
                else
                    printf_step "2,${WARN} Qt6 UX install failed. Skipping."
                fi
                ;;
        esac
    fi

    printf_br
    printf_step "[9] KDialog Simple GUI, SNI & Plasma Widgets (Optional — Requires Qt6)"
    if [ "${X3D_KDIALOG_BUILT:-0}" = "1" ] && [ -x "/usr/bin/x3d-toggle-kdialog" ]; then
        KDIALOG_INSTALLED=1
        printf_step "2,${ALRIGHT} KDialog/SNI helpers already installed."
    elif [ "${X3D_KDIALOG_PROMPTED:-0}" = "1" ]; then
        printf_step "2,${NOTICE} KDialog/SNI selection already handled during install."
    elif [ "$HOST_HAS_QT6" -ne 1 ]; then
        printf_step "2,${NOTICE} Qt6 framework not detected — skipping KDialog, SNI, and Plasma widgets."
    else
        printf_step_no_nl "${QUERY} Install KDialog Simple GUI & SNI tray launcher? [y/N] "
        read -r opt_kdialog
        case "$opt_kdialog" in
            [Yy]*)
                if run_framework_script "kdialog.sh"; then
                    KDIALOG_INSTALLED=1
                else
                    printf_step "2,${WARN} KDialog/SNI install failed. Skipping."
                fi
                ;;
        esac
    fi

    if [ "${X3D_PLASMOID_BUILT:-0}" = "1" ]; then
        printf_step "2,${ALRIGHT} Native KDE Plasma 6 Plasmoid already installed."
    elif [ "$HOST_PREFER_KDE" -eq 1 ] && [ "$HOST_HAS_QML" -eq 1 ]; then
        printf_step_no_nl "${QUERY} Install optional native KDE Plasma 6 Plasmoid? [y/N] "
        read -r opt_plasmoid
        case "$opt_plasmoid" in
            [Yy]*)
                run_framework_script "plasmoid.sh" || printf_step "2,${WARN} Plasma 6 Plasmoid install failed. Skipping."
                ;;
        esac
    fi

    if [ "${X3D_WEB_BUILT:-0}" = "1" ] && [ -x "/usr/bin/x3d-toggle-web" ]; then
        printf_step "2,${ALRIGHT} HTTPS Remote Web UI already installed."
    elif [ "$HOST_HAS_WEB" -eq 1 ]; then
        printf_step_no_nl "${QUERY} Install optional HTTPS Remote Web UI? [y/N] "
        read -r opt_web
        case "$opt_web" in
            [Yy]*)
                if run_framework_script "webserver.sh"; then
                    systemctl daemon-reload 2>/dev/null || true
                else
                    printf_step "2,${WARN} HTTPS Web UI install failed. Skipping."
                fi
                ;;
        esac
    fi

    if command -v update-desktop-database >/dev/null 2>&1; then
        update-desktop-database -q /usr/share/applications 2>/dev/null || true
    fi
    if command -v gtk-update-icon-cache >/dev/null 2>&1 && [ -d /usr/share/icons/hicolor ]; then
        gtk-update-icon-cache -q -t -f /usr/share/icons/hicolor 2>/dev/null || true
    fi

    [ "$GTK_INSTALLED" -eq 1 ] || [ "$QT6_INSTALLED" -eq 1 ] && GUI_INSTALLED=1
    if [ "$GTK_INSTALLED" -eq 1 ] && [ "$QT6_INSTALLED" -eq 1 ]; then
        printf_step_no_nl "${QUERY} Choose default Advanced UX [qt6/gtk4] (Default: qt6): "
        read -r opt_def_ux
        case "$opt_def_ux" in
            gtk4|gtk) DEFAULT_UX_CHOICE="gtk4" ;;
            *)        DEFAULT_UX_CHOICE="qt6" ;;
        esac
    elif [ "$QT6_INSTALLED" -eq 1 ]; then
        DEFAULT_UX_CHOICE="qt6"
    elif [ "$GTK_INSTALLED" -eq 1 ]; then
        DEFAULT_UX_CHOICE="gtk4"
    fi

    if [ "$KDIALOG_INSTALLED" -eq 1 ] && [ "$ZENITY_INSTALLED" -eq 1 ]; then
        printf_step_no_nl "${QUERY} Choose default Simple GUI [kdialog/zenity] (Default: kdialog): "
        read -r opt_def_gui
        case "$opt_def_gui" in
            zenity) DEFAULT_GUI_CHOICE="zenity" ;;
            *)      DEFAULT_GUI_CHOICE="kdialog" ;;
        esac
    elif [ "$ZENITY_INSTALLED" -eq 1 ]; then
        DEFAULT_GUI_CHOICE="zenity"
    elif [ "$KDIALOG_INSTALLED" -eq 1 ]; then
        DEFAULT_GUI_CHOICE="kdialog"
    fi

    set_config "DEFAULT_UX" "$DEFAULT_UX_CHOICE"
    set_config "DEFAULT_GUI" "$DEFAULT_GUI_CHOICE"
    set_config "DEFAULT_LAUNCH" "ux"

    printf_br
    printf_step "[10] User Group Configuration"
    _l_groups="$(id -nG "$ACTUAL_USER")"
    case " $_l_groups " in
        *" x3d-toggle "*) 
            printf_step "2,${ALRIGHT} User '$ACTUAL_USER' is already a member of the 'x3d-toggle' group."
            ;;
        *)
            printf_step "2,The 'x3d-toggle' group is required for CLI interaction without sudo."
            printf_step_no_nl "2,${QUERY} Add user '$ACTUAL_USER' to the group now? [Y/n] "
            read -r opt_group
            case "$opt_group" in
                [Nn]*) printf_step "2,${WARN} Skipping group addition. You will need 'sudo' for CLI commands." ;;
                *)
                    usermod -aG x3d-toggle "$ACTUAL_USER"
                    printf_step "2,${ALRIGHT} User added to group. Logout/Login still required for the session."
                    ;;
            esac
            ;;
    esac
fi

printf_step "2,${INFO} Enabling the runtime service allows autonomous workload detection."
printf_step_no_nl "2,${QUERY} Enable and start x3d-toggle.service now? [Y/n] "
read -r opt_service
case "$opt_service" in
    [Nn]*)
        printf_step "2,${ALRIGHT} Skipping runtime service activation. You can run 'x3d auto' manually."
        set_config "RUNTIME_STATE" "manual"
        ;;
    *)
        set_config "RUNTIME_STATE" "default"
        systemctl enable --now x3d-toggle.service || :
        sleep 2
        if systemctl is-active --quiet x3d-toggle.service; then
            x3d-toggle default
            printf_step "2,${ALRIGHT} Runtime service activated successfully."
        else
            printf_step "2,${XOUT} Warning: Runtime service failed to start. Check 'journalctl -u x3d-toggle'."
            set_config "RUNTIME_STATE" "manual"
        fi
        ;;
esac

printf_divider
printf_center "${GEAR} Setup Complete! ${GEAR}"
printf_center "You can change these settings later via the UI"
printf_center "or by editing $CONF_FILE."
if [ "$GUI_INSTALLED" -eq 1 ]; then
    printf_br
    printf_center "${GEAR} Launch Advanced UX via 'x3d-toggle ux' (or 'x3d-toggle')."
fi
if [ "$KDIALOG_INSTALLED" -eq 1 ] || [ "$ZENITY_INSTALLED" -eq 1 ]; then
    printf_br
    printf_center "${GEAR} Launch Simple GUI via 'x3d-toggle gui' ('kdialog' / 'zenity')."
fi
printf_signature

## end of SETUP.SH
