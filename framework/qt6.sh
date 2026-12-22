#!/bin/sh
## Optional Qt6/Plasma GUI build and install for X3D Toggle.

_l_dir_lib="$(cd "$(dirname "$0")" && pwd)"
. "$_l_dir_lib/framework.sh"

if [ "${X3D_EXEC:-0}" != "1" ]; then
    journal_write -37
fi

: "${X3D_BUILD:=$X3D_TOGGLE/build}"
: "${X3D_BIN:=$X3D_TOGGLE/bin}"

if ! command -v cmake >/dev/null 2>&1 ||
   ! pkg-config --exists Qt6Widgets >/dev/null 2>&1; then
    printf_step "2,${XOUT} Error: Qt6 development tools are missing."
    exit 1
fi

if [ -n "${X3D_TOGGLE:-}" ] && [ -f "$X3D_TOGGLE/src/frontend/qt6/CMakeLists.txt" ]; then
    cd "$X3D_TOGGLE" || exit 1
fi

printf_step "2,${HAMMER} Compiling Qt6 Frontend"

_yc_verified="${YCRUNCHER_BUILD_VERIFIED:-}"
if [ -z "$_yc_verified" ]; then
    if [ "${WITH_DEV:-1}" = "1" ] && { command -v y-cruncher >/dev/null 2>&1 || [ -x /usr/bin/y-cruncher ] || [ -x /usr/local/bin/y-cruncher ] || [ -x /opt/y-cruncher/y-cruncher ] || [ -x /usr/lib/y-cruncher/y-cruncher ]; }; then
        _yc_verified=1
    else
        _yc_verified=0
    fi
fi

if ! cmake -B "$X3D_BUILD/frontends/qt6" -S src/frontend/qt6 \
    -DCMAKE_BUILD_TYPE="${CMAKE_BUILD_TYPE:-Release}" \
    -DCMAKE_INSTALL_PREFIX="${USR:-/usr}" \
    -DX3D_BUILD_DIR="$X3D_BUILD" \
    -DX3D_DIR_BIN="${DIR_BIN:-/etc/x3d-toggle.d}" \
    -DWITH_DEV="${WITH_DEV:-1}" \
    -DYCRUNCHER_BUILD_VERIFIED="$_yc_verified" \
    -DBUILD_TESTING=OFF \
    -Wno-author; then
    printf_step "2,${XOUT} Error: Qt6 configuration failed."
    exit 1
fi

if ! cmake --build "$X3D_BUILD/frontends/qt6" --parallel; then
    printf_step "2,${XOUT} Error: Qt6 compilation failed."
    exit 1
fi

install -Dm755 "$X3D_BUILD/frontends/qt6/x3d-toggle-qt6" \
    "$X3D_BIN/x3d-toggle-qt6"

if [ "${X3D_BUILD_ONLY:-0}" != "1" ] &&
   { [ "$(id -u)" -eq 0 ] || [ -n "${DESTDIR:-}" ]; }; then
    if ! DESTDIR="${DESTDIR:-}" cmake --install "$X3D_BUILD/frontends/qt6"; then
        printf_step "2,${XOUT} Error: Qt6 staged installation failed."
        exit 1
    fi
    install -Dm644 packaging/x3d-toggle.desktop \
        "${DESTDIR:-}${USR_APPS:-/usr/share/applications}/x3d-toggle.desktop"
elif [ "${X3D_BUILD_ONLY:-0}" = "1" ]; then
    printf_step "2,${ALRIGHT} Qt6 build completed; staging is owned by the install target."
else
    printf_step "2,${WARN} Built locally in bin/; root is required for a live install."
fi

printf_step "2,${ALRIGHT} Qt6 frontend ready."
exit 0