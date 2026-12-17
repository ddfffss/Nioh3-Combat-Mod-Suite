@echo off
setlocal
cd /d "%~dp0"

set "PS_SCRIPT=%~dp0scripts\Nioh3ModManager.ps1"
if not exist "%PS_SCRIPT%" (
    echo [ERROR] Could not find "%PS_SCRIPT%".
    echo Please extract the entire ZIP archive to a normal folder before launching.
    pause
    exit /b 1
)

set "PS_EXE=%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe"
if not exist "%PS_EXE%" set "PS_EXE=powershell.exe"

if not "%~1"=="" goto :run_args

start "" "%PS_EXE%" -NoProfile -ExecutionPolicy Bypass -STA -WindowStyle Hidden -File "%PS_SCRIPT%"
exit /b 0

:run_args
"%PS_EXE%" -NoProfile -ExecutionPolicy Bypass -STA -File "%PS_SCRIPT%" %*
exit /b %ERRORLEVEL%
