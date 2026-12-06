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
call :findpwsh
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
call :findpwsh
if not defined PWSH (
  rem winget updates PATH in the registry, but this window still has the old
  rem PATH. Re-read it from the registry and look again.
  for /f "usebackq delims=" %%P in (`powershell -NoProfile -Command "[Environment]::GetEnvironmentVariable('Path','Machine') + ';' + [Environment]::GetEnvironmentVariable('Path','User')"`) do set "PATH=%%P;%PATH%"
  call :findpwsh
)
if not defined PWSH (
  echo PowerShell 7 seems to be installed, but this window cannot find it yet.
  echo Close this window and double-click Build-Veyra.cmd again.
  echo If that still fails, install it from https://aka.ms/powershell and run this file again.
  pause
  exit /b 1
)
goto run

:findpwsh
where pwsh >nul 2>&1 && (set "PWSH=pwsh" & exit /b 0)
for %%D in ("%ProgramFiles%\PowerShell\7" "%ProgramFiles%\PowerShell\7-preview" "%LOCALAPPDATA%\Microsoft\PowerShell" "%LOCALAPPDATA%\Microsoft\WindowsApps") do if exist "%%~D\pwsh.exe" (set "PWSH=%%~D\pwsh.exe" & exit /b 0)
exit /b 0

:run
"%PWSH%" -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\build-veyra-easy.ps1" %*
set "RC=%ERRORLEVEL%"
echo.
if not "%RC%"=="0" echo The build stopped with an error. Scroll up for the reason and the log file path.
pause
exit /b %RC%
