@echo off
REM Launch the locally built Xournal++ (fork). Needs the MSYS2 UCRT64 DLLs on PATH.
set "PATH=C:\msys64\ucrt64\bin;%PATH%"
set "EXE=D:\Projects\XournalPP-Notebook\install\bin\xournalpp.exe"
if not exist "%EXE%" (
  echo Build not found: %EXE%
  echo Run:  fork\scripts\build.sh  then  fork\scripts\install.sh
  pause
  exit /b 1
)
if "%~1"=="" (
  start "" "%EXE%"
) else (
  start "" "%EXE%" "%~1"
)
