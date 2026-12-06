#!/usr/bin/env bash
# Launch the locally installed build. Pass a .xopp path to open it.
set -uo pipefail
cd "$(dirname "$0")/../.."
source fork/scripts/env.sh

# IMPORTANT: run an INSTALLED layout, not build/.
# The build tree has no share/xournalpp, so toolbar.ini / pagetemplates.ini / glade are missing
# and Xournal++ starts with "No Toolbars will be available".
INSTALLED="/c/Program Files/Xournal++ Notebook/bin/xournalpp.exe"
if [ -x "$INSTALLED" ]; then
  BIN="$INSTALLED"
elif [ -x install/bin/xournalpp.exe ]; then
  BIN=install/bin/xournalpp.exe
else
  BIN="$(find build -maxdepth 3 -name 'xournalpp.exe' -print -quit 2>/dev/null || true)"
  echo "WARNING: falling back to build tree - UI resources will be missing." >&2
  echo "         run: bash fork/scripts/install.sh" >&2
fi
if [ -z "$BIN" ]; then
  echo "xournalpp.exe not found - run configure.sh, build.sh and install.sh first" >&2
  exit 1
fi
echo "running $BIN $*"
exec "$BIN" "$@"
