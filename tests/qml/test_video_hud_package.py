#!/usr/bin/env python3
"""Exercise the real optional HUD loader with a separately packaged QML display."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from zipfile import ZipFile

os.environ.setdefault('QT_QPA_PLATFORM', 'offscreen')
os.environ.setdefault('QT_QUICK_BACKEND', 'software')
from PySide6.QtCore import QObject, QUrl, QRectF, QEventLoop, QTimer, qVersion
from PySide6.QtGui import QGuiApplication
from PySide6.QtQml import QQmlApplicationEngine, QJSValue
from PySide6.QtQuick import QQuickWindow

ROOT = Path(__file__).resolve().parents[2]


def value(obj, name):
    result = obj.property(name)
    return result.toVariant() if isinstance(result, QJSValue) else result


def settle():
    loop = QEventLoop()
    QTimer.singleShot(80, loop.quit)
    loop.exec()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out-dir', type=Path, required=True)
    args = parser.parse_args()
    args.out_dir.mkdir(parents=True, exist_ok=True)
    app = QGuiApplication([])
    engine = QQmlApplicationEngine()
    warnings = []
    engine.warnings.connect(lambda ws: warnings.extend(str(w) for w in ws))
    checks = []

    def check(name, ok):
        if not ok:
            raise AssertionError(name)
        checks.append(name)

    with tempfile.TemporaryDirectory(prefix='hud-package-', dir=args.out_dir) as temp:
        work = Path(temp)
        archive = work / 'display.zip'
        subprocess.run([sys.executable, str(ROOT/'scripts/gamesub/package_hud.py'),
                        '--output', str(archive)], check=True, capture_output=True)
        with ZipFile(archive) as package:
            names = package.namelist()
            check('display ZIP contains only the independently installed ui directory',
                  {'GameSub/ui/Hud.qml', 'GameSub/ui/RadioLyricsOverlay.qml', 'GameSub/ui/MissionLyric.qml',
                   'GameSub/ui/fonts/NotoSerifCJKsc-Medium.otf', 'GameSub/ui/fonts/NotoSansCJKsc-Bold.otf',
                   'GameSub/ui/fonts/Garamond-Italic.ttf', 'GameSub/ui/fonts/Garamond-Roman.ttf',
                   'GameSub/ui/fonts/BarlowCondensed-SemiBold.ttf',
                   'GameSub/ui/fonts/SourceHanSansSC-Medium.otf', 'GameSub/ui/fonts/SpoqaHanSansNeo-Medium.ttf',
                   'GameSub/ui/fonts/OFL-SpoqaHanSansNeo.txt', 'GameSub/ui/fonts/SUIT-Regular.ttf',
                   'GameSub/ui/fonts/SUIT-Medium.ttf', 'GameSub/ui/fonts/SUIT-Bold.ttf',
                   'GameSub/ui/fonts/OFL-SUIT.txt', 'GameSub/ui/fonts/SourceHanSans-VF.ttf.ttc',
                   'GameSub/ui/fonts/NotoSans-VF.ttf', 'GameSub/ui/fonts/OFL-NotoSans.txt',
                   'GameSub/ui/icons/clue-identity.svg',
                   'GameSub/ui/icons/speaker-military.svg'} <= set(names)
                  and all(n.startswith('GameSub/ui/') for n in names))
            package.extractall(work)
        modules = work / 'modules.zip'
        subprocess.run([sys.executable, str(ROOT/'scripts/gamesub/package_hud.py'),
                        '--with-backend', '--output', str(modules)], check=True, capture_output=True)
        with ZipFile(modules) as package:
            module_names = package.namelist()
            check('combined code update touches only display and backend sources',
                  all(n.startswith(('GameSub/ui/', 'GameSub/app/gamesub/')) for n in module_names)
                  and 'GameSub/app/gamesub/veyra_worker.py' in module_names
                  and 'GameSub/app/gamesub/music.py' in module_names
                  and 'GameSub/app/gamesub/mission_lyrics.py' in module_names
                  and 'GameSub/app/gamesub/mission_song_probe.py' in module_names)
            check('combined code update contains the tested versioned worker',
                  package.read('GameSub/app/gamesub/veyra_worker.py') ==
                  (ROOT/'scripts/gamesub/python/gamesub/veyra_worker.py').read_bytes())
        ui = work / 'GameSub/ui'
        source = ui / 'Hud.qml'
        engine.loadData(b'''import QtQuick
Window { width:1920; height:1080; visible:true; color:"transparent"
    VideoHudHost { objectName:"host"; anchors.fill:parent }
}''', QUrl.fromLocalFile(str(ROOT/'qml/Veyra/HudPackageHarness.qml')))
        check('base host loads without the optional package', bool(engine.rootObjects()))
        window = engine.rootObjects()[0]
        host = window.findChild(QObject, 'host')
        settle()
        check('disabled host is empty and has no missing-package error',
              not value(host, 'ready') and not value(host, 'hasContent') and not value(host, 'errorText'))
        host.setProperty('active', True)
        settle()
        check('missing package is reported without closing the player window',
              bool(value(host, 'errorText')) and not value(host, 'hasContent') and window.isVisible())
        host.setProperty('source', QUrl.fromLocalFile(str(source)))
        settle()
        check('standalone display ZIP loads through HUD interface 1', value(host, 'ready') and not value(host, 'errorText'))
        state = dict(active=True, reducedMotion=True, displayMode=2, size=1, position='belowOfficial',
                     layout=dict(videoRect=QRectF(0,0,1920,1080), captionRect=QRectF(192,942,1536,84), fontPx=27))
        for kind, label in [('radio', '电台：'), ('podcast', '播客：'), ('npc', '路人：'), ('police', '')]:
            state['caption'] = dict(visible=True, source=kind, original='Actual source line.', translation='实际原声对应的字幕。')
            host.setProperty('hudState', state.copy())
            settle()
            radio = window.findChild(QObject, 'gameSubCaption')
            police = window.findChild(QObject, 'policeOverlay')
            check(kind+' is drawn from the external package', value(host, 'hasContent'))
            if kind == 'police':
                check('police routes to faithful caption strip', value(police, 'captionDisplayPlain')=='实际原声对应的字幕。')
            else:
                check(kind+' keeps text and existing source label', value(radio, 'primary')=='实际原声对应的字幕。'
                      and value(radio, 'secondary')=='Actual source line.' and value(radio, 'prefix')==label)
        state['caption'] = dict(visible=True, source='music', original='Current lyric.', translation='当前演唱句。')
        state['music'] = dict(visible=True, audioId='song-01', title='Test Song', artist='Test Artist',
                             currentIndex=1, cues=[dict(index=i,original=f'Lyric {i}',translation=f'第{i}句。')
                                                   for i in range(3)])
        state['musicPosition'] = 'right'
        host.setProperty('hudState', state.copy())
        settle()
        lyrics = window.findChild(QObject, 'radioLyricsOverlay')
        check('packaged song HUD draws the selected lyric', value(lyrics, 'currentText')=='第1句。'
              and value(lyrics, 'metadataVisible') and value(host, 'hasContent'))
        check('packaged song HUD replaces the ordinary music caption',
              not value(window.findChild(QObject, 'gameSubCaption'), 'captionVisible'))
        song = state['music']
        state['music'] = dict(song, audioId='mission:01', lyricsSource='mission')
        host.setProperty('hudState', state.copy())
        settle()
        story = window.findChild(QObject, 'missionLyricPrimary')
        check('packaged story mode loads the separate component and its font',
              story is not None and story.isVisible() and value(story, 'text')=='第1句。'
              and value(story, 'font').family().startswith('Noto Serif CJK')
              and not value(lyrics, 'metadataVisible'))
        state['music'] = song
        state['musicPosition'] = 'top'
        host.setProperty('hudState', state.copy())
        settle()
        check('packaged top lyrics omit song and artist', value(lyrics, 'hasLyrics')
              and not value(lyrics, 'metadataVisible'))
        del state['music']
        state['caption'] = dict(visible=True, source='mixed', channels=[
            dict(visible=True, source='radio', original='Radio.', translation='电台字幕。'),
            dict(visible=True, source='npc', original='Dialogue.', translation='路人对白。'),
            dict(visible=True, source='police', original='Air unit on scene.', translation='空中单位已到场。')])
        state['timeSeconds'] = 20
        state['policeStatus'] = dict(visual=dict(state='lost', updatedAt=12),
                                     location=dict(place='演示地点', source='officer', updatedAt=12))
        host.setProperty('hudState', state.copy())
        settle()
        radio = window.findChild(QObject, 'gameSubCaption')
        police = window.findChild(QObject, 'policeOverlay')
        check('radio owns the shared subtitle renderer ahead of NPC', value(radio, 'primary')=='电台字幕。'
              and value(radio, 'prefix')=='电台：')
        check('HUD and police caption coexist with entertainment subtitles', value(police, 'hasAnyStatus') and value(police, 'captionVisible'))
        image = window.grabWindow()
        check('external display renders a transparent QA frame', not image.isNull() and image.pixelColor(960,540).alpha()==0
              and image.save(str(args.out_dir/'external-hud-and-subtitles.png')))
        state['active'] = False
        host.setProperty('hudState', state.copy())
        settle()
        check('inactive state clears both subtitles and HUD facts', not value(host, 'hasContent'))
        state['active'] = True
        state['caption'] = dict(visible=False)
        state['policeStatus'] = None
        host.setProperty('hudState', state.copy())
        settle()
        check('pause and source-clear leave no old caption', not value(host, 'hasContent'))
        host.setProperty('active', False)
        settle()
        check('turning enhancement off unloads its display instance', not value(host, 'ready') and not value(host, 'errorText'))
        incompatible = work / 'Incompatible.qml'
        incompatible.write_text('import QtQuick\nItem { readonly property int hudApiVersion:2; property var hudState:({}); readonly property bool hasContent:true }\n')
        missing_interface = work / 'NoInterface.qml'
        missing_interface.write_text('import QtQuick\nItem {}\n')
        host.setProperty('source', QUrl.fromLocalFile(str(incompatible)))
        host.setProperty('active', True)
        settle()
        check('unsupported display interface is hidden with a useful error', not value(host, 'ready')
              and not value(host, 'hasContent') and '不兼容' in value(host, 'errorText') and window.isVisible())
        host.setProperty('source', QUrl.fromLocalFile(str(missing_interface)))
        settle()
        check('ordinary QML without the HUD contract is refused', not value(host, 'ready') and bool(value(host, 'errorText')))
        updated = work / 'updated-ui'
        shutil.copytree(ui, updated)
        text = (updated/'Hud.qml').read_text()
        (updated/'Hud.qml').write_text(text.replace('readonly property int hudApiVersion: 1',
            'readonly property int hudApiVersion: 1\n    readonly property string displayRevision: "independent-update"'))
        host.setProperty('source', QUrl.fromLocalFile(str(updated/'Hud.qml')))
        state['caption'] = dict(visible=True, source='npc', translation='更新后的独立显示包。')
        host.setProperty('hudState', state.copy())
        settle()
        loaded = host.findChild(QObject, 'videoHudLoader').property('item')
        check('display package can change without editing or rebuilding the host', value(host, 'ready')
              and value(loaded, 'displayRevision')=='independent-update' and value(host, 'hasContent'))
        check('valid and incompatible packages produce no QML warnings', not warnings)
        window.hide()
    result = dict(qt=qVersion(), checks=checks, passed=len(checks), qmlWarnings=warnings,
                  demoPoliceState=True, nativeWindowsD3DTested=False)
    (args.out_dir/'validation.json').write_text(json.dumps(result, ensure_ascii=False, indent=2)+'\n')
    print(f'Passed {len(checks)} external display/package checks; Qt {qVersion()}')


if __name__=='__main__':
    main()
