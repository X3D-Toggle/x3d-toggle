#!/bin/sh
## Assets Package Manager for the X3D Toggle Project
## `assets.sh`
## Installation bridge for icon assets.

_l_dir_lib="$(cd "$(dirname "$0")" && pwd)"
. "$_l_dir_lib/framework.sh"

if [ "$X3D_EXEC" != "1" ]; then
    journal_write -37
fi

install_assets() {
    install -dm755 "$DESTDIR$USR_ASSETS"

    # Explicit names only: a glob would install whatever files are present, as root.
    for _l_asset in amd.svg hero.png logo.jpg logo.png logo.svg ryzen.jpeg ryzen.jpg ryzen.svg ryzenlogo.svg; do
        install -m644 "$X3D_TOGGLE/assets/$_l_asset" "$DESTDIR$USR_ASSETS/$_l_asset" || return 1
    done

    install -dm755 "$DESTDIR$USR_SHARE/icons/hicolor/256x256/apps"
    install -m644 "$X3D_TOGGLE/assets/hero.png" \
        "$DESTDIR$USR_SHARE/icons/hicolor/256x256/apps/x3d-toggle-hero.png" || return 1

}

case "$1" in
    --install-assets)
        install_assets ;;
    *)
        printf_step "Usage: assets.sh --install-assets"
        exit 1 ;;
esac

## end of assets.sh
