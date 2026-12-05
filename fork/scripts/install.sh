#!/usr/bin/env bash
# Install the built tree into install/ so resources (ui/*.glade, toolbar.ini, icons) are found.
# Running build/xournalpp.exe directly does NOT work: it looks for <prefix>/share/xournalpp.
set -euo pipefail
cd "$(dirname "$0")/../.."
source fork/scripts/env.sh
cmake --build build --target translations
cmake --install build --prefix "$PWD/install"
echo "---- installed ----"
ls -la install/bin/xournalpp.exe
echo "run it with:  bash fork/scripts/run.sh"
