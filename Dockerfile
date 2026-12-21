# FF2 Arcade Edition ROM builder: Ubuntu 24.04 (x86-64) with the toolchain the FF2AE build uses, pinned, and the FF2AE
# game sources and tools of one commit (src/, filled by sync_from_ff2ae.sh). No ROM data: the user's FF2 ROM is mounted
# at /in at run time.
# Packages come from snapshot.ubuntu.com at SNAPSHOT, so the same versions install on every build; each one named below
# is held at its exact version.
# BASE: the base image, ubuntu:24.04 (amd64, created 2026-11-10) pinned by digest
ARG BASE=docker.io/library/ubuntu:24.04@sha256:77eb101c607d6e3d4f5ad0c8a02c2136c689b98aba1f359e6502ba517e5c57ec
FROM ${BASE}
ARG SNAPSHOT=20261219T000000Z
ENV DEBIAN_FRONTEND=noninteractive LC_ALL=C.UTF-8 TZ=UTC PYTHONDONTWRITEBYTECODE=1
# the snapshot service is HTTPS only: ca-certificates first, from the base image's own sources
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates \
 && sed -i -E "s#https?://(archive|security)\.ubuntu\.com/ubuntu/?#https://snapshot.ubuntu.com/ubuntu/${SNAPSHOT}/#" \
        /etc/apt/sources.list.d/ubuntu.sources \
 && apt-get update \
 && apt-get -y --no-install-recommends dist-upgrade \
 && apt-get install -y --no-install-recommends \
      gcc-13-m68k-linux-gnu=13.3.0-6ubuntu2~24.04cross1 \
      cpp-13-m68k-linux-gnu=13.3.0-6ubuntu2~24.04cross1 \
      libgcc-13-dev-m68k-cross=13.3.0-6ubuntu2~24.04cross1 \
      gcc-m68k-linux-gnu=4:13.2.1-2ubuntu1 \
      libc6-dev-m68k-cross=2.39-0ubuntu8.2cross1 \
      libc6-m68k-cross=2.39-0ubuntu8.2cross1 \
      linux-libc-dev-m68k-cross=6.8.0-39.39cross1 \
      binutils-m68k-linux-gnu=2.42-4ubuntu2.12 \
      gcc-13=13.3.0-6ubuntu2~24.04.2 \
      cpp-13=13.3.0-6ubuntu2~24.04.2 \
      libgcc-13-dev=13.3.0-6ubuntu2~24.04.2 \
      gcc=4:13.2.0-7ubuntu1 \
      binutils=2.42-4ubuntu2.12 \
      libc6-dev=2.39-0ubuntu8.13 \
      sdcc=4.2.0+dfsg-1 \
      sdcc-libraries=4.2.0+dfsg-1 \
      python3=3.12.3-0ubuntu2.1 \
      python3.12=3.12.3-1ubuntu0.19 \
      python3-numpy=1:1.26.4+ds-6ubuntu1 \
      python3-pil=10.2.0-1ubuntu1.5 \
      gawk=1:5.2.1-2ubuntu0.1 \
 && apt-get clean && rm -rf /var/lib/apt/lists/* \
 && dpkg-query -W -f='${Package}=${Version}\n' > /opt/PACKAGES.txt
COPY src/ /opt/ff2ae/
COPY build.sh check_rom.py expected_hashes.txt /opt/builder/
RUN chmod -R a+rX /opt/ff2ae /opt/builder && chmod 755 /opt/builder/build.sh
WORKDIR /tmp
ENTRYPOINT ["/opt/builder/build.sh"]
