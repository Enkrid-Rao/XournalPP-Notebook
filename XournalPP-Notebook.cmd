@echo off
setlocal
REM Personal launcher for the notebook fork. Uses the MSYS2 UCRT64 runtime and the installed layout.
set "PATH=C:\msys64\ucrt64\bin;C:\msys64\usr\bin;%PATH%"
set "MSYSTEM=UCRT64"
start "" "%~dp0install\bin\xournalpp.exe" %*