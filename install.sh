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

if [ ! -x "bin/x3d-toggle" ] || [ ! -x "bin/x3d-toggle-runtime" ]; then
    printf_step "${HAMMER} Compiled binaries not found. Initiating build phase..."
    
    _l_user="${SUDO_USER:-$USER}"
    if [ -n "$_l_user" ] && [ "$_l_user" != "root" ]; then
        sudo -u "$_l_user" make build || exit 1
    else
        make build || exit 1
    fi
    printf_step "2,${ALRIGHT} Build complete."
else
    printf_step "${ALRIGHT} Verified compiled binaries."
fi

printf_step "${STOPSIGN} Checking for active runtime service instances..."
if systemctl is-active --quiet x3d-toggle.service 2>/dev/null; then
    systemctl stop x3d-toggle.service 2>/dev/null || true
    printf_step "2,${STOPSIGN} Existing service halted."
fi

# killall compares only the first 15 characters, so full names match
killall -9 x3d-toggle-runtime x3d-toggle-run 2>/dev/null || true

printf_step "${PACKAGE} Deploying files to FHS standard directories..."
make install DESTDIR=""
if [ -x "./framework/ycruncher.sh" ]; then
    DIR_ETC="${DIR_ETC:-/etc/x3d-toggle.d}" sh ./framework/ycruncher.sh --probe-install || true
fi
printf_step "2,${ALRIGHT} Files successfully placed in /usr/bin, /usr/lib, and /etc."

if [ -t 0 ] && [ "${X3D_SETUP:-0}" != "1" ] && [ -f "./framework/kdialog.sh" ]; then
    if command -v cmake >/dev/null 2>&1 &&
       command -v pkg-config >/dev/null 2>&1 &&
       pkg-config --exists Qt6Core Qt6Widgets Qt6DBus >/dev/null 2>&1; then
        printf_br
        if confirm "Install optional KDialog, SNI & Plasma widgets?"; then
            if X3D_EXEC=1 SUDO_USER="${SUDO_USER:-$USER}" sh ./framework/kdialog.sh; then
                export X3D_KDIALOG_BUILT=1
            else
                printf_step "2,${WARN} KDialog/SNI installation skipped."
            fi
        else
            printf_step "2,${NOTICE} Skipping KDialog/SNI installation."
        fi
    else
        printf_step "2,${NOTICE} Qt6 framework not detected — skipping KDialog, SNI, and Plasma widgets."
    fi
    export X3D_KDIALOG_PROMPTED=1
fi

if [ -x "./setup.sh" ] && [ "$X3D_SETUP" != "1" ]; then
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
else
    printf_step "2,${WARN} setup.sh not found or not executable. Skipping configuration."
fi

## end of `INSTALL.SH`