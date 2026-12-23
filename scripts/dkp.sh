#!/usr/bin/env bash
# Run a command inside the toolchain image with the repo mounted at /src.
# Usage: scripts/dkp.sh <image> <command...>     e.g. scripts/dkp.sh pif3ds-toolchain:1 make all cia
set -euo pipefail
image="$1"; shift
root="$(cd "$(dirname "$0")/.." && pwd)"
tty=(); [[ -t 1 ]] && tty=(-t)
exec docker run --rm "${tty[@]}" -u "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$root:/src" -w /src "$image" "$@"
