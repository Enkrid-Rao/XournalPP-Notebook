#!/usr/bin/env bash
# Launch the freshly built binary. Pass a .xopp path to open it.
set -uo pipefail
cd "$(dirname "$0")/../.."
source fork/scripts/env.sh

BIN="$(find build -maxdepth 3 -name 'xournalpp.exe' -print -quit 2>/dev/null || true)"
if [ -z "$BIN" ]; then
  echo "xournalpp.exe not found - run configure.sh and build.sh first" >&2
  exit 1
fi
echo "running $BIN $*"
exec "$BIN" "$@"
