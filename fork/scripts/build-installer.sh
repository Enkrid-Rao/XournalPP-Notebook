#!/usr/bin/env bash
# Build the personal Xournal++ Notebook Windows installer.
# Requires: build/ + install/ layout, MSYS2 UCRT64, NSIS (makensis), upstream
# Xournal++ runtime at C:\Program Files\Xournal++ for LuaGObject if the local
# MSYS2 prefix does not provide it.
set -euo pipefail
cd "$(dirname "$0")/../.."
source fork/scripts/env.sh
export MSYSTEM_PREFIX=/ucrt64

VERSION="1.3.8-notebook.6"
OUT="$PWD/build/XournalPP-Notebook-$VERSION-win64-setup.exe"

cd build

# Build the runtime tree using the upstream packaging helper (it ends by trying
# the upstream NSIS path, which is expected to fail; we compile our own script).
rm -rf dist
bash ../windows-setup/package.sh > package-runtime.log 2>&1 || true
if [ ! -x dist/bin/xournalpp.exe ]; then
    echo "runtime packaging failed; see build/package-runtime.log" >&2
    tail -40 package-runtime.log >&2
    exit 1
fi

# LuaGObject is needed by the local plugins and is present in the official
# Xournal++ install, but not always in the MSYS2 prefix.
UPSTREAM_LUA="/c/Program Files/Xournal++"
if [ ! -d dist/lib/lua ] && [ -d "$UPSTREAM_LUA/lib/lua" ]; then
    cp -r "$UPSTREAM_LUA/lib/lua" dist/lib/
    cp -r "$UPSTREAM_LUA/share/lua" dist/share/
fi

rm -f "$OUT"
/ucrt64/bin/makensis.exe -NOCD \
    "-DAPP_VERSION=$VERSION" \
    "-DSETUP_DIR=$PWD/dist" \
    "-DOUTPUT_INSTALLER_FILE=$OUT" \
    "-DREPO_DIR=$PWD/.." \
    "$PWD/../fork/installer/XournalPPNotebook.nsi"

sha256sum "$OUT" | tee "$OUT.sha256"
echo "installer: $OUT"


