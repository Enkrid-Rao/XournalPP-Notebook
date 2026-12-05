#!/usr/bin/env bash
# Configure the build. Run from an MSYS2 shell:
#   C:\msys64\usr\bin\bash.exe -lc "bash /d/Projects/XournalPP-Notebook/fork/scripts/configure.sh"
set -euo pipefail
cd "$(dirname "$0")/../.."
source fork/scripts/env.sh

# ENABLE_CPPTRACE: borrow-stacktrace lib, not installed -> off
# ENABLE_QPDF:      keep ON (ucrt64 has qpdf)
cmake -S . -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DENABLE_CPPTRACE=OFF \
  "$@"
