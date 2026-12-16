"""Wrap a recognition delta for users of a portable Windows Veyra installation."""
import argparse
import json
from pathlib import Path
import sys
from zipfile import ZipFile, ZIP_DEFLATED, ZIP_STORED

ROOT = Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT/'python'))
from gamesub import resource_updates
from gamesub.prepare_resources import file_spec

LAUNCHER = r"""@echo off
setlocal DisableDelayedExpansion
set "ROOT=%~1"
if not defined ROOT set /p "ROOT=Paste the original folder containing Veyra.exe: "
if not exist "%ROOT%\GameSub\runtime\python.exe" (
  echo Select the Veyra portable folder containing GameSub\runtime\python.exe.
  if "%~1"=="" pause
  exit /b 1
)
"%ROOT%\GameSub\runtime\python.exe" -I -B "%~dp0resource-install.py" "%ROOT%\GameSub"
set "RESULT=%ERRORLEVEL%"
if "%~1"=="" pause
exit /b %RESULT%
"""

BOOTSTRAP = """from pathlib import Path
import sys

root = Path(__file__).resolve().parent
sys.path.insert(0, str(root))
from delta_tool.resource_updates import main

main(['--install-root', sys.argv[1], '--package', str(root / 'recognition-delta.zip'), '--sha256', {sha!r}])
"""

MODULES = ('prepare_resources.py', 'resource_files.py', 'resource_updates.py', 'update_assets.py',
           'recognition_offers.py', 'update_workflow.py')


def wrap(delta, output, readme):
    with ZipFile(delta) as package:
        resource_updates.load_plan(package)
    checksum = file_spec(delta)['sha256']
    with ZipFile(output, 'x', compression=ZIP_DEFLATED, compresslevel=6) as archive:
        archive.writestr('Apply.cmd', LAUNCHER.replace('\n', '\r\n'))
        archive.writestr('resource-install.py', BOOTSTRAP.format(sha=checksum))
        archive.writestr('delta_tool/__init__.py', '')
        archive.write(ROOT.parents[1]/'LICENSE', 'LICENSE')
        for name in MODULES:
            archive.write(ROOT/'python'/'gamesub'/name, f'delta_tool/{name}')
        archive.write(readme, '使用说明.txt')
        archive.write(delta, 'recognition-delta.zip', compress_type=ZIP_STORED)
    return file_spec(output)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--delta', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True)
    p.add_argument('--readme', type=Path, required=True, help='Install instructions for this update')
    a = p.parse_args()
    try:
        print(json.dumps(wrap(a.delta, a.output, a.readme)))
    except resource_updates.ERRORS as exc:
        p.exit(1, f'Recognition update: {exc}\n')


if __name__ == '__main__':
    main()
