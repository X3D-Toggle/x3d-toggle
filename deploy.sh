#!/bin/sh
## `deploy.sh`
## Automated Full-Suite Deployment Pipeline for X3D Toggle.
## Executes a clean teardown, full backend + eBPF + GTK4 GUI build, FHS deployment,
## system configuration, group setup, desktop integration, and service activation
## automatically without interactive prompts.
##
## Usage:
##   sudo ./deploy.sh               # Full automated install (All UX/GUI + Dev; defaults: qt6 + kdialog)
##   sudo ./deploy.sh --standard    # Automated install without Dev (host-probed UX + GUI)
##   sudo ./deploy.sh --minimal     # Minimal backend install only (no UX/GUI)
##   sudo ./deploy.sh --dev-minimal # Minimal backend + Developer tools only (no UX/GUI)
##   sudo ./deploy.sh --interactive # Run interactive setup wizard at Phase 5
##   sudo make deploy

set -e

DEPLOY_MODE="${X3D_SETUP_MODE:-full}"
INTERACTIVE=0
INSTALL_KDIALOG="auto"
INSTALL_PLASMOID="auto"
INSTALL_WEB="auto"

for _arg in "$@"; do
    case "$_arg" in
        --full)        DEPLOY_MODE="full" ;;
        --standard)    DEPLOY_MODE="standard" ;;
        --minimal)     DEPLOY_MODE="minimal" ;;
        --dev|--dev-minimal) DEPLOY_MODE="dev" ;;
        --package)     DEPLOY_MODE="package" ;;
        --kdialog)     INSTALL_KDIALOG="yes" ;;
        --no-kdialog)  INSTALL_KDIALOG="no" ;;
        --plasmoid)    INSTALL_PLASMOID="yes" ;;
        --no-plasmoid) INSTALL_PLASMOID="no" ;;
        --web)         INSTALL_WEB="yes" ;;
        --no-web)      INSTALL_WEB="no" ;;
        --interactive) INTERACTIVE=1 ;;
        -h|--help)
            echo "Usage: ./deploy.sh [--package] or sudo ./deploy.sh [--full|--standard|--minimal|--dev|--dev-minimal|--kdialog|--no-kdialog|--plasmoid|--no-plasmoid|--web|--no-web|--interactive]"
            exit 0
            ;;
        *)
            echo "  ❌ Error: Unknown option '$_arg'. Run './deploy.sh --help' for usage."
            exit 1
            ;;
    esac
done

_l_dir_root="$(cd "$(dirname "$0")" && pwd)"

if [ "$DEPLOY_MODE" = "package" ]; then
    make -C "$_l_dir_root" package
    exit $?
fi

if [ "$(id -u)" -ne 0 ]; then
    if [ -t 0 ] && command -v sudo >/dev/null 2>&1; then
        echo "  🔐 Elevating privileges via sudo for automated deployment..."
        exec sudo X3D_SETUP_MODE="$DEPLOY_MODE" sh "$0" "$@"
    fi
    echo "  ❌ Error: deploy.sh must be run with sudo/root privileges."
    echo "     Try: sudo ./deploy.sh  (or: sudo make deploy)"
    exit 1
fi

export X3D_EXEC=1
cd "$_l_dir_root"

if [ -f "$_l_dir_root/framework/framework.sh" ]; then
    . "$_l_dir_root/framework/framework.sh"
else
    echo "  ❌ Error: Could not locate framework/framework.sh ❌"
    exit 1
fi

# Resolve non-root workspace user so build artifacts remain user-owned
ACTUAL_USER="${SUDO_USER:-}"
if [ -z "$ACTUAL_USER" ] || [ "$ACTUAL_USER" = "root" ]; then
    _log_user="$(logname 2>/dev/null || true)"
    if [ -n "$_log_user" ] && [ "$_log_user" != "root" ] && id "$_log_user" >/dev/null 2>&1; then
        ACTUAL_USER="$_log_user"
    fi
fi
if [ -z "$ACTUAL_USER" ] || [ "$ACTUAL_USER" = "root" ]; then
    ACTUAL_USER="$(awk -F: '($3 >= 1000) && ($1 != "nobody") && ($7 !~ /(nologin|false)$/) { print $1; exit }' /etc/passwd)"
fi
ACTUAL_GROUP=""
if [ -n "$ACTUAL_USER" ] && id "$ACTUAL_USER" >/dev/null 2>&1; then
    ACTUAL_GROUP="$(id -gn "$ACTUAL_USER")"
fi

_deploy_log="$(mktemp "${TMPDIR:-/tmp}/x3d-deploy.XXXXXX")"
cleanup_deploy() {
    rm -f "$_deploy_log"
    if [ -n "$ACTUAL_USER" ] && [ -n "$ACTUAL_GROUP" ]; then
        chown -R "$ACTUAL_USER:$ACTUAL_GROUP" "$_l_dir_root/bin" "$_l_dir_root/build" 2>/dev/null || true
        chown "$ACTUAL_USER:$ACTUAL_GROUP" "$_l_dir_root/src/frontend/webserver/core/xui.json" 2>/dev/null || true
    fi
}
trap cleanup_deploy EXIT INT TERM HUP

run_logged() {
    _phase_msg="$1"
    shift
    printf_step "$_phase_msg"
    if ! "$@" </dev/null >"$_deploy_log" 2>&1; then
        printf_br
        printf_step "❌ Failure during: $_phase_msg"
        printf_divider
        cat "$_deploy_log" >&2
        printf_divider
        exit 1
    fi
}

printf_br
printf_center "🛠️ Starting Automated X3D Toggle Deployment ($DEPLOY_MODE)..."
printf_divider

# Phase 1: Clean teardown of previous installation & stale artifacts
run_logged "🧹 Phase 1: Cleaning previous installation (make purge)..." make purge

# Phase 2: Compile CLI, Runtime Service, Wrapper, eBPF CO-RE object, and synced config
run_logged "🏗️  Phase 2: Compiling core binaries and eBPF module (make all)..." make all

# Phase 3: Deploy binaries, configs, systemd, udev, polkit, icons, and manpage
_install_dev=0
if [ "$DEPLOY_MODE" = "full" ] || [ "$DEPLOY_MODE" = "dev" ]; then
    _install_dev=1
fi
run_logged "📦 Phase 3: Deploying FHS system files and policies (make install)..." make install DESTDIR="" SKIP_FRAMEWORK=1 INSTALL_DEV="$_install_dev"

# Detect host desktop environment & available toolkits for UX/GUI selection
_host_has_gtk4=0
if command -v pkg-config >/dev/null 2>&1 && pkg-config --exists gtk4 libadwaita-1 gio-unix-2.0 2>/dev/null; then
    _host_has_gtk4=1
fi
_host_has_qt6=0
if command -v cmake >/dev/null 2>&1 && command -v pkg-config >/dev/null 2>&1 &&
   pkg-config --exists Qt6Core Qt6Widgets 2>/dev/null; then
    _host_has_qt6=1
fi

_desktop_env="${XDG_CURRENT_DESKTOP:-${DESKTOP_SESSION:-}}"
if [ -z "$_desktop_env" ] && [ -n "$ACTUAL_USER" ]; then
    _desktop_env="$(pgrep -u "$ACTUAL_USER" -x plasmashell >/dev/null 2>&1 && echo "KDE" || true)"
    if [ -z "$_desktop_env" ]; then
        _desktop_env="$(pgrep -u "$ACTUAL_USER" -x gnome-shell >/dev/null 2>&1 && echo "GNOME" || true)"
    fi
fi
_prefer_kde=0
case "$_desktop_env" in
    *KDE*|*kde*|*Plasma*|*plasma*|*LXQt*|*lxqt*) _prefer_kde=1 ;;
esac

X3D_GTK_BUILT=0
X3D_QT6_BUILT=0
X3D_ZENITY_BUILT=0
X3D_KDIALOG_BUILT=0
X3D_GUI_HANDLED=1
X3D_KDIALOG_PROMPTED=1
X3D_DEFAULT_UX="qt6"
X3D_DEFAULT_GUI="kdialog"

if [ "$DEPLOY_MODE" = "full" ]; then
    # Full deploy: install all available UX & Simple GUI packages; set qt6 + kdialog as defaults
    if [ "$_host_has_gtk4" -eq 1 ]; then
        run_logged "🖥️  Phase 4a: Compiling and installing GTK4 UX & Zenity GUI..." \
            env X3D_EXEC=1 SUDO_USER="$ACTUAL_USER" sh "$_l_dir_root/framework/gtk.sh"
        X3D_GTK_BUILT=1
        X3D_ZENITY_BUILT=1
    else
        printf_step "⚠️  Phase 4a: GTK4/libadwaita headers not found — skipping GTK4 UX & Zenity GUI."
    fi

    if [ "$_host_has_qt6" -eq 1 ]; then
        run_logged "🖥️  Phase 4b: Compiling and installing Qt6 UX..." \
            env X3D_EXEC=1 SUDO_USER="$ACTUAL_USER" sh "$_l_dir_root/framework/qt6.sh"
        X3D_QT6_BUILT=1
    else
        printf_step "⏭️  Phase 4b: Qt6 framework not detected — skipping Qt6 UX."
    fi

    if [ "$INSTALL_KDIALOG" = "no" ]; then
        printf_step "⏭️  Phase 4c: Skipping KDialog/SNI/Plasmoid helpers (--no-kdialog)."
    elif [ "$_host_has_qt6" -eq 1 ]; then
        run_logged "🖥️  Phase 4c: Installing KDialog GUI, SNI & Plasma helpers..." \
            env X3D_EXEC=1 SUDO_USER="$ACTUAL_USER" sh "$_l_dir_root/framework/kdialog.sh"
        X3D_KDIALOG_BUILT=1
    else
        printf_step "⏭️  Phase 4c: Qt6 framework not detected — skipping KDialog, SNI, and Plasma widgets."
    fi

    [ "$X3D_QT6_BUILT" -eq 1 ] && X3D_DEFAULT_UX="qt6" || { [ "$X3D_GTK_BUILT" -eq 1 ] && X3D_DEFAULT_UX="gtk4"; }
    [ "$X3D_KDIALOG_BUILT" -eq 1 ] && X3D_DEFAULT_GUI="kdialog" || { [ "$X3D_ZENITY_BUILT" -eq 1 ] && X3D_DEFAULT_GUI="zenity"; }
elif [ "$DEPLOY_MODE" = "standard" ] || [ "$INTERACTIVE" -eq 1 ]; then
    # Standard suite: probe host desktop environment to pick matching UX (gtk4 vs qt6) and Simple GUI (kdialog vs zenity)
    if [ "$_prefer_kde" -eq 1 ] && [ "$_host_has_qt6" -eq 1 ]; then
        run_logged "🖥️  Phase 4a: Host KDE/Plasma detected — compiling and installing Qt6 UX..." \
            env X3D_EXEC=1 SUDO_USER="$ACTUAL_USER" sh "$_l_dir_root/framework/qt6.sh"
        X3D_QT6_BUILT=1
        X3D_DEFAULT_UX="qt6"
    elif [ "$_host_has_gtk4" -eq 1 ]; then
        run_logged "🖥️  Phase 4a: Compiling and installing GTK4 UX & Zenity GUI..." \
            env X3D_EXEC=1 SUDO_USER="$ACTUAL_USER" sh "$_l_dir_root/framework/gtk.sh"
        X3D_GTK_BUILT=1
        X3D_ZENITY_BUILT=1
        X3D_DEFAULT_UX="gtk4"
        X3D_DEFAULT_GUI="zenity"
    elif [ "$_host_has_qt6" -eq 1 ]; then
        run_logged "🖥️  Phase 4a: Compiling and installing Qt6 UX..." \
            env X3D_EXEC=1 SUDO_USER="$ACTUAL_USER" sh "$_l_dir_root/framework/qt6.sh"
        X3D_QT6_BUILT=1
        X3D_DEFAULT_UX="qt6"
    else
        printf_step "⚠️  Phase 4a: Neither GTK4 nor Qt6 headers found — skipping Advanced UX build."
    fi

    if [ "$INSTALL_KDIALOG" = "no" ]; then
        printf_step "⏭️  Phase 4b: Skipping KDialog/SNI/Plasmoid helpers (--no-kdialog)."
    elif [ "$INSTALL_KDIALOG" = "yes" ] || { [ "$_prefer_kde" -eq 1 ] && [ "$_host_has_qt6" -eq 1 ]; } ||
         { [ "$X3D_ZENITY_BUILT" -eq 0 ] && [ "$_host_has_qt6" -eq 1 ] && command -v kdialog >/dev/null 2>&1; }; then
        if [ "$_host_has_qt6" -eq 1 ]; then
            run_logged "🖥️  Phase 4b: Installing KDialog GUI, SNI & Plasma helpers..." \
                env X3D_EXEC=1 SUDO_USER="$ACTUAL_USER" sh "$_l_dir_root/framework/kdialog.sh"
            X3D_KDIALOG_BUILT=1
            X3D_DEFAULT_GUI="kdialog"
        fi
    fi
else
    printf_step "⏭️  Phase 4: Skipping UX and Simple GUI builds for '$DEPLOY_MODE' profile."
fi
X3D_GUI_BUILT=0
[ "$X3D_GTK_BUILT" -eq 1 ] || [ "$X3D_QT6_BUILT" -eq 1 ] && X3D_GUI_BUILT=1

# Phase 4d: Optional HTTPS Remote Web UI (Go //go:embed)
X3D_WEB_BUILT=0
if [ "$INSTALL_WEB" = "no" ]; then
    printf_step "⏭️  Phase 4d: Skipping HTTPS Remote Web UI (--no-web)."
elif [ "$INSTALL_WEB" = "yes" ]; then
    run_logged "🌐 Phase 4d: Compiling and installing HTTPS Remote Web UI..." \
        env X3D_EXEC=1 SUDO_USER="$ACTUAL_USER" sh "$_l_dir_root/framework/webserver.sh"
    systemctl daemon-reload 2>/dev/null || true
    X3D_WEB_BUILT=1
elif [ "$DEPLOY_MODE" = "full" ] || [ "$DEPLOY_MODE" = "standard" ] || [ "$INTERACTIVE" -eq 1 ]; then
    if command -v go >/dev/null 2>&1 && command -v openssl >/dev/null 2>&1; then
        run_logged "🌐 Phase 4d: Compiling and installing HTTPS Remote Web UI..." \
            env X3D_EXEC=1 SUDO_USER="$ACTUAL_USER" sh "$_l_dir_root/framework/webserver.sh"
        systemctl daemon-reload 2>/dev/null || true
        X3D_WEB_BUILT=1
    else
        printf_step "⚠️  Phase 4d: go or openssl not found — skipping optional HTTPS Remote Web UI."
    fi
else
    printf_step "⏭️  Phase 4d: Skipping HTTPS Remote Web UI for '$DEPLOY_MODE' profile."
fi

# Phase 4e: Optional Native KDE Plasma 6 Plasmoid
X3D_PLASMOID_BUILT=0
_host_has_qml=0
if command -v cmake >/dev/null 2>&1 && command -v pkg-config >/dev/null 2>&1 &&
   pkg-config --exists Qt6Core Qt6Qml 2>/dev/null; then
    _host_has_qml=1
fi
if [ "$INSTALL_PLASMOID" = "no" ]; then
    printf_step "⏭️  Phase 4e: Skipping native KDE Plasma 6 Plasmoid (--no-plasmoid)."
elif [ "$INSTALL_PLASMOID" = "yes" ] ||
     { [ "$_prefer_kde" -eq 1 ] && [ "$_host_has_qml" -eq 1 ] && { [ "$DEPLOY_MODE" = "full" ] || [ "$DEPLOY_MODE" = "standard" ] || [ "$INTERACTIVE" -eq 1 ]; }; }; then
    if [ "$_host_has_qml" -eq 1 ]; then
        run_logged "🧩 Phase 4e: Compiling and installing native KDE Plasma 6 Plasmoid..." \
            env X3D_EXEC=1 SUDO_USER="$ACTUAL_USER" sh "$_l_dir_root/framework/plasmoid.sh"
        X3D_PLASMOID_BUILT=1
    else
        printf_step "⚠️  Phase 4e: Qt6Qml headers not found — skipping optional Plasma 6 Plasmoid."
    fi
else
    printf_step "⏭️  Phase 4e: Skipping optional KDE Plasma 6 Plasmoid (not on Plasma or minimal mode)."
fi

# Refresh system desktop and icon caches if utilities exist
if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database -q /usr/share/applications 2>/dev/null || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1 && [ -d /usr/share/icons/hicolor ]; then
    gtk-update-icon-cache -q -t -f /usr/share/icons/hicolor 2>/dev/null || true
fi

# Phase 5: Configure settings.conf + runtime.conf, user groups, desktop icon, and service
printf_step "⚙️  Phase 5: Configuring system settings, permissions, and service..."
if [ -f "$_l_dir_root/setup.sh" ]; then
    if [ "$INTERACTIVE" -eq 1 ]; then
        X3D_SYSTEM_SYNCED=1 X3D_GUI_BUILT="$X3D_GUI_BUILT" X3D_GTK_BUILT="$X3D_GTK_BUILT" X3D_QT6_BUILT="$X3D_QT6_BUILT" X3D_ZENITY_BUILT="$X3D_ZENITY_BUILT" X3D_GUI_HANDLED="$X3D_GUI_HANDLED" X3D_KDIALOG_BUILT="$X3D_KDIALOG_BUILT" X3D_KDIALOG_PROMPTED="$X3D_KDIALOG_PROMPTED" X3D_PLASMOID_BUILT="$X3D_PLASMOID_BUILT" X3D_WEB_BUILT="$X3D_WEB_BUILT" X3D_DEFAULT_UX="$X3D_DEFAULT_UX" X3D_DEFAULT_GUI="$X3D_DEFAULT_GUI" SUDO_USER="$ACTUAL_USER" sh "$_l_dir_root/setup.sh"
    else
        X3D_DEPLOY=1 X3D_SYSTEM_SYNCED=1 X3D_SETUP_MODE="$DEPLOY_MODE" X3D_GUI_BUILT="$X3D_GUI_BUILT" X3D_GTK_BUILT="$X3D_GTK_BUILT" X3D_QT6_BUILT="$X3D_QT6_BUILT" X3D_ZENITY_BUILT="$X3D_ZENITY_BUILT" X3D_GUI_HANDLED="$X3D_GUI_HANDLED" X3D_KDIALOG_BUILT="$X3D_KDIALOG_BUILT" X3D_KDIALOG_PROMPTED="$X3D_KDIALOG_PROMPTED" X3D_PLASMOID_BUILT="$X3D_PLASMOID_BUILT" X3D_WEB_BUILT="$X3D_WEB_BUILT" X3D_DEFAULT_UX="$X3D_DEFAULT_UX" X3D_DEFAULT_GUI="$X3D_DEFAULT_GUI" SUDO_USER="$ACTUAL_USER" \
            sh "$_l_dir_root/setup.sh" </dev/null
    fi
else
    printf_step "⚠️  Notice: setup.sh not found in project root; skipping post-install config."
fi

# Restore workspace ownership so local dev builds never fail with Permission denied
if [ -n "$ACTUAL_USER" ] && [ -n "$ACTUAL_GROUP" ]; then
    chown -R "$ACTUAL_USER:$ACTUAL_GROUP" "$_l_dir_root/bin" "$_l_dir_root/build" 2>/dev/null || true
    chown "$ACTUAL_USER:$ACTUAL_GROUP" "$_l_dir_root/src/frontend/webserver/core/xui.json" 2>/dev/null || true
fi

# Phase 6: Final Verification Summary
printf_br
printf_divider
printf_center "✨ Automated X3D Toggle Deployment Complete ✨"
printf_divider
[ -x /usr/bin/x3d-toggle ] && printf_step "2,✔️ CLI & Wrapper:    /usr/bin/x3d-toggle, /usr/bin/x3d-toggle-run, /usr/bin/x3d (Access CLI via x3d-toggle status and/or add x3d-run as env arg)"
[ -x /usr/bin/x3d-toggle-runtime ] && printf_step "2,✔️ Runtime & eBPF:   /usr/bin/x3d-toggle-runtime (embedded skeleton)"
if [ -x /usr/bin/x3d-toggle-qt6 ]; then
    printf_step "2,✔️ Qt6 UX:           /usr/bin/x3d-toggle-qt6 (default UX: $X3D_DEFAULT_UX; launch via 'x3d-toggle ux')"
fi
if [ -x /usr/bin/x3d-toggle-gtk4 ]; then
    printf_step "2,✔️ GTK4 UX:          /usr/bin/x3d-toggle-gtk4 (launch via 'x3d-toggle ux')"
fi
if [ -x /usr/bin/x3d-toggle-kdialog ]; then
    printf_step "2,✔️ KDialog GUI:      /usr/bin/x3d-toggle-kdialog (default GUI: $X3D_DEFAULT_GUI; launch via 'x3d-toggle kdialog' or 'x3d-toggle gui')"
fi
if [ -x /usr/bin/x3d-toggle-zenity ]; then
    printf_step "2,✔️ Zenity GUI:       /usr/bin/x3d-toggle-zenity (launch via 'x3d-toggle zenity' or 'x3d-toggle gui')"
fi
if [ -x /usr/bin/x3d-toggle-web ]; then
    printf_step "2,✔️ HTTPS Web UI:     /usr/bin/x3d-toggle-web (enable via 'sudo systemctl enable --now x3d-toggle-web.service')"
fi
if [ "$X3D_PLASMOID_BUILT" -eq 1 ] && [ -f /usr/share/plasma/plasmoids/org.x3dtoggle.plasmoid/metadata.json ]; then
    printf_step "2,✔️ Plasma 6 Applet:  org.x3dtoggle.plasmoid (/usr/share/plasma/plasmoids/org.x3dtoggle.plasmoid)"
fi
if systemctl is-active --quiet x3d-toggle.service 2>/dev/null; then
    printf_step "2,✔️ Systemd Service:  x3d-toggle.service (ACTIVE & ENABLED)"
else
    printf_step "2,⚠️  Systemd Service:  x3d-toggle.service (INACTIVE)"
fi
printf_br
