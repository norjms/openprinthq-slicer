# What sign_windows.sh runs in: osslsigncode, and the makensis that the workflow packs with too. NSIS gives no makensis for
# Linux, so that one program is built from its source; everything it puts into an installer is from NSIS's own download.
FROM debian:trixie-slim
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates curl g++ osslsigncode openssl p7zip-full python3 scons unzip bzip2 zlib1g-dev && rm -rf /var/lib/apt/lists/*
ARG NSIS=3.13
WORKDIR /opt
RUN set -e; at="https://downloads.sourceforge.net/project/nsis/NSIS%203/$NSIS"; \
    curl -fsSL --retry 5 -o nsis.zip "$at/nsis-$NSIS.zip"; curl -fsSL --retry 5 -o src.tar.bz2 "$at/nsis-$NSIS-src.tar.bz2"; \
    echo "ba63dffc4410ee89193e1cb5a41989991bd77c61068da17e3156d136b7b0b3d8  nsis.zip" | sha256sum -c; \
    echo "a8ffe024602d46b6d766f9e1ce30c324ad2a24daeacd3efc2642d436a0c157ac  src.tar.bz2" | sha256sum -c; \
    unzip -q nsis.zip; mv "nsis-$NSIS" nsis; tar xjf src.tar.bz2; cd "nsis-$NSIS-src"; \
    scons -j8 SKIPSTUBS=all SKIPPLUGINS=all SKIPUTILS=all SKIPMISC=all NSIS_CONFIG_CONST_DATA_PATH=no PREFIX=/opt/nsis PREFIX_BIN=/opt/nsis/bin VERSION=$NSIS install-compiler; \
    cd /opt; rm -rf "nsis-$NSIS-src" nsis.zip src.tar.bz2; ln -s /opt/nsis/bin/makensis /usr/local/bin/makensis
ENV NSISDIR=/opt/nsis
