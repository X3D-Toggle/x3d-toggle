#!/bin/sh
# Optional GTK4 GUI Compilation Script for X3D Toggle
# Called conditionally by setup.sh

_l_dir_lib="$(cd "$(dirname "$0")" && pwd)"
. "$_l_dir_lib/framework.sh"

if [ "$X3D_EXEC" != "1" ]; then
    journal_write -37
fi

: "${X3D_BUILD:=$X3D_TOGGLE/build}"
: "${X3D_BIN:=$X3D_TOGGLE/bin}"
mkdir -p "$X3D_BUILD/frontends/gtk4" "$X3D_BIN"

if [ -z "$X3D_XUI_LOADED" ]; then
    echo "    ❌ XUI framework (xui.sh) could not be initialized."
    echo "    Please ensure framework/xui.sh exists and is valid."
    exit 1
fi

if ! command -v pkg-config >/dev/null 2>&1 || ! pkg-config --exists gtk4 libadwaita-1 gio-unix-2.0; then
    printf_step "2,${XOUT} Error: GTK4 Development Libraries Missing" \
                "2,Please install 'gtk4' and 'libadwaita-1' development headers."
    exit 1
fi

if [ -n "${X3D_TOGGLE:-}" ] && [ -f "$X3D_TOGGLE/src/frontend/gtk4/core/gtk.c" ]; then
    cd "$X3D_TOGGLE" || exit 1
fi

printf_step "2,${HAMMER} Compiling and Installing GTK4 Frontend"

mkdir -p "$X3D_BIN" "$X3D_BUILD"
GTK_X11_PKG=""
if pkg-config --exists gtk4-x11; then
    GTK_X11_PKG="gtk4-x11"
fi

if ! glib-compile-resources --sourcedir=src/frontend/gtk4/resources \
    --generate-source --target="$X3D_BUILD/gtk-resources.c" \
    src/frontend/gtk4/resources/gtk.gresource.xml; then
    printf_step "2,${XOUT} Error: GResource Compilation Failed"
    exit 1
fi

_yc_verified="${YCRUNCHER_BUILD_VERIFIED:-}"
if [ -z "$_yc_verified" ]; then
    if [ "${WITH_DEV:-1}" = "1" ] && { command -v y-cruncher >/dev/null 2>&1 || [ -x /usr/bin/y-cruncher ] || [ -x /usr/local/bin/y-cruncher ] || [ -x /opt/y-cruncher/y-cruncher ] || [ -x /usr/lib/y-cruncher/y-cruncher ]; }; then
        _yc_verified=1
    else
        _yc_verified=0
    fi
fi

# shellcheck disable=SC2046,SC2086
if ! clang $(pkg-config --cflags gtk4 libadwaita-1 gio-unix-2.0 $GTK_X11_PKG) \
    -Wall -Wextra -Werror=implicit-function-declaration -O2 \
    -I"$X3D_BUILD" -Iinclude -Isrc/frontend/common -Isrc/frontend/common/cards -Iextras/stubs \
    -Isrc/frontend/gtk4/api -Isrc/frontend/gtk4 -Isrc/frontend/gtk4/pages -Isrc/frontend/gtk4/popups -Isrc/frontend/gtk4/sni -Isrc/frontend/zenity \
    -DPACKAGE_VERSION_STR="\"${PACKAGE_VERSION:-2.2.0}\"" \
    -DDIR_BIN="\"${DIR_BIN:-/etc/x3d-toggle.d}\"" \
    -DDEV_BUILD_ENABLED="${WITH_DEV:-1}" \
    -DYCRUNCHER_BUILD_VERIFIED="$_yc_verified" \
    -D_GNU_SOURCE -DGUI_BUILD -DLIBC_NO_BOOTSTRAP \
    src/frontend/gtk4/core/*.c src/frontend/gtk4/pages/*.c src/frontend/gtk4/popups/*.c src/frontend/gtk4/api/*.c src/frontend/gtk4/sni/*.c "$X3D_BUILD/gtk-resources.c" \
    src/frontend/common/model.c src/frontend/common/desktop_session.c src/frontend/common/sni_core.c src/frontend/common/cpu_telemetry.c src/frontend/common/gpu_telemetry.c src/frontend/common/telemetry_visual.c src/frontend/common/ycruncher.c src/frontend/common/ycruncher_facade.c src/frontend/common/buttons.c src/frontend/common/cards/*.c \
    src/ipc/worker.c src/ipc/transport.c "$X3D_BUILD/xui.c" \
    -o "$X3D_BIN/x3d-toggle-gtk4" \
    $(pkg-config --libs gtk4 libadwaita-1 gio-unix-2.0 $GTK_X11_PKG) -pthread -lm -ldl; then
    printf_step "2,${XOUT} Error: Compilation Failed"
    rm -f "$X3D_BUILD/gtk-resources.c"
    exit 1
fi

# shellcheck disable=SC2046
if ! clang $(pkg-config --cflags gtk4 libadwaita-1) \
    -std=c11 -O2 -Wall -Wextra -Werror -D_POSIX_C_SOURCE=200809L \
    -DX3D_ZENITY_NATIVE_GTK4 \
    -Isrc/frontend/zenity -x c \
    src/frontend/zenity/gtk_zenity.c src/frontend/zenity/x3d-toggle-zenity \
    -o "$X3D_BIN/x3d-toggle-zenity" \
    $(pkg-config --libs gtk4 libadwaita-1); then
    printf_step "2,${XOUT} Error: Zenity Helper Compilation Failed"
    exit 1
fi

if [ -n "${SUDO_USER:-}" ] && [ "$SUDO_USER" != "root" ]; then
    chown "$SUDO_USER:$(id -gn "$SUDO_USER")" "$X3D_BIN/x3d-toggle-gtk4" 2>/dev/null || true
    chown "$SUDO_USER:$(id -gn "$SUDO_USER")" "$X3D_BIN/x3d-toggle-zenity" 2>/dev/null || true
fi

if [ "${X3D_BUILD_ONLY:-0}" != "1" ] &&
   { [ "$(id -u)" -eq 0 ] || [ -n "${DESTDIR:-}" ]; }; then
    install -Dm755 "$X3D_BIN/x3d-toggle-gtk4" "${DESTDIR:-}${USR_BIN:-/usr/bin}/x3d-toggle-gtk4"
    install -Dm755 "$X3D_BIN/x3d-toggle-zenity" "${DESTDIR:-}${USR_BIN:-/usr/bin}/x3d-toggle-zenity"
    install -Dm644 packaging/x3d-toggle.desktop \
        "${DESTDIR:-}${USR_APPS:-/usr/share/applications}/x3d-toggle.desktop"
    install -Dm644 src/frontend/zenity/x3d-toggle-zenity.desktop \
        "${DESTDIR:-}${USR_APPS:-/usr/share/applications}/x3d-toggle-zenity.desktop"
elif [ "${X3D_BUILD_ONLY:-0}" != "1" ]; then
    printf_step "2,${WARN} Warning: Root privileges required for installation (built locally in bin/)."
    printf_step "2,Run with sudo to finalize installation."
fi

patch_desktop() {
    _file="$1"
    if [ -f "$_file" ]; then
        _tmp="$(mktemp "${_file}.tmp.XXXXXX")" || return 1
        while IFS= read -r line; do
            case "$line" in
                Exec=*) printf "Exec=x3d-toggle\n" ;;
                *)      printf "%s\n" "$line" ;;
            esac
        done < "$_file" > "$_tmp" || {
            rm -f "$_tmp"
            return 1
        }
        if ! chmod --reference="$_file" "$_tmp" 2>/dev/null; then
            chmod 644 "$_tmp" || {
                rm -f "$_tmp"
                return 1
            }
        fi
        mv "$_tmp" "$_file" || {
            rm -f "$_tmp"
            return 1
        }
    fi
}

if [ "${X3D_BUILD_ONLY:-0}" != "1" ] && [ -z "${DESTDIR:-}" ]; then
    DESKTOP_SYS="/usr/share/applications/x3d-toggle.desktop"
    if [ -f "$DESKTOP_SYS" ]; then
        if [ "$(id -u)" -eq 0 ]; then
            patch_desktop "$DESKTOP_SYS"
            printf_step "2,${ALRIGHT} System Desktop entry patched to launch frontend."
        fi
    fi

    if [ -n "$ACTUAL_USER" ]; then
        _u_home="$(getent passwd "$ACTUAL_USER" 2>/dev/null | cut -d: -f6)"
        [ -n "$_u_home" ] || _u_home="$(awk -F: -v u="$ACTUAL_USER" '$1 == u { print $6; exit }' /etc/passwd 2>/dev/null)"
        DESKTOP_USR="${_u_home:+$_u_home/Desktop/x3d-toggle.desktop}"
        if [ -n "$DESKTOP_USR" ] && [ -f "$DESKTOP_USR" ]; then
            patch_desktop "$DESKTOP_USR"
            printf_step "2,${ALRIGHT} User desktop entry patched to launch frontend."
        fi
    fi
fi

if [ "${X3D_BUILD_ONLY:-0}" = "1" ]; then
    printf_step "2,${ALRIGHT} GTK4 UX build completed; staging is owned by the install target."
elif [ "$(id -u)" -eq 0 ] || [ -n "${DESTDIR:-}" ]; then
    printf_step "2,${ALRIGHT} GTK4 UX and Zenity GUI installed successfully"
else
    printf_step "2,${ALRIGHT} GTK4 UX built locally (bin/x3d-toggle-gtk4)"
fi
exit 0

## end of GTK.SH