# syntax=docker/dockerfile:1.4
# Pinned toolchain for PIF-3DS: devkitARM + libctru/citro2d (from the official
# devkitPro image) plus makerom and bannertool for CIA packaging, built from
# tagged sources. Build with scripts/docker-build-image.sh.
ARG DEVKITARM_IMAGE=devkitpro/devkitarm:latest
FROM ${DEVKITARM_IMAGE}

ARG MAKEROM_TAG=makerom-v0.19.0
ARG BANNERTOOL_TAG=1.2.0

# git and build-essential already ship in the devkitarm image.
RUN command -v git && command -v make && command -v g++

# Host tests and the host converter link zlib (the 3DS side uses portlibs' zlib).
RUN apt-get update && apt-get install -y --no-install-recommends zlib1g-dev && rm -rf /var/lib/apt/lists/*

# Optional extra CA (only needed behind TLS-intercepting proxies). Pass with
#   --secret id=extra_ca,src=/path/to/ca.crt
RUN --mount=type=secret,id=extra_ca,required=false \
    if [ -f /run/secrets/extra_ca ]; then export GIT_SSL_CAINFO=/run/secrets/extra_ca; fi \
 && git clone --depth 1 --branch "${MAKEROM_TAG}" https://github.com/3DSGuy/Project_CTR /tmp/ctr \
 && make -C /tmp/ctr/makerom deps \
 && make -C /tmp/ctr/makerom program \
 && install -m 0755 "$(find /tmp/ctr/makerom -type f -name makerom -perm -u+x | head -1)" /usr/local/bin/makerom \
 && rm -rf /tmp/ctr

RUN --mount=type=secret,id=extra_ca,required=false \
    if [ -f /run/secrets/extra_ca ]; then export GIT_SSL_CAINFO=/run/secrets/extra_ca; fi \
 && git clone --depth 1 --branch "${BANNERTOOL_TAG}" --recursive https://github.com/diasurgical/bannertool /tmp/bt \
 && make -C /tmp/bt -j"$(nproc)" \
 && install -m 0755 "$(find /tmp/bt/output -type f -name bannertool | head -1)" /usr/local/bin/bannertool \
 && rm -rf /tmp/bt

RUN makerom 2>&1 | head -1; bannertool 2>&1 | head -1; true
WORKDIR /src
