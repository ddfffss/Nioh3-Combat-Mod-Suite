@echo off
chcp 65001 >nul
setlocal
title 仁王 3 全套 Mod 管理器 v2.0.0-beta1
cd /d "%~dp0"

set "PS_SCRIPT=%~dp0scripts\Nioh3ModManager.ps1"
if not exist "%PS_SCRIPT%" (
    echo [错误] 找不到管理器脚本: "%PS_SCRIPT%"
    echo 请先将整个压缩包完整解压到本地文件夹，不要在压缩软件内直接双击运行。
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
