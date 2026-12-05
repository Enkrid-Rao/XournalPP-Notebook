#!/usr/bin/env bash
# Source this before any build step:  source fork/scripts/env.sh
#
# The official readme/WindowsBuild.md tells you to use mingw64. That is WRONG for 1.3.8:
#   - gtksourceview4 exists only in clang64 / ucrt64
#   - qpdf           exists only in clang64 / ucrt64
#   - the released 1.3.8 app links BOTH libgtksourceview-4-0.dll and libqpdf30.dll
# so the official build is UCRT64. Do not mix clang64 or mingw64 libraries in here.

export MSYSTEM=UCRT64
export PATH=/ucrt64/bin:/usr/bin:/bin
export CC=/ucrt64/bin/gcc
export CXX=/ucrt64/bin/g++
