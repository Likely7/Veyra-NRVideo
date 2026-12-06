@echo off
rem Copies your saved presets and settings from an installed official Veyra into
rem out\Veyra-portable (this fork). Close every Veyra window first. Examples:
rem   Import-Original-Settings.cmd
rem   Import-Original-Settings.cmd -DryRun
rem   Import-Original-Settings.cmd -PresetsOnly
rem   Import-Original-Settings.cmd -OriginalVeyraDir "D:\Apps\Veyra"
setlocal
cd /d "%~dp0"
set "PWSH=powershell"
where pwsh >nul 2>&1 && set "PWSH=pwsh"
"%PWSH%" -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\import-original-settings.ps1" %*
set "RC=%ERRORLEVEL%"
echo.
pause
exit /b %RC%
