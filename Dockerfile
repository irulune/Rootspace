# SPDX-License-Identifier: GPL-3.0-or-later
# Runs unmodified iOS (arm64e) natively on an arm64 Linux Docker host via ikernel
# (including Apple Silicon Macs via OrbStack, Docker Desktop, or Colima).
# Contains no Apple firmware: on first start, entrypoint.sh downloads the required
# IPSW members into /data (or uses a local *.ipsw placed in /data/firmware).
#
# Build locally:
#   docker build -t rootspace .
#   # or: docker compose up --build
#
# Run (requires arm64 Linux >= 5.13 or Apple Silicon Docker VM, >= 8 GB RAM allocated to Docker, ~40 GB disk):
#   docker run --rm -it --platform linux/arm64 --security-opt seccomp=unconfined \
#     -p 127.0.0.1:8080:8080 -v rootspace-data:/data ghcr.io/tiann/idroid:latest
# Then open http://127.0.0.1:8080 (set -p 127.0.0.1:27042:27042 for tools/panel.py).
#
# Optional macOS/Xcode-built guest components (mounted read-only under /opt/rootspace/guest/):
#   -v ./build/guest-dns/rootspace-dns:/opt/rootspace/guest/rootspace-dns:ro               (Network.framework DNS)
#   -v ./build/guest-audio/RootspaceAudio.driver:/opt/rootspace/guest/RootspaceAudio.driver:ro  (PCM audio on :27043)
#   -v ./build/guest-installer/rootspace-installd:/opt/rootspace/guest/rootspace-installd:ro    (.ipa installer)

FROM gcc:14 AS ikernel-builder
RUN apt-get update -qq && apt-get install -y -qq --no-install-recommends cmake ninja-build && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY CMakeLists.txt ./
COPY kernel ./kernel
# kernel/codesign_der.h encodes entitlements with the installer's encoder.
COPY guest/installer/adhoc_sign.h ./guest/installer/
RUN cmake -S . -B /build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
 && cmake --build /build \
 && strip /build/ikernel

FROM golang:1.26 AS fwprep-builder
RUN apt-get update -qq && apt-get install -y -qq --no-install-recommends patch zlib1g-dev && rm -rf /var/lib/apt/lists/*
WORKDIR /src/tools/fwprep
COPY tools/fwprep/go.mod tools/fwprep/go.sum ./
RUN go mod download
COPY tools/fwprep ./
RUN CGO_ENABLED=1 ./with-apfs.sh build -trimpath -ldflags="-s -w" -o /build/fwprep . \
 && MODS="$(go env GOMODCACHE)" \
 && { \
      echo "== Go $(go env GOVERSION)"; cat "$(go env GOROOT)/LICENSE"; echo; \
      if [ -f aea/LICENSE ]; then echo "== tools/fwprep/aea"; cat aea/LICENSE; echo; fi; \
      go version -m /build/fwprep | awk '$1 == "dep" { print $2, $3 }' | while read -r mod ver; do \
        dir="$MODS/$(echo "$mod" | sed 's/[A-Z]/!&/g' | tr 'A-Z' 'a-z')@$ver"; \
        lic="$(ls "$dir"/LICENSE* "$dir"/LICENCE* "$dir"/COPYING* "$dir"/UNLICENSE* 2>/dev/null | head -n 1)"; \
        echo "== $mod $ver"; \
        if [ -n "$lic" ]; then cat "$lic"; else echo "(no license file: https://pkg.go.dev/$mod@$ver)"; fi; \
        echo; \
      done; \
    } > /build/NOTICES.txt

FROM debian:bookworm-slim
RUN apt-get update -qq && apt-get install -y -qq --no-install-recommends \
      ca-certificates \
      zlib1g \
      python3 \
      python3-pil \
      tini \
    && rm -rf /var/lib/apt/lists/*

COPY --from=ikernel-builder /build/ikernel /usr/local/bin/ikernel
COPY --from=fwprep-builder /build/fwprep /usr/local/bin/fwprep
COPY --from=fwprep-builder /build/NOTICES.txt /usr/share/doc/rootspace/NOTICES.txt
COPY LICENSE /usr/share/doc/rootspace/LICENSE
COPY tools/panel.py /opt/rootspace/tools/panel.py
COPY docker/ /opt/rootspace/docker/
RUN chmod +x /opt/rootspace/docker/entrypoint.sh /opt/rootspace/docker/fetch-firmware.py /opt/rootspace/docker/web-panel.py /opt/rootspace/tools/panel.py

ENV ROOTSPACE_DATA=/data \
    ROOTSPACE_DEVICE=iPhone14,7 \
    ROOTSPACE_PANEL_BIND=0.0.0.0 \
    ROOTSPACE_PANEL_PORT=27042 \
    ROOTSPACE_WEB_PORT=8080 \
    ROOTSPACE_REFRESH=60

VOLUME ["/data"]
EXPOSE 8080 27042 27043

ENTRYPOINT ["/usr/bin/tini", "-g", "--", "/opt/rootspace/docker/entrypoint.sh"]
