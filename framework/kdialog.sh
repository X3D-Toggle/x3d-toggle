#!/bin/sh
## Build and stage the native Qt KDialog, SNI, and Plasma helpers.

_l_dir_lib="$(cd "$(dirname "$0")" && pwd)"
. "$_l_dir_lib/framework.sh"

if [ "${X3D_EXEC:-0}" != "1" ]; then
    journal_write -37
fi

: "${X3D_BUILD:=$X3D_TOGGLE/build}"
: "${X3D_BIN:=$X3D_TOGGLE/bin}"

if ! command -v cmake >/dev/null 2>&1 ||
   ! command -v pkg-config >/dev/null 2>&1 ||
   ! pkg-config --exists Qt6Core Qt6Widgets >/dev/null 2>&1; then
    printf_step "2,${XOUT} Error: Qt6 framework (Qt6Core/Qt6Widgets) and cmake are required."
    exit 1
fi

if ! command -v kdialog >/dev/null 2>&1; then
    printf_step "2,${WARN} KDialog runtime is missing; binaries will still be built."
fi

if [ -n "${X3D_TOGGLE:-}" ] &&
   [ -f "$X3D_TOGGLE/src/frontend/kdialog/CMakeLists.txt" ]; then
    cd "$X3D_TOGGLE" || exit 1
fi

printf_step "2,${HAMMER} Compiling KDialog and SNI helpers"
if ! cmake -B "$X3D_BUILD/frontends/kdialog" -S src/frontend/kdialog \
    -DCMAKE_BUILD_TYPE="${CMAKE_BUILD_TYPE:-Release}" \
    -DCMAKE_INSTALL_PREFIX="${USR:-/usr}" \
    -DX3D_BUILD_DIR="$X3D_BUILD" \
    -DBUILD_TESTING=OFF \
    -Wno-author; then
    printf_step "2,${XOUT} Error: Plasma helper configuration failed."
    exit 1
fi

if ! cmake --build "$X3D_BUILD/frontends/kdialog" --parallel; then
    printf_step "2,${XOUT} Error: Plasma helper compilation failed."
    exit 1
fi

install -Dm755 "$X3D_BUILD/frontends/kdialog/x3d-toggle-kdialog" \
    "$X3D_BIN/x3d-toggle-kdialog"
install -Dm755 "$X3D_BUILD/frontends/kdialog/x3d-sni" "$X3D_BIN/x3d-sni"

if [ "${X3D_BUILD_ONLY:-0}" != "1" ] &&
   { [ "$(id -u)" -eq 0 ] || [ -n "${DESTDIR:-}" ]; }; then
    if ! DESTDIR="${DESTDIR:-}" cmake --install "$X3D_BUILD/frontends/kdialog"; then
        printf_step "2,${XOUT} Error: Plasma helper staged installation failed."
        exit 1
    fi
    install -Dm644 src/frontend/kdialog/x3d-toggle-kdialog.desktop \
        "${DESTDIR:-}${USR_APPS:-/usr/share/applications}/x3d-toggle-kdialog.desktop"
elif [ "${X3D_BUILD_ONLY:-0}" = "1" ]; then
    printf_step "2,${ALRIGHT} KDialog/SNI build completed; staging is owned by the install target."
else
    printf_step "2,${WARN} Built locally in bin/; root is required for a live install."
fi

printf_step "2,${ALRIGHT} KDialog and SNI helpers ready."
exit 0
