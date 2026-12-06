@echo off
setlocal
if not exist "%~dp0Veyra.exe" exit /b 1
set "GAMESUB_POLICE_FAST_SCAN=0"
start "" /d "%~dp0" "%~dp0Veyra.exe"
endlocal
