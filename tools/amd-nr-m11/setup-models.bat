@echo off
setlocal EnableExtensions
chcp 65001 >nul

set "SCRIPT="
if exist "%~dp0setup-models.ps1" set "SCRIPT=%~dp0setup-models.ps1"
if not defined SCRIPT if exist "%~dp0runtime\amd-nr-rdna3\mochi\tools\setup-models.ps1" set "SCRIPT=%~dp0runtime\amd-nr-rdna3\mochi\tools\setup-models.ps1"
if not defined SCRIPT if exist "%~dp0app\runtime\amd-nr-rdna3\mochi\tools\setup-models.ps1" set "SCRIPT=%~dp0app\runtime\amd-nr-rdna3\mochi\tools\setup-models.ps1"

if not defined SCRIPT if exist "%~dp0versions" (
    set "VEYRA_BAT_ROOT=%~dp0"
    for /f "usebackq delims=" %%S in (`powershell -NoProfile -ExecutionPolicy Bypass -Command "[Console]::OutputEncoding=[Text.Encoding]::UTF8; $vRoot=Join-Path $env:VEYRA_BAT_ROOT 'versions'; $dirs=Get-ChildItem -LiteralPath $vRoot -Directory -ErrorAction SilentlyContinue | Sort-Object -Descending -Property @{Expression={$m=[regex]::Matches($_.Name,'\d+'); if($m.Count -gt 0){($m | ForEach-Object {'{0:D8}' -f [int]$_.Value}) -join '.'}else{''}}}, LastWriteTimeUtc, Name; foreach($d in $dirs){$cand=Join-Path $d.FullName 'runtime\amd-nr-rdna3\mochi\tools\setup-models.ps1'; if(Test-Path -LiteralPath $cand -PathType Leaf){[Console]::WriteLine($cand); break}}"`) do (
        if not defined SCRIPT set "SCRIPT=%%S"
    )
)

if not defined SCRIPT (
    echo [ERROR] Missing setup-models.ps1 under "%~dp0", "runtime\...", "app\runtime\...", or "versions\*\runtime\...".
    pause
    exit /b 1
)
if "%~1"=="" (
    powershell -NoProfile -ExecutionPolicy Bypass -STA -File "%SCRIPT%"
    exit /b %ERRORLEVEL%
)
if exist "%~1" (
    powershell -NoProfile -ExecutionPolicy Bypass -STA -File "%SCRIPT%" -Dll "%~1" %2 %3 %4 %5
    exit /b %ERRORLEVEL%
)
powershell -NoProfile -ExecutionPolicy Bypass -STA -File "%SCRIPT%" %*
exit /b %ERRORLEVEL%
