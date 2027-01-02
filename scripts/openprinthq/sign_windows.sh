#!/bin/bash
# sign_windows.sh PROGRAMS.zip KEY OUT    packs the signed Windows installer of a Beta or a Release (CODE_SIGNING.md)
#
# PROGRAMS.zip is what the installer installs (build/installer-stage), built and tested on the Windows build machine from the commit this
# folder is at (docs/openprinthq/BUILD.md, step 6). When it comes from the workflow "Windows installer", from its run's artifact
# windows-programs, check first that GitHub made it:
#     gh attestation verify PROGRAMS.zip --repo norjms/openprinthq-slicer --source-digest COMMIT
# KEY is the certificate's private key, encrypted, with its passphrase beside it in the file that ends in .pass. Both stay on
# this computer: the container that signs reads them from memory, and talks to nobody but a timestamp server.
# OUT is the folder that gets the installer. Needs docker.
set -euo pipefail
zip=$(realpath "$1"); key=$(realpath "$2"); out=$(realpath "$3")
here=$(cd "$(dirname "$0")" && pwd); root=$(cd "$here/../.." && pwd); image=ophq-sign-windows:local
version=$(sed -n 's/^set(OPHQ_VERSION "\(.*\)")/\1/p' "$root/version.inc")
[[ "$version" =~ ^[0-9]+\.[0-9]+\.0$ ]] || { echo "$version is a Nightly, which the certificate does not sign" >&2; exit 1; }
name=OpenPrintHQ_Windows_Installer_V${version}_x64.exe
secret=$(mktemp -d /dev/shm/ophq-sign.XXXXXX); chmod 700 "$secret"; trap 'rm -rf "$secret"' EXIT
install -m 600 "$key" "$secret/key.pem"; install -m 600 "${key%.key}.pass" "$secret/pass"
[ "$(openssl pkey -in "$secret/key.pem" -passin "file:$secret/pass" -pubout)" = "$(openssl x509 -in "$root/certificate/openprinthq.crt" -noout -pubkey)" ] \
  || { echo "that key is not the one of certificate/openprinthq.crt" >&2; exit 1; }
docker build -q -t "$image" "$here/sign_windows" > /dev/null
docker run --rm -v "$secret:/key:ro" -v "$root:/src:ro" -v "$zip:/programs.zip:ro" -v "$out:/out" -e NAME="$name" -e VERSION="$version" \
  -e CERTIFICATE=/src/certificate/openprinthq.crt "$image" bash -c '
  set -euo pipefail
  mkdir /stage; cd /stage; unzip -q /programs.zip; [ -f openprinthq.exe ] || { echo "that is not the install tree" >&2; exit 1; }
  tr -d "\0" < openprinthq.exe | grep -aF "ProductVersion$VERSION" > /dev/null || { echo "these programs are not version $VERSION" >&2; exit 1; }
  makensis -V2 -DSTAGE=/stage -DOUTFILE=/tmp/$NAME -DAPP_VERSION=$VERSION "-DORCA_SIGN_CMD=bash /src/scripts/openprinthq/sign_windows/sign.sh" /src/packaging/windows/orca-slicer.nsi
  # What came out, as a stranger would look at it.
  mkdir /look; cd /look; 7z x -y /tmp/$NAME > /dev/null
  for file in /tmp/$NAME openprinthq.exe OrcaSlicer.dll updater/OrcaSlicerUpdater.exe; do
    osslsigncode verify -CAfile "$CERTIFICATE" -TSA-CAfile /etc/ssl/certs/ca-certificates.crt -in "$file" > /tmp/verify.log 2>&1 \
      || { cat /tmp/verify.log >&2; echo "$file is not signed as it should be" >&2; exit 1; }
    echo "$(basename "$file"): signed, $(grep -m1 -i "timestamp time\|countersignature timestamp" /tmp/verify.log || echo "no time")"
  done
  (cd /stage; find . -type f | sort) > /tmp/a; find . -type f ! -path "./\$*" ! -name .payload ! -name uninstall.exe | sort > /tmp/b
  diff /tmp/a /tmp/b || { echo "the installer does not hold what was built" >&2; exit 1; }
  cp /tmp/$NAME /out/'
(cd "$out" && sha256sum "$name")
