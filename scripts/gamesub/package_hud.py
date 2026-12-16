"""Stage or package the optional Qt Quick subtitle/HUD display, independently of Veyra."""

import argparse
from pathlib import Path
import shutil
import tempfile
from zipfile import ZipFile, ZIP_DEFLATED

ROOT = Path(__file__).resolve().parents[2]
QML = ROOT / 'qml' / 'Veyra' / 'overlay'
QML_FILES = ('Hud.qml', 'VideoOverlayLayer.qml', 'GameSubCaption.qml', 'PoliceChannelOverlay.qml', 'RadioLyricsOverlay.qml', 'MissionLyric.qml', 'HudLanguage.js')
HUD_PREVIEWS = ('dialogue', 'npc', 'lyrics', 'policeStatus', 'policeRadio')
HUD_FONTS = ('SourceHanSansSC-Regular.otf', 'SourceHanSansSC-Medium.otf',
             'RobotoCondensed-Regular.ttf', 'RobotoCondensed-Italic.ttf', 'RobotoCondensed-Medium.ttf',
             'OFL-SourceHanSans.txt', 'OFL-RobotoCondensed.txt', 'README.md',
             'SpoqaHanSansNeo-Regular.ttf', 'SpoqaHanSansNeo-Medium.ttf',
             'SpoqaHanSansNeo-Bold.ttf', 'OFL-SpoqaHanSansNeo.txt',
             'NotoSansArabic.ttf', 'OFL-NotoSansArabic.txt',
             'SUIT-Regular.ttf', 'SUIT-Medium.ttf', 'SUIT-Bold.ttf', 'OFL-SUIT.txt',
             'SourceHanSans-VF.ttf.ttc', 'NotoSans-VF.ttf', 'OFL-NotoSans.txt',
             'NotoSerifCJKsc-Medium.otf', 'NotoSansCJKsc-Bold.otf', 'OFL-NotoSerifCJK.txt', 'OFL-NotoSansCJK.txt',
             'Garamond-Italic.ttf', 'Garamond-Roman.ttf', 'OFL-Garamond.txt',
             'BarlowCondensed-SemiBold.ttf', 'OFL-BarlowCondensed.txt')


def hud_runtime_files(root=ROOT):
    qml = root / 'qml' / 'Veyra' / 'overlay'
    files = {name: qml / name for name in QML_FILES}
    files.update({f'fonts/{name}': qml / 'fonts' / name for name in HUD_FONTS})
    files.update({f'icons/{path.name}': path for path in sorted((qml / 'icons').glob('*.svg'))})
    files['icons/README.md'] = qml / 'icons' / 'README.md'
    files['LICENSE'] = root / 'LICENSE'
    files['README.md'] = root / 'scripts' / 'gamesub' / 'HUD.md'
    return files


def hud_files():
    files = hud_runtime_files()
    files['hud-layout-editor.html'] = QML / 'hud-layout-editor.html'
    files['hud-preview/bounds.js'] = QML / 'hud-preview' / 'bounds.js'
    for key in HUD_PREVIEWS:
        for width in range(50, 151, 5) if key in ('dialogue', 'npc') else (100,):
            name = f'{key}.png' if width == 100 else f'{key}-{width}.png'
            files[f'hud-preview/{name}'] = QML / 'hud-preview' / name
    for name in ('lyrics-right.png', 'lyrics-bottom.png', 'policeRadio-right.png',
                 'policeRadio-rightBottom.png', 'policeStatus-rightBottom.png'):
        files[f'hud-preview/{name}'] = QML / 'hud-preview' / name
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


def package_hud(output, include_backend=False, preview_image=None):
    output = Path(output).resolve()
    if output.exists():
        raise FileExistsError(output)
    files = {'ui/' + name: path for name, path in hud_files().items()}
    if preview_image is not None:
        preview_image = Path(preview_image)
        if not preview_image.is_file() or preview_image.suffix.lower() not in ('.jpg', '.jpeg'):
            raise ValueError('Preview image must be an existing JPEG file')
        files['ui/hud-preview-gameplay.jpg'] = preview_image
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
    parser.add_argument('--preview-image', type=Path,
                        help='Include a local gameplay screenshot in the display ZIP')
    args = parser.parse_args()
    if args.stage and args.with_backend:
        parser.error('--with-backend requires --output')
    if args.stage and args.preview_image:
        parser.error('--preview-image requires --output')
    try:
        result = stage_hud(args.stage) if args.stage else package_hud(args.output, args.with_backend, args.preview_image)
    except (OSError, ValueError) as exc:
        parser.exit(1, f'{exc}\n')
    print(result)


if __name__ == '__main__':
    main()
