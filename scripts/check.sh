#!/usr/bin/env bash
#
# Build and run every unit test. Run this before each commit.
#
# Usage:
#   scripts/check.sh            # debug preset
#   scripts/check.sh asan       # any preset from CMakePresets.json

set -euo pipefail

PRESET="${1:-debug}"
cd "$(dirname "${BASH_SOURCE[0]}")/.."

cmake --preset "$PRESET" > /dev/null
cmake --build --preset "$PRESET"
ctest --preset "$PRESET" --output-on-failure
