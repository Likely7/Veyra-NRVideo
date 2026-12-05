#!/usr/bin/env python3
"""Exercise song focus, neighbor softening and side-only radio motion on Qt Quick."""
import argparse
import json
from pathlib import Path
from test_radio_lyrics import (QGuiApplication, QFontDatabase, QQmlApplicationEngine,
    QObject, QUrl, QRectF, QFont, descendants, settle, song, value, qVersion)
from PySide6.QtQml import QQmlProperty

ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out-dir', type=Path, required=True)
    parser.add_argument('--font-file', type=Path)
    args = parser.parse_args()
    args.out_dir.mkdir(parents=True, exist_ok=True)
    app = QGuiApplication([])
    if args.font_file and QFontDatabase.addApplicationFont(str(args.font_file)) < 0:
        raise RuntimeError('Cannot load QA font')
    engine = QQmlApplicationEngine()
    warnings = []
    engine.warnings.connect(lambda ws: warnings.extend(str(w) for w in ws))
    engine.loadData(b'''import QtQuick
Window { width:1920; height:1080; visible:true; color:"transparent"
    VideoHudHost { objectName:"host"; anchors.fill:parent; active:true }
}''', QUrl.fromLocalFile(str(ROOT / 'qml/Veyra/LyricHierarchyTest.qml')))
    if not engine.rootObjects():
        raise RuntimeError(warnings)
    window = engine.rootObjects()[0]
    host = window.findChild(QObject, 'host')
    host.setProperty('source', QUrl.fromLocalFile(str(ROOT / 'qml/Veyra/overlay/Hud.qml')))
    settle()
    overlay = window.findChild(QObject, 'radioLyricsOverlay')
    checks = []

    def check(name, ok):
        if not ok:
            raise AssertionError(name)
        checks.append(name)

    def item(name):
        return next(x for x in descendants(window.contentItem()) if x.objectName() == name)

    def show(position='right', index=3, **extra):
        state = dict(active=True, reducedMotion=True, displayMode=2, music=song(index),
                     musicPosition=position, musicSize=1,
                     layout=dict(videoRect=QRectF(0, 0, 1920, 1080)))
        state.update(extra)
        host.setProperty('hudState', state)
        settle()

    for position in ('left', 'right', 'top', 'bottom'):
        prefix = 'horizontalLyric' if position == 'bottom' else 'verticalLyric'
        for mode in (0, 1, 2):
            show(position, displayMode=mode)
            rows = [item(prefix + str(i)) for i in (2, 3, 4)]
            label = f'{position} mode {mode}'
            check(label + ' only current can show the secondary language',
                  [value(row, 'showOriginal') for row in rows] == [False, mode == 2, False])
            check(label + ' follows the selected primary language', all(
                value(row, 'primaryText') == (f'Original lyric {i}' if mode == 1 else f'第{i}句，沿着海岸向前开')
                for row, i in zip(rows, (2, 3, 4))))
            check(label + ' past is dimmer than future and current',
                  0 < rows[0].opacity() < rows[2].opacity() < rows[1].opacity() == 1)
            check(label + ' past is smaller than future and current',
                  0 < rows[0].scale() < rows[2].scale() < rows[1].scale() == 1)
            check(label + ' blur never touches the current lyric',
                  [value(row, 'softened') for row in rows] == [True, False, True])
            name = 'currentHorizontalLyric' if position == 'bottom' else 'currentVerticalLyric'
            check(label + ' current lyric uses Regular while focus comes from its visual treatment',
                  value(item(name), 'font').weight() == QFont.Normal)
        eq = item('songEqualizer')
        timer = window.findChild(QObject, 'songEqualizerTimer')
        check(position + ' equalizer only occupies side metadata', eq.isVisible() == (position in ('left', 'right')))
        check(position + ' reduced motion stops the equalizer', not value(timer, 'running'))
        phase = value(eq, 'phase')
        settle(320)
        check(position + ' reduced motion leaves bars stationary', value(eq, 'phase') == phase)
        show(position, reducedMotion=False)
        phase = value(eq, 'phase')
        settle(340)
        check(position + ' only visible side bars animate',
              (value(eq, 'phase') != phase) == (position in ('left', 'right')))
        check(position + ' pulse timer stops when metadata is absent',
              value(timer, 'running') == (position in ('left', 'right')))
        check(position + ' drum keeps front glyphs uncompressed',
              abs(value(rows[1], 'wheelCompression')-1) < 1e-6)
        check(position + ' drum foreshortens both neighboring lines', all(
              0 < value(row, 'wheelCompression') < .85 for row in (rows[0], rows[2])))
        show(position, index=4, reducedMotion=False)
        incoming = item(prefix+'4')
        check(position + ' incoming glyphs rotate continuously toward the front',
              0 < value(incoming, 'wheelPhase') < 1 and 0 < value(incoming, 'wheelCompression') < 1)
        settle(350)
        check(position + ' completed rotation restores normal glyph proportions',
              abs(value(incoming, 'wheelPhase')) < 1e-6
              and abs(value(incoming, 'wheelCompression')-1) < 1e-6)
        show(position, index=5, reducedMotion=True)
        check(position + ' reduced motion changes directly to flat glyphs',
              value(overlay, 'scrollIndex') == 5 and value(item(prefix+'5'), 'wheelCompression') == 1)
    for position in ('left', 'right'):
        show(position)
        check(position + ' subdued artist stays within requested opacity', .60 <= item('songArtist').opacity() <= .70)
        check(position + ' title is dimmer than current lyrics', item('songTitle').opacity() < 1)
        check(position + ' metadata has a thin divider', item('songMetadataDivider').height() == 1)
        check(position + ' uses four compact bars', sum(
            x.objectName().startswith('songEqualizerBar') for x in descendants(window.contentItem())) == 4)
        check(position + ' metadata cannot overlap lyrics',
              not value(overlay, 'metadataBounds').intersects(value(overlay, 'lyricsBounds')))
        check(position + ' song information sits above the lyrics',
              value(overlay, 'metadataBounds').bottom() < value(overlay, 'lyricsBounds').top())
    show('right', reducedMotion=False)
    settle(430)
    show('right', index=4, reducedMotion=False)
    settle(430)
    check('advancing clears blur from the new current line', not value(item('verticalLyric4'), 'softened'))
    check('advancing softens the old current line', value(item('verticalLyric3'), 'softened'))
    show('right', active=False)
    check('disabled HUD stops the pulse timer', not value(window.findChild(QObject, 'songEqualizerTimer'), 'running'))

    # Prove that the shipped layer actually changes software-rendered pixels,
    # while current text remains identical. Inspect the real Text group property.
    show('right')
    before = window.grabWindow()
    veil = value(overlay, 'contrastBounds')
    edge_alpha = before.pixelColor(1915, int(veil.top()+2)).alpha()
    inner_alpha = before.pixelColor(1915, int(veil.top()+28)).alpha()
    check('contrast veil feathers its upper edge', edge_alpha < inner_alpha)
    check('contrast veil stays faint even at the outer side', 0 < inner_alpha <= 65)
    row = item('verticalLyric2')
    text = next(x for x in row.childItems() if x.objectName() == 'neighborLyric')
    check('neighbor text uses a real soft layer', QQmlProperty.read(text, 'layer.enabled') is True)
    check('can disable the layer for the pixel comparison', QQmlProperty.write(text, 'layer.enabled', False))
    settle()
    after = window.grabWindow()
    upper = QRectF(1460, 390, 450, 80).toRect()
    current = QRectF(1460, 478, 450, 85).toRect()
    check('softening changes actual neighbor pixels', before.copy(upper) != after.copy(upper))
    check('softening leaves actual current pixels untouched', before.copy(current) == after.copy(current))
    # A left header above the lyrics must participate in the obstacle avoidance.
    obstacle = QRectF(20, 260, 440, 120)
    overlay.setProperty('topObstacle', obstacle)
    show('left')
    check('left lyrics stay visible below the top obstacle', value(overlay, 'hasLyrics')
          and not value(overlay, 'lyricsBounds').intersects(obstacle))
    check('left header avoids the top obstacle', value(overlay, 'metadataVisible')
          and not value(overlay, 'metadataBounds').intersects(obstacle))
    check('left header remains above shifted lyrics',
          value(overlay, 'metadataBounds').bottom() < value(overlay, 'lyricsBounds').top())
    check('no QML warnings', not warnings)
    (args.out_dir / 'validation.json').write_text(json.dumps(dict(
        qt=qVersion(), passed=len(checks), checks=checks, warnings=warnings), ensure_ascii=False, indent=2) + '\n')
    print(f'Passed {len(checks)} lyric hierarchy and motion checks; Qt {qVersion()}')


if __name__ == '__main__':
    main()
