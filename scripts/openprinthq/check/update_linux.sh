#!/bin/bash
# update_linux.sh APPIMAGE SHELF HOME IMAGE STEP...   practices updates with the real app in a container without a network
# APPIMAGE is the version it starts from. SHELF holds a folder for each version that can come out, as release.py left it.
# HOME is a settings folder's home with the automation server on and "Update by itself" on, for Nightly; a copy is used.
# IMAGE has a display, OpenBox, fuse and Python. The steps are in update_app.py; "reload" alone runs reload.py instead, on
# the projects in FILES, and "settings" settings_app.py, on a SHELF from `settings.py shelf`.
set -e
APP=$(realpath "$1"); SHELF=$(realpath "$2"); HOME_FROM=$(realpath "$3"); IMAGE=$4; shift 4
HERE=$(dirname "$(realpath "$0")"); R=$(mktemp -d "${TMPDIR:-/tmp}/ophq-practice.XXXXXX"); chmod 755 "$R"
mkdir -p "$R"/{tls,releases,app,files,xt}; cp "$HERE"/*.py "$R/xt/"; cp "$APP" "$R/app/OpenPrintHQ.AppImage"; chmod +x "$R/app/OpenPrintHQ.AppImage"; cp -r "$HOME_FROM" "$R/home"
cd "$R/tls"
openssl req -x509 -newkey rsa:2048 -nodes -days 3 -subj "/CN=practice CA" -keyout ca.key -out ca.pem 2>/dev/null
openssl req -newkey rsa:2048 -nodes -subj "/CN=github.com" -keyout srv.key -out srv.csr 2>/dev/null
printf 'subjectAltName=DNS:github.com,DNS:api.github.com' > ext
openssl x509 -req -in srv.csr -CA ca.pem -CAkey ca.key -CAcreateserial -days 3 -extfile ext -out srv.pem 2>/dev/null
N=${NAME:-ophq-practice}; docker rm -f $N >/dev/null 2>&1 || true
docker run -d --name $N --label ophq.slicer --network none --add-host api.github.com:127.0.0.1 --add-host github.com:127.0.0.1 --device /dev/fuse --cap-add SYS_ADMIN \
  --security-opt apparmor=unconfined --security-opt seccomp=unconfined -v "$R:/r" -v "$SHELF:/r/shelf:ro" -v "$R/xt:/xt" -v "${FILES:-$R/files}:/xt/files:ro" "$IMAGE" bash -c '
    cp /r/tls/ca.pem /usr/local/share/ca-certificates/practice.crt; update-ca-certificates >/dev/null 2>&1
    python3 /xt/practice_github.py /r/releases 443 /r/tls/srv.pem /r/tls/srv.key > /r/github.log 2>&1 &
    export DISPLAY=:7 HOME=/r/home LIBGL_ALWAYS_SOFTWARE=1 GDK_BACKEND=x11 WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1 WEBKIT_DISABLE_COMPOSITING_MODE=1
    Xvfb :7 -screen 0 1600x1000x24 +extension GLX >/dev/null 2>&1 & sleep 1; openbox >/dev/null 2>&1 & sleep 1
    dbus-run-session bash -c "/r/app/OpenPrintHQ.AppImage > /r/app.log 2>&1 & sleep infinity"' >/dev/null
rc=0; docker exec -e DISPLAY=:7 -e HOME=/r/home -e LIBGL_ALWAYS_SOFTWARE=1 -e GDK_BACKEND=x11 -e WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1 -e WEBKIT_DISABLE_COMPOSITING_MODE=1 \
  -e APP=/r/app/OpenPrintHQ.AppImage -e APP_HOME=/r/home -e APP_FILES=/r/files/open $N bash -c 'mkdir -p /r/files/open; if [ "$1" = reload ]; then shift; exec python3 /xt/reload.py "$@"; fi; if [ "$1" = settings ]; then shift; exec python3 /xt/settings_app.py "$@"; fi; exec python3 /xt/update_app.py "$@"' _ "$@" || rc=$?
if [ -n "$KEEP" ]; then echo "left running: $N, $R"; else docker rm -f $N >/dev/null; [ $rc = 0 ] && find "$R" -delete || echo "logs: $R"; fi
exit $rc
