#!/bin/bash
# Called by makensis, in the container of sign_windows.sh: signs one file in place, or our own programs in the install tree.
# Parts by others keep the signature their makers gave them, or none.
set -euo pipefail
one() {
  local out; out=$(mktemp -u "$1.XXXX")
  for server in http://timestamp.digicert.com http://timestamp.sectigo.com ""; do
    [ -n "$server" ] || { echo "no timestamp server answers" >&2; exit 1; }
    rm -f "$out"
    osslsigncode sign -h sha256 -certs "$CERTIFICATE" -key /key/key.pem -readpass /key/pass -n OpenPrintHQ \
      -i https://github.com/norjms/openprinthq-slicer -ts "$server" -in "$1" -out "$out" > /tmp/sign.log 2>&1 && break
    cat /tmp/sign.log >&2
  done
  cat "$out" > "$1"; rm -f "$out"
  echo "signed $(basename "$1")"
}
if [ -d "$1" ]; then
  for file in openprinthq.exe OrcaSlicer.dll updater/OrcaSlicerUpdater.exe; do
    [ -f "$1/$file" ] || { echo "the install tree has no $file" >&2; exit 1; }
    one "$1/$file"
  done
else
  one "$1"
fi
