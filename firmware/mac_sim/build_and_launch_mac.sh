#!/bin/bash
# esp-pedal desktop simulator - build the C11 DSP library and launch the browser UI.
# Works on macOS (Apple Silicon & Intel, needs Xcode Command Line Tools for clang and python3)
# and on Linux. No Homebrew packages required.
set -e
cd "$(dirname "$0")"

if ! command -v cc >/dev/null 2>&1 && ! command -v clang >/dev/null 2>&1; then
  echo "No C compiler found."
  if [ "$(uname -s)" = "Darwin" ]; then
    echo "Install Apple's Command Line Tools with:  xcode-select --install"
  fi
  exit 1
fi

echo "== Building libesp_pedal + ep_sim_cli =="
make

PY=""
for c in python3 /usr/bin/python3; do
  if command -v "$c" >/dev/null 2>&1 && "$c" -c 'import sys; sys.exit(0 if sys.version_info >= (3, 7) else 1)' >/dev/null 2>&1; then
    PY="$c"; break
  fi
done
if [ -z "$PY" ]; then
  echo "Python 3 not found. On macOS install the Command Line Tools:  xcode-select --install"
  exit 1
fi

if [ "$1" = "--test" ]; then
  "$PY" tests/test_engine.py
  exit $?
fi

echo "== Starting simulator (Ctrl+C to stop) =="
exec "$PY" esp_pedal_sim_server.py "$@"
