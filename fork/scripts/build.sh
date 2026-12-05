#!/usr/bin/env bash
# Build. Uses the build/ dir created by configure.sh
set -euo pipefail
cd "$(dirname "$0")/../.."
source fork/scripts/env.sh
cmake --build build -j"$(nproc)"
echo "---- built binary ----"
ls -la build/src/xournalpp.exe 2>/dev/null || find build -maxdepth 3 -name 'xournalpp.exe' -print
