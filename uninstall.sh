#!/bin/sh
## `uninstall.sh`
## Atomically removes the X3D Toggle suite, gracefully stops runtime services, and explicitly
## releases the AMD PMF hardware locks to restore native CPPC heuristics.
## Intended for developer teardown and deep-cleaning.
## Usage: sudo ./uninstall.sh

set -e

_l_dir_root="$(cd "$(dirname "$0")" && pwd)"

if [ -f "$_l_dir_root/framework/framework.sh" ]; then
    . "$_l_dir_root/framework/framework.sh"
else
    echo "❌ Error: framework.sh not found. Cannot load UI formatting."
    exit 1
fi

if [ "$(id -u)" -ne 0 ]; then
    printf_step "${PADLOCK} Requesting elevated privileges for deep uninstallation..."
    sudo -v || exit 1
    exec sudo sh "$0" "$@"
fi

printf_br
printf_center "${ROCKET} Welcome to the x3D Toggle Deep Uninstaller"
printf_divider

printf_step "${STOPSIGN} Stopping and disabling X3D Toggle services..."
for _svc in x3d-toggle-debug.service x3d-toggle-web.service x3d-toggle.service; do
    if systemctl is-active --quiet "$_svc" 2>/dev/null ||
       systemctl is-enabled --quiet "$_svc" 2>/dev/null; then
        systemctl disable --now "$_svc" 2>/dev/null || true
        systemctl stop "$_svc" 2>/dev/null || true
        systemctl reset-failed "$_svc" 2>/dev/null || true
        printf_step "2,${STOPSIGN} Stopped and disabled $_svc."
    fi
done

# killall compares only the first 15 characters, so full names match
killall -9 x3d-toggle-runtime x3d-toggle-run x3d-toggle-gtk4 \
    x3d-toggle-qt6 x3d-toggle-gui x3d-toggle-zenity x3d-toggle-kdialog \
    x3d-sni x3d-toggle-web 2>/dev/null || true

printf_step "${UNLOCK} Releasing hardware lock (Restoring CPPC defaults)..."
RESET_TOOL="/usr/lib/x3d-toggle/extras/toolsets/reset.sh"
[ ! -f "$RESET_TOOL" ] && RESET_TOOL="$_l_dir_root/extras/toolsets/reset.sh"
if [ -f "$RESET_TOOL" ]; then
    X3D_EXEC=1 sh "$RESET_TOOL" || true
    printf_step "2,${GEAR} Hardware returned to native CPPC control."
else
    printf_step "2,${WARN} Reset tool not found at $RESET_TOOL."
    printf_step "2,${WARN} Hardware may remain in current state until reboot."
fi

rm -f "/usr/lib/tmpfiles.d/x3d-toggle.conf"
rm -f "/etc/udev/rules.d/99-x3d-irq.rules"
rm -f "/etc/sysctl.d/99-x3d-networking.conf"
rm -rf "/run/x3d-toggle"

# --- STANDARD PACKAGE UNINSTALLATION ---

printf_step "${PACKAGE} Checking installation method..."
if command -v pacman >/dev/null 2>&1; then
    INSTALLED_PKGS="$(pacman -Qq \
        x3d-toggle-plasmoid x3d-toggle-gtk4 x3d-toggle-qt6 \
        x3d-toggle-web x3d-toggle-dev x3d-toggle \
        x3d-toggle-gui x3d-toggle-gtk x3d-toggle-common \
        2>/dev/null || true)"
    if [ -n "$INSTALLED_PKGS" ]; then
        printf_step "2,${WARN} Found pacman package(s): $INSTALLED_PKGS. Removing..."
        # shellcheck disable=SC2086
        pacman -Rns --noconfirm $INSTALLED_PKGS
        printf_step "2,${TRASHCAN} Package(s) removed."
    fi
fi

# Always sweep residual/untracked files (e.g., from dev `sudo make install` or `deploy.sh`)
# Note: /etc/x3d-toggle.d and /var/log/x3d-toggle are intentionally preserved until prompted below.
printf_step "${WIPE} Sweeping residual binaries, policies, plasmoids, icons, and fonts..."

_usr_bin="${USR_BIN:-/usr/bin}"
_usr_share="${USR_SHARE:-/usr/share}"
_usr_libs="${USR_LIBS:-/usr/lib/x3d-toggle}"
_usr_apps="${USR_APPS:-$_usr_share/applications}"
_usr_pixmaps="${USR_PIXMAPS:-$_usr_share/pixmaps}"
_usr_assets="${USR_ASSETS:-$_usr_share/x3d-toggle}"
_usr_fonts="${USR_FONTS:-$_usr_share/fonts/x3d-toggle}"
_usr_man="${USR_MAN:-$_usr_share/man/man1}"
_sys_systemd="${SYS_SYSTEMD:-/usr/lib/systemd/system}"
_sys_udev="${SYS_UDEV:-/usr/lib/udev/rules.d}"
_sys_polkit="${SYS_POLKIT:-$_usr_share/polkit-1/rules.d}"
_sys_polkit_actions="${SYS_POLKIT_ACTIONS:-$_usr_share/polkit-1/actions}"
_sys_sysusers="${SYS_SYSUSERS:-/usr/lib/sysusers.d}"
_sys_tmpfiles="${SYS_TMPFILES:-/usr/lib/tmpfiles.d}"

for _bin in x3d-toggle x3d-toggle-runtime x3d-toggle-run x3d x3d-run \
            x3d-toggle-gtk4 x3d-toggle-qt6 x3d-toggle-gui x3d-gui x3d-gtk \
            x3d-toggle-kdialog x3d-toggle-zenity x3d-sni x3d-toggle-web; do
    rm -f "$_usr_bin/$_bin"
done

rm -f "$_usr_apps/x3d-toggle.desktop" \
      "$_usr_apps/x3d-toggle-kdialog.desktop" \
      "$_usr_apps/x3d-toggle-zenity.desktop"
rm -f "$_usr_pixmaps/logo.png" "$_usr_pixmaps/logo.jpg"
rm -f "$_usr_share/icons/hicolor/256x256/apps/x3d-toggle-hero.png" \
      "$_usr_share/icons/hicolor/scalable/apps/logo.svg" \
      "$_usr_share/icons/hicolor/scalable/status/x3d-toggle-symbolic.svg" \
      "$_usr_share/icons/hicolor/scalable/status/x3d-toggle-cache-symbolic.svg" \
      "$_usr_share/icons/hicolor/scalable/status/x3d-toggle-freq-symbolic.svg" \
      "$_usr_share/icons/hicolor/scalable/status/x3d-toggle-attention-symbolic.svg"
rm -f "$_usr_man/x3d-toggle.1"
rm -rf "$_usr_share/doc/x3d-toggle"
rm -rf "$_usr_libs" "$_usr_assets" "$_usr_fonts"
rm -rf "$_usr_share/plasma/plasmoids/org.x3dtoggle.plasmoid" \
       "$_usr_share/plasma/plasmoids/org.x3d_toggle.plasmoid" \
       "/usr/lib/qt6/qml/org/x3dtoggle" \
       "/usr/lib64/qt6/qml/org/x3dtoggle"

rm -f "$_sys_polkit/50-x3d-toggle-service.rules" \
      "$_sys_polkit/50-x3d-toggle-dev.rules" \
      "$_sys_polkit/x3d-toggle.rules" \
      "/usr/lib/polkit-1/rules.d/50-x3d-toggle-service.rules" \
      "/usr/lib/polkit-1/rules.d/50-x3d-toggle-dev.rules" \
      "/usr/lib/polkit-1/rules.d/x3d-toggle.rules"
rm -f "$_sys_polkit_actions/org.x3d_toggle.commands.policy" \
      "$_sys_polkit_actions/org.x3d_toggle.debug.policy"
rm -f "$_sys_systemd/x3d-toggle.service" \
      "$_sys_systemd/x3d-toggle-debug.service" \
      "$_sys_systemd/x3d-toggle-web.service"
rm -f "$_sys_udev/99-x3d-toggle-sysfs.rules" \
      "$_sys_udev/99-x3d-toggle.rules" \
      "/lib/udev/rules.d/99-x3d-toggle-sysfs.rules"
rm -f "$_sys_sysusers/x3d-toggle-sysusers.conf" \
      "$_sys_tmpfiles/x3d-toggle-tmpfiles.conf" \
      "/etc/security/limits.d/99-x3d-toggle.conf"

# Clean local user desktop shortcuts, autostart entries, and legacy local installs
_actual_user="${SUDO_USER:-}"
if [ -n "$_actual_user" ] && [ "$_actual_user" != "root" ]; then
    _u_home="$(getent passwd "$_actual_user" 2>/dev/null | cut -d: -f6 || true)"
    if [ -n "$_u_home" ] && [ -d "$_u_home" ]; then
        rm -f "$_u_home/Desktop/x3d-toggle.desktop" \
              "$_u_home/Desktop/x3d-toggle-kdialog.desktop" \
              "$_u_home/.config/autostart/x3d-toggle-sni.desktop" \
              "$_u_home/.config/autostart/x3d-toggle-pinned.desktop" \
              "$_u_home/.local/share/applications/x3d-toggle.desktop" \
              "$_u_home/.local/share/applications/x3d-toggle-zenity.desktop" \
              "$_u_home/.local/share/applications/x3d-toggle-kdialog.desktop" \
              "$_u_home/.local/share/pixmaps/logo.jpg"
        for _ub in x3d-toggle-gtk4 x3d-toggle-qt6 x3d-toggle-gui x3d-toggle-zenity \
                   x3d-sni x3d-toggle-web x3d-gui x3d-gtk x3d-toggle-kdialog; do
            rm -f "$_u_home/.local/bin/$_ub"
        done
        rm -rf "$_u_home/.local/share/plasma/plasmoids/org.x3d_toggle.plasmoid" \
               "$_u_home/.local/share/plasma/plasmoids/org.x3dtoggle.plasmoid"
    fi
fi

# --- POST-UNINSTALL CLEANUP ---

printf_step "${WIPE} Performing Atomic Cleanup (wiping local build artifacts)..."
rm -rf "${_l_dir_root:?}/bin"/* 2>/dev/null || true
rm -rf "${_l_dir_root:?}/build"/* 2>/dev/null || true

if [ -f "$_l_dir_root/Makefile" ]; then
    make -C "$_l_dir_root" -s clean || true
fi

if getent passwd x3d-toggle >/dev/null 2>&1; then
    printf_step "${WIPE} Removing x3d-toggle service user..."
    userdel -f x3d-toggle 2>/dev/null || true
fi

if getent group x3d-toggle >/dev/null 2>&1; then
    printf_step "${WIPE} Removing x3d-toggle system group..."
    groupdel x3d-toggle 2>/dev/null || true
fi

printf_step "${TRASHCAN} All binaries and artifacts removed..."
printf_step "${RELOAD} Reloading system services (systemd, udev, icon/desktop caches, fontconfig)..."
udevadm control --reload-rules 2>/dev/null || true
udevadm trigger 2>/dev/null || true
systemctl daemon-reload 2>/dev/null || true
command -v fc-cache >/dev/null 2>&1 && fc-cache -f 2>/dev/null || true
command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database -q /usr/share/applications 2>/dev/null || true
if command -v gtk-update-icon-cache >/dev/null 2>&1 && [ -d /usr/share/icons/hicolor ]; then
    gtk-update-icon-cache -q -t -f /usr/share/icons/hicolor 2>/dev/null || true
fi
if [ -n "${_actual_user:-}" ] && [ "$_actual_user" != "root" ] && command -v kbuildsycoca6 >/dev/null 2>&1; then
    sudo -u "$_actual_user" kbuildsycoca6 --noincremental >/dev/null 2>&1 || true
fi

if [ -t 0 ]; then
    printf_step_no_nl "${QUERY} Do you want to wipe the system configuration directory (${DIR_ETC:-/etc/x3d-toggle.d})? [y/N] "
    read -r WIPE_CONFIG
else
    WIPE_CONFIG="y"
fi

printf_br
case "$WIPE_CONFIG" in
    [Yy]*)
        if [ -d "${DIR_ETC:-/etc/x3d-toggle.d}" ]; then
            rm -rf "${DIR_ETC:-/etc/x3d-toggle.d}"
            printf_step "2,${TRASHCAN} Configuration directory removed: ${DIR_ETC:-/etc/x3d-toggle.d}"
        else
            printf_step "2,${WARN} Configuration directory not found, wrapping up."
        fi
        if [ -n "${_u_home:-}" ] && [ -d "$_u_home/.config/x3d-toggle" ]; then
            rm -rf "$_u_home/.config/x3d-toggle"
            printf_step "2,${TRASHCAN} User configuration removed: $_u_home/.config/x3d-toggle"
        fi ;;
    *)
        printf_step "2,${NOTICE} Configuration directory preserved: ${DIR_ETC:-/etc/x3d-toggle.d}" ;;
esac

if [ -t 0 ]; then
    printf_br
    printf_step_no_nl "${QUERY} Do you want to wipe diagnostic logs, audits, and runtime state? [y/N] "
    read -r WIPE_LOGS
else
    WIPE_LOGS="n"
fi

case "$WIPE_LOGS" in
    [Yy]*)
        printf_step "${WIPE} Wiping journal logs, audits, and runtime state..."
        rm -rf "$_l_dir_root/extras/dev/logging/logs"/* 2>/dev/null || true
        rm -rf "$_l_dir_root/extras/dev/logging/audits"/* 2>/dev/null || true
        rm -rf "$_l_dir_root/extras/dev/logging/coredumps"/* 2>/dev/null || true
        rm -rf "${VAR_LOG:-/var/log/x3d-toggle}"
        rm -rf "${VAR_LIB:-/var/lib/x3d-toggle}"
        if [ -n "${_u_home:-}" ]; then
            rm -rf "$_u_home/.local/state/x3d-toggle" \
                   "$_u_home/.cache/x3d-toggle" \
                   "$_u_home/.local/share/x3d-toggle"
        fi

        # Global coredump cleanup
        # systemd-coredump uses the kernel's 15-character process name in file names
        [ -d "/var/lib/systemd/coredump" ] && rm -f /var/lib/systemd/coredump/core.x3d-toggle-runt.*.zst 2>/dev/null || true

        printf_step "2,${TRASHCAN} Logs, audits, and state removed." ;;
    *)
        printf_step "2,${NOTICE} Logs and audits preserved." ;;
esac

printf_divider
printf_center "${SPARKLE} Cleanup Complete. ${SPARKLE}" \
              "$(hostname) restored."
printf_signature

# end of UNINSTALL.SH
