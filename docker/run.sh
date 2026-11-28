#!/usr/bin/env bash
# Usage: [CPU=2] docker/run.sh [cmd...]   (default: interactive shell)
# Builds the image if missing, then runs it with the repo mounted at /work.
set -euo pipefail
cd "$(dirname "$0")/.."
IMAGE=parson-fuzz
docker image inspect "$IMAGE" >/dev/null 2>&1 || docker build -t "$IMAGE" docker/
TTY=(); [ -t 0 ] && TTY=(-it)
# "${TTY[@]+...}" guard: bash 3.2 (macOS default) errors on "${TTY[@]}" for an empty array under set -u.
exec docker run --rm "${TTY[@]+"${TTY[@]}"}" \
  --user "$(id -u):$(id -g)" \
  --cpuset-cpus="${CPU:-0}" \
  -v "$PWD":/work \
  -e HOME=/tmp \
  -e AFL_SKIP_CPUFREQ=1 \
  -e AFL_I_DONT_CARE_ABOUT_MISSING_CRASHES=1 \
  "$IMAGE" "${@:-bash}"
