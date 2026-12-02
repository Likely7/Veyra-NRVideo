@echo off
setlocal
cd /d "%~dp0" || exit /b 1
if not "%~1"=="" goto supplied
if exist "Veyra-2.2.2-NVIDIA-win64-portable.zip" goto nearby
echo Downloading the official Veyra NVIDIA archive to complete the two NR profiles.
"GameSub\runtime\python.exe" -B "GameSub\stage_frame_generation.py" complete-nvidia --stage "."
goto result
:nearby
"GameSub\runtime\python.exe" -B "GameSub\stage_frame_generation.py" complete-nvidia --stage "." --donor "Veyra-2.2.2-NVIDIA-win64-portable.zip"
goto result
:supplied
"GameSub\runtime\python.exe" -B "GameSub\stage_frame_generation.py" complete-nvidia --stage "." --donor "%~1"
:result
set "status=%errorlevel%"
if "%status%"=="0" echo Official NVIDIA runtime layout verified.
if not "%status%"=="0" echo Setup failed. Close the player and check the archive or network.
pause
exit /b %status%
