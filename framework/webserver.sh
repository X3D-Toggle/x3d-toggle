#!/bin/sh
## Build and stage the separate Go //go:embed HTTPS remote UI.

_l_dir_lib="$(cd "$(dirname "$0")" && pwd)"
. "$_l_dir_lib/framework.sh"

if [ "${X3D_EXEC:-0}" != "1" ]; then
    journal_write -37
fi

: "${X3D_BUILD:=$X3D_TOGGLE/build}"
: "${X3D_BIN:=$X3D_TOGGLE/bin}"

if ! command -v go >/dev/null 2>&1; then
    printf_step "2,${XOUT} Error: Go toolchain is missing."
    exit 1
fi
if ! command -v openssl >/dev/null 2>&1; then
    printf_step "2,${XOUT} Error: OpenSSL is required for HTTPS credentials."
    exit 1
fi

if [ -n "${X3D_TOGGLE:-}" ] && [ -f "$X3D_TOGGLE/src/frontend/webserver/go.mod" ]; then
    cd "$X3D_TOGGLE" || exit 1
fi

json_value() {
    printf '%s' "$1" | sed 's/\\/\\\\/g; s/"/\\"/g'
}

mkdir -p "$X3D_BUILD/frontends/webserver" src/frontend/webserver/core "$X3D_BIN"
cat > "$X3D_BUILD/frontends/webserver/xui.json" <<EOF
{
  "tokens": {
    "notice": "$(json_value "${NOTICE:-}")",
    "warning": "$(json_value "${WARN:-}")",
    "success": "$(json_value "${ALRIGHT:-}")",
    "error": "$(json_value "${XOUT:-}")",
    "gear": "$(json_value "${GEAR:-}")",
    "refresh": "$(json_value "${REFRESH:-}")",
    "cache": "$(json_value "${CACHED:-}")",
    "frequency": "$(json_value "${FREQU:-}")",
    "dual": "$(json_value "${CACHEBEAR:-}")",
    "pinned": "$(json_value "${PINNED:-}")"
  },
  "colors": {
    "reset": "$(json_value "${COLOR_RESET:-}")",
    "red": "$(json_value "${COLOR_RED:-}")",
    "green": "$(json_value "${COLOR_GREEN:-}")",
    "yellow": "$(json_value "${COLOR_YELLOW:-}")",
    "blue": "$(json_value "${COLOR_BLUE:-}")",
    "cyan": "$(json_value "${COLOR_CYAN:-}")",
    "purple": "$(json_value "${COLOR_PURPLE:-}")"
  }
}
EOF

install -m644 "$X3D_BUILD/frontends/webserver/xui.json" \
    src/frontend/webserver/core/xui.json

printf_step "2,${HAMMER} Compiling HTTPS remote UI"
if ! (cd src/frontend/webserver &&
    CGO_ENABLED=0 go build -trimpath -buildvcs=false -buildmode=pie \
        -ldflags='-s -w -bindnow' \
        -o "$X3D_BIN/x3d-toggle-web" ./cmd/x3d-toggle-web); then
    printf_step "2,${XOUT} Error: remote UI compilation failed."
    exit 1
fi

if [ "$(id -u)" -eq 0 ] && [ -z "${DESTDIR:-}" ]; then
    credential_dir="${DIR_BIN:-/etc/x3d-toggle.d}/web"
    install -d -m0750 "$credential_dir"
    if ! id -u x3d-toggle >/dev/null 2>&1 ||
       ! getent group x3d-toggle >/dev/null 2>&1; then
        printf_step "2,${XOUT} Error: The x3d-toggle service identity is missing."
        exit 1
    fi
    if ! chown root:x3d-toggle "$credential_dir" ||
       ! chmod 0750 "$credential_dir"; then
        printf_step "2,${XOUT} Error: HTTPS credential directory setup failed."
        exit 1
    fi
    if [ ! -f "$credential_dir/backend.crt" ] ||
       [ ! -f "$credential_dir/backend.key" ]; then
        if ! openssl req -x509 -newkey rsa:3072 -nodes -days 3650 \
            -subj "/CN=127.0.0.1" \
            -addext "subjectAltName=IP:127.0.0.1,DNS:localhost" \
            -keyout "$credential_dir/backend.key" \
            -out "$credential_dir/backend.crt" >/dev/null 2>&1; then
            printf_step "2,${XOUT} Error: Backend TLS generation failed."
            exit 1
        fi
        if ! chmod 0600 "$credential_dir/backend.key" ||
           ! chmod 0644 "$credential_dir/backend.crt"; then
            printf_step "2,${XOUT} Error: Backend TLS permissions failed."
            exit 1
        fi
    fi
    if [ ! -f "$credential_dir/server.crt" ] ||
       [ ! -f "$credential_dir/server.key" ]; then
        if ! openssl req -x509 -newkey rsa:3072 -nodes -days 3650 \
            -subj "/CN=127.0.0.1" \
            -addext "subjectAltName=IP:127.0.0.1,DNS:localhost" \
            -keyout "$credential_dir/server.key" \
            -out "$credential_dir/server.crt" >/dev/null 2>&1; then
            printf_step "2,${XOUT} Error: Remote UI TLS generation failed."
            exit 1
        fi
        if ! chmod 0600 "$credential_dir/server.key" ||
           ! chmod 0644 "$credential_dir/server.crt"; then
            printf_step "2,${XOUT} Error: Remote UI TLS permissions failed."
            exit 1
        fi
    fi
    if [ ! -f "$credential_dir/backend.token" ]; then
        if ! openssl rand -hex 32 > "$credential_dir/backend.token" ||
           ! chmod 0600 "$credential_dir/backend.token"; then
            printf_step "2,${XOUT} Error: Backend token generation failed."
            exit 1
        fi
    fi
    if [ ! -f "$credential_dir/token" ]; then
        if ! openssl rand -hex 32 > "$credential_dir/token" ||
           ! chmod 0600 "$credential_dir/token"; then
            printf_step "2,${XOUT} Error: Remote UI token generation failed."
            exit 1
        fi
    fi
    if ! chown x3d-toggle:x3d-toggle \
        "$credential_dir/backend.key" \
        "$credential_dir/backend.token"; then
        printf_step "2,${XOUT} Error: HTTPS backend credential ownership failed."
        exit 1
    fi
fi

if [ "${X3D_BUILD_ONLY:-0}" != "1" ] &&
   { [ "$(id -u)" -eq 0 ] || [ -n "${DESTDIR:-}" ]; }; then
    install -Dm755 "$X3D_BIN/x3d-toggle-web" \
        "${DESTDIR:-}${USR_BIN:-/usr/bin}/x3d-toggle-web"
    install -Dm644 packaging/x3d-toggle-web.service \
        "${DESTDIR:-}${SYS_SYSTEMD:-/usr/lib/systemd/system}/x3d-toggle-web.service"
elif [ "${X3D_BUILD_ONLY:-0}" = "1" ]; then
    printf_step "2,${ALRIGHT} HTTPS remote UI build completed; staging is owned by the install target."
else
    printf_step "2,${WARN} Built locally in bin/; root is required for a live install."
fi

printf_step "2,${ALRIGHT} HTTPS remote UI ready."
exit 0