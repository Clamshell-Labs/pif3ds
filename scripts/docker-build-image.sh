#!/usr/bin/env bash
# Build the pinned toolchain image. Usage: scripts/docker-build-image.sh [tag]
set -euo pipefail
tag="${1:-pif3ds-toolchain:1}"
root="$(cd "$(dirname "$0")/.." && pwd)"
args=()
# Behind a TLS-intercepting proxy, point EXTRA_CA_FILE at its CA bundle.
if [[ -n "${EXTRA_CA_FILE:-}" ]]; then args+=(--secret "id=extra_ca,src=${EXTRA_CA_FILE}"); fi
DOCKER_BUILDKIT=1 docker build "${args[@]}" -t "$tag" -f "$root/tools/docker/Dockerfile" "$root/tools/docker"
