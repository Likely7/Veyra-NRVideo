"""Stage or package the optional Qt Quick subtitle/HUD display, independently of Veyra."""

import argparse
from pathlib import Path
import shutil
import tempfile
from zipfile import ZipFile, ZIP_DEFLATED

ROOT = Path(__file__).resolve().parents[2]
QML = ROOT / 'qml' / 'Veyra' / 'overlay'
QML_FILES = ('Hud.qml', 'VideoOverlayLayer.qml', 'GameSubCaption.qml', 'PoliceChannelOverlay.qml', 'RadioLyricsOverlay.qml')
HUD_FONTS = ('SourceHanSansSC-Regular.otf', 'SourceHanSansSC-Medium.otf',
             'RobotoCondensed-Regular.ttf', 'RobotoCondensed-Italic.ttf', 'RobotoCondensed-Medium.ttf',
             'OFL-SourceHanSans.txt', 'OFL-RobotoCondensed.txt', 'README.md')


def hud_files():
    files = {name: QML / name for name in QML_FILES}
    files.update({f'fonts/{name}': QML / 'fonts' / name for name in HUD_FONTS})
    files.update({'LICENSE': ROOT / 'LICENSE', 'README.md': Path(__file__).with_name('HUD.md')})
    for path in files.values():
        if not path.is_file():
            raise FileNotFoundError(path)
    return files


def stage_hud(destination):
    files = hud_files()
    destination = Path(destination)
    destination.mkdir(parents=True, exist_ok=False)
    for name, path in files.items():
        target = destination / name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(path, target)
    return destination


def package_hud(output, include_backend=False):
    output = Path(output).resolve()
    if output.exists():
        raise FileExistsError(output)
    files = {'ui/' + name: path for name, path in hud_files().items()}
    if include_backend:
        source = Path(__file__).with_name('python') / 'gamesub'
        for file in sorted(source.rglob('*')):
            if (file.is_file() and '__pycache__' not in file.parts and file.name != 'gui.py'
                    and (file.suffix == '.py' or file.name == 'LICENSE-audfprint')):
                files['app/gamesub/' + file.relative_to(source).as_posix()] = file
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='.gamesub-hud-', dir=output.parent) as temp:
        archive = Path(temp) / 'hud.zip'
        with ZipFile(archive, 'x', ZIP_DEFLATED) as dest:
            for name, path in files.items():
                dest.write(path, 'GameSub/' + name)
        archive.rename(output)
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    target = parser.add_mutually_exclusive_group(required=True)
    target.add_argument('--stage', type=Path, help='New ui directory in a runtime staging folder')
    target.add_argument('--output', type=Path, help='New independent display update ZIP')
    parser.add_argument('--with-backend', action='store_true',
                        help='Include backend Python sources for an existing compatible GameSub runtime')
    args = parser.parse_args()
    if args.stage and args.with_backend:
        parser.error('--with-backend requires --output')
    try:
        result = stage_hud(args.stage) if args.stage else package_hud(args.output, args.with_backend)
    except (OSError, ValueError) as exc:
        parser.exit(1, f'{exc}\n')
    print(result)


if __name__ == '__main__':
    main()
