#!/usr/bin/env bash
# Build the full Windows runtime and install it into the local Program Files target.
#
# Target: C:\Program Files\Xournal++ Notebook (the existing local install of this fork).
# Override with XOPP_INSTALL_PREFIX if the install lives elsewhere.
#
# The target is under Program Files, so the copy is elevated through a UAC prompt
# (fork/scripts/deploy-elevated.ps1). No installer is produced.
set -euo pipefail
cd "$(dirname "$0")/../.."
source fork/scripts/env.sh
export MSYSTEM_PREFIX=/ucrt64

PREFIX="${XOPP_INSTALL_PREFIX:-C:/Program Files/Xournal++ Notebook}"
STAGE="$PWD/build/dist"

cmake --build build
cmake --build build --target translations
echo "---- staging runtime in $STAGE ----"
( cd build && rm -rf dist && XOPP_SKIP_INSTALLER=1 bash ../windows-setup/package.sh > package-runtime.log 2>&1 ) || true
if [ ! -x "$STAGE/bin/xournalpp.exe" ]; then
    echo "runtime packaging failed; see build/package-runtime.log" >&2
    tail -40 build/package-runtime.log >&2
    exit 1
fi

# The upstream Xournal++ install carries LuaGObject, which the local plugins need.
if [ ! -d "$STAGE/lib/lua" ] && [ -d "/c/Program Files/Xournal++/lib/lua" ]; then
    cp -r "/c/Program Files/Xournal++/lib/lua" "$STAGE/lib/"
    cp -r "/c/Program Files/Xournal++/share/lua" "$STAGE/share/" 2>/dev/null || true
fi

echo "---- deploying to $PREFIX ----"
/c/Windows/System32/WindowsPowerShell/v1.0/powershell.exe -NoProfile -ExecutionPolicy Bypass \
    -File "$(cygpath -w "$PWD/fork/scripts/deploy-elevated.ps1")" \
    -Source "$(cygpath -w "$STAGE")" \
    -Target "$(cygpath -w "$PREFIX")"

echo "---- installed ----"
ls -la "$(cygpath -u "$PREFIX")/bin/xournalpp.exe"
echo "run it with:  fork/scripts/run.sh"

# The old local install under Projects is no longer the deployment target.
if [ -d "$PWD/install" ]; then
    rm -rf "$PWD/install"
    echo "removed legacy local install/ (Program Files is the install target now)"
fi
