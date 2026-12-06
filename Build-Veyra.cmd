@echo off
rem Double-click to build CodyKoInABox's Veyra into out\Veyra-portable\.
rem Extra options are passed through, e.g.:
rem   Build-Veyra.cmd -OriginalVeyraDir "C:\Games\Veyra"
rem   Build-Veyra.cmd -Clean
rem No administrator rights are needed for the build itself; the tool
rem installers (Visual Studio Build Tools, OpenSSL...) ask Windows for
rem permission on their own when they run.
setlocal
cd /d "%~dp0"
title Building CodyKoInABox's Veyra

set "PWSH="
where pwsh >nul 2>&1 && set "PWSH=pwsh"
if not defined PWSH if exist "%ProgramFiles%\PowerShell\7\pwsh.exe" set "PWSH=%ProgramFiles%\PowerShell\7\pwsh.exe"
if defined PWSH goto run

echo PowerShell 7 is needed for the build and is not installed yet.
where winget >nul 2>&1
if errorlevel 1 (
  echo winget was not found. Install "App Installer" from the Microsoft Store, then run this file again.
  pause
  exit /b 1
)
echo Installing PowerShell 7 with winget...
winget install --id Microsoft.PowerShell --exact --source winget --accept-package-agreements --accept-source-agreements
if exist "%ProgramFiles%\PowerShell\7\pwsh.exe" set "PWSH=%ProgramFiles%\PowerShell\7\pwsh.exe"
if not defined PWSH (
  echo PowerShell 7 could not be installed. Install it from https://aka.ms/powershell and run this file again.
  pause
  exit /b 1
)

:run
"%PWSH%" -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\build-veyra-easy.ps1" %*
set "RC=%ERRORLEVEL%"
echo.
if not "%RC%"=="0" echo The build stopped with an error. Scroll up for the reason and the log file path.
pause
exit /b %RC%
