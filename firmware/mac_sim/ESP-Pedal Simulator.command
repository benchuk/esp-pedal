#!/bin/bash
# Double-click in Finder to build and launch the esp-pedal simulator.
cd "$(dirname "$0")"
./build_and_launch_mac.sh
echo
read -n 1 -s -r -p "Simulator stopped. Press any key to close this window."
