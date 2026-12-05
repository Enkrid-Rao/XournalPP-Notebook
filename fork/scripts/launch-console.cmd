@echo off
REM Same as launch.cmd but keeps stdout/stderr so a crash can be reported.
REM Log: %TEMP%\xpp-fork.log
set "PATH=C:\msys64\ucrt64\bin;%PATH%"
set "EXE=D:\Projects\XournalPP-Notebook\install\bin\xournalpp.exe"
if not exist "%EXE%" (
  echo Build not found: %EXE%
  pause
  exit /b 1
)
echo Logging to %TEMP%\xpp-fork.log
"%EXE%" %* > "%TEMP%\xpp-fork.log" 2>&1
echo.
echo ---- last 30 lines ----
powershell -NoProfile -Command "Get-Content -Tail 30 $env:TEMP\xpp-fork.log"
pause
