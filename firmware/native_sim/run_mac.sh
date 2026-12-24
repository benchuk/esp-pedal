#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="${SCRIPT_DIR}/build-mac"

if ! command -v cmake >/dev/null 2>&1; then
  echo "CMake not found. Install dependencies with:"
  echo "  brew install cmake sdl2"
  exit 1
fi

if ! brew --prefix sdl2 >/dev/null 2>&1 && ! pkg-config --exists sdl2 2>/dev/null; then
  echo "SDL2 not found. Install dependencies with:"
  echo "  brew install cmake sdl2"
  exit 1
fi

EXTRA_CMAKE_ARGS=()
if command -v brew >/dev/null 2>&1; then
  SDL2_PREFIX="$(brew --prefix sdl2 2>/dev/null || true)"
  if [ -n "${SDL2_PREFIX}" ]; then
    EXTRA_CMAKE_ARGS+=("-DCMAKE_PREFIX_PATH=${SDL2_PREFIX}")
  fi
fi

echo "==> Building esp-pedal Native Simulator (macOS)..."
cmake -S "${SCRIPT_DIR}" -B "${BUILD_DIR}" -DCMAKE_BUILD_TYPE=Release "${EXTRA_CMAKE_ARGS[@]}"
cmake --build "${BUILD_DIR}" -j

SAMPLES_ARG=()
if [ -d "${SCRIPT_DIR}/../samples" ]; then
  SAMPLES_ARG=(--samples-dir "${SCRIPT_DIR}/../samples")
elif [ -d "${SCRIPT_DIR}/../mac_sim/samples" ]; then
  SAMPLES_ARG=(--samples-dir "${SCRIPT_DIR}/../mac_sim/samples")
fi

echo "==> Launching esp-pedal Native Simulator..."
exec "${BUILD_DIR}/esp-pedal-sim" "${SAMPLES_ARG[@]}" "$@"
