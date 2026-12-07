#!/usr/bin/env bash
# Builds and runs the portable protocol tests. No Geode or GD necessary.
set -euo pipefail
cd "$(dirname "$0")/.."

CXX="${CXX:-g++}"
OUT="${TMPDIR:-/tmp}/live-editor-core-tests"

"$CXX" -std=c++20 -O1 -Wall -Wextra -Wno-unused-parameter \
    -o "$OUT" \
    tests/core_tests.cpp \
    src/core/Json.cpp \
    src/core/Net.cpp \
    src/core/Protocol.cpp \
    src/core/UiLayout.cpp \
    src/core/Update.cpp \
    src/core/Backup.cpp \
    src/core/Claims.cpp \
    src/core/Diagnostics.cpp \
    src/core/Perf.cpp

"$OUT"
