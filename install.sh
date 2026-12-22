#!/bin/sh
## `install.sh`
## Standardized local installation wrapper.
## Handles safe compilation, FHS deployment, and triggers the setup wizard.
## Usage: sudo ./install.sh

set -e

if [ -f "./framework/framework.sh" ]; then
    . "./framework/framework.sh"
else
    echo "❌ Error: framework.sh not found. Ensure you are in the X3D Toggle project root."
    exit 1
fi

if [ "$(id -u)" -ne 0 ]; then
    printf_step "${PADLOCK} Installation requires elevated privileges."
    printf_step "    Please run: sudo ./install.sh"
    exit 1
fi

printf_br
printf_center "${ROCKET} X3D Toggle System Installer"
printf_divider

_l_user="${SUDO_USER:-$USER}"
if [ ! -x "bin/x3d-toggle" ] || [ ! -x "bin/x3d-toggle-runtime" ] || [ ! -x "bin/x3d-toggle-run" ]; then
    printf_step "${HAMMER} Compiled binaries not found. Initiating build phase..."
    if [ -n "$_l_user" ] && [ "$_l_user" != "root" ]; then
        sudo -u "$_l_user" make build WITH_DEV=0 || exit 1
    else
        make build WITH_DEV=0 || exit 1
    fi
    printf_step "2,${ALRIGHT} Build complete."
else
    printf_step "${ALRIGHT} Verified compiled binaries."
fi

printf_step "${STOPSIGN} Checking for active runtime service instances..."
for _svc in x3d-toggle-debug.service x3d-toggle-web.service x3d-toggle.service; do
    if systemctl is-active --quiet "$_svc" 2>/dev/null; then
        systemctl stop "$_svc" 2>/dev/null || true
        printf_step "2,${STOPSIGN} Halted active $_svc."
    fi
done

# killall compares only the first 15 characters, so full names match
killall -9 x3d-toggle-runtime x3d-toggle-run 2>/dev/null || true

printf_step "${PACKAGE} Deploying files to FHS standard directories..."
make install DESTDIR="" WITH_DEV=0
printf_step "2,${ALRIGHT} Files successfully placed in /usr/bin, /usr/lib, and /etc."

if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database -q /usr/share/applications 2>/dev/null || true
fi
# Refresh the Freedesktop hicolor icon cache (used by both KDE/Qt and GTK desktops)
if command -v gtk-update-icon-cache >/dev/null 2>&1 && [ -d /usr/share/icons/hicolor ]; then
    gtk-update-icon-cache -q -t -f /usr/share/icons/hicolor 2>/dev/null || true
fi

if [ -n "$_l_user" ] && [ "$_l_user" != "root" ] && id "$_l_user" >/dev/null 2>&1; then
    chown -R "$_l_user:$(id -gn "$_l_user")" bin build 2>/dev/null || true
fi

if [ -x "./setup.sh" ] && [ "${X3D_SETUP:-0}" != "1" ]; then
    printf_br
    printf_step_no_nl "${QUERY} Would you like to run the configuration wizard now? [Y/n] "
    read -r setup
    case "$setup" in
        [Nn]*)
            printf_step "2,${NOTICE} Skipping configuration. You can run 'sudo ./setup.sh' manually later."
            ;;
        *)
            printf_step "${GEAR} Starting the configuration wizard..."
            sleep 1
            ./setup.sh
            ;;
    esac
elif [ "${X3D_SETUP:-0}" != "1" ]; then
    printf_step "2,${WARN} setup.sh not found or not executable. Skipping configuration."
fi

## end of `INSTALL.SH`
