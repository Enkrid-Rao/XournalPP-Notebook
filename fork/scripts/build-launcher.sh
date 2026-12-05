#!/usr/bin/env bash
# Build the native GUI launcher used by the Start Menu shortcut and .xopp association.
set -euo pipefail
cd "$(dirname "$0")/../.."
export PATH=/ucrt64/bin:/usr/bin:/bin
g++ -std=c++17 -O2 -municode -mwindows -static \
    -o XournalPP-Notebook.exe \
    fork/launcher/XournalPPNotebookLauncher.cpp -lshell32
echo "built $(pwd)/XournalPP-Notebook.exe"
