#!/bin/sh
## Build and optionally install the native KDE Plasma 6 Plasmoid & QML IPC plugin.

_l_dir_lib="$(cd "$(dirname "$0")" && pwd)"
. "$_l_dir_lib/framework.sh"

if [ "${X3D_EXEC:-0}" != "1" ]; then
    journal_write -37
fi

: "${X3D_BUILD:=$X3D_TOGGLE/build}"
: "${X3D_BIN:=$X3D_TOGGLE/bin}"

if ! command -v cmake >/dev/null 2>&1 ||
   ! command -v pkg-config >/dev/null 2>&1 ||
   ! pkg-config --exists Qt6Core Qt6Qml >/dev/null 2>&1; then
    printf_step "2,${XOUT} Error: Qt6Qml (Qt6Core/Qt6Qml) and cmake are required to build the Plasma 6 Plasmoid."
    exit 1
fi

if [ -n "${X3D_TOGGLE:-}" ] &&
   [ -f "$X3D_TOGGLE/src/frontend/plasmoid/CMakeLists.txt" ]; then
    cd "$X3D_TOGGLE" || exit 1
fi

printf_step "2,${HAMMER} Compiling native KDE Plasma 6 Plasmoid & IPC plugin"
if ! cmake -B "$X3D_BUILD/frontends/plasmoid" -S src/frontend/plasmoid \
    -DCMAKE_BUILD_TYPE="${CMAKE_BUILD_TYPE:-Release}" \
    -DCMAKE_INSTALL_PREFIX="${USR:-/usr}" \
    -DX3D_BUILD_DIR="$X3D_BUILD" \
    -DBUILD_TESTING=OFF \
    -Wno-author; then
    printf_step "2,${XOUT} Error: Plasma 6 Plasmoid configuration failed."
    exit 1
fi

if ! cmake --build "$X3D_BUILD/frontends/plasmoid" --parallel; then
    printf_step "2,${XOUT} Error: Plasma 6 Plasmoid compilation failed."
    exit 1
fi

if [ "${X3D_BUILD_ONLY:-0}" != "1" ] &&
   { [ "$(id -u)" -eq 0 ] || [ -n "${DESTDIR:-}" ]; }; then
    if ! DESTDIR="${DESTDIR:-}" cmake --install "$X3D_BUILD/frontends/plasmoid"; then
        printf_step "2,${XOUT} Error: Plasma 6 Plasmoid installation failed."
        exit 1
    fi
elif [ "${X3D_BUILD_ONLY:-0}" = "1" ]; then
    printf_step "2,${ALRIGHT} Plasma 6 Plasmoid build completed; staging is owned by install-plasmoid."
else
    printf_step "2,${WARN} Built locally in build/frontends/plasmoid/; root is required for a live install."
fi

printf_step "2,${ALRIGHT} Native KDE Plasma 6 Plasmoid ready."
exit 0
