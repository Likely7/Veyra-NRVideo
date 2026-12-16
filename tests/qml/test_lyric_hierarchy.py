#!/usr/bin/env python3
"""Exercise lyric sizing, spacing and motion on Qt Quick."""
import argparse
import json
from PySide6.QtCore import QPointF
from pathlib import Path
from test_radio_lyrics import (capture_overlay, QGuiApplication, QFontDatabase, QQmlApplicationEngine,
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
        side = position in ('left', 'right')
        prefix = 'horizontalLyric' if position == 'bottom' else 'verticalLyric'
        for mode in (0, 1, 2):
            show(position, displayMode=mode)
            rows = [item(prefix + str(i)) for i in (2, 3, 4)]
            label = f'{position} mode {mode}'
            check(label + ' side neighbors can also show the secondary language',
                  [value(row, 'showOriginal') for row in rows] == [side and mode==2, mode==2, side and mode==2])
            check(label + ' follows the selected primary language', all(
                value(row, 'primaryText') == (f'Original lyric {i}' if mode == 1 else f'第{i}句，沿着海岸向前开')
                for row, i in zip(rows, (2, 3, 4))))
            check(label + ' past is dimmer than future and current',
                  0 < rows[0].opacity() < rows[2].opacity() < rows[1].opacity() == 1)
            check(label + ' neighbors render at 60% and 66%, with current at full size',
                  all(abs(row.scale()-scale)<.0001 for row,scale in zip(rows,(.60,1,.66))))
            check(label + ' lyric text has no downsampled layer',all(
                  QQmlProperty.read(text,'layer.enabled') is False
                  for row in rows for text in row.childItems() if text.objectName()))
            if side:
                bands=[row.mapRectToScene(QRectF(0,0,row.width(),row.height())) for row in rows]
                check(label + ' scaled lyric groups have a compact, nonoverlapping gap',
                      all(6 <= b.top()-a.bottom() <= 18 for a,b in zip(bands,bands[1:])))
            name = 'currentHorizontalLyric' if position == 'bottom' else 'currentVerticalLyric'
            expected_weight = QFont.Normal if mode == 1 else QFont.Medium
            check(label + ' uses Medium for Chinese and Regular for English on all rows',
                  all(value(next(t for t in row.childItems() if t.objectName() in (name, 'neighborLyric')),
                            'font').weight() == expected_weight for row in rows))
            # The gap carries exactly the same three cue IDs as the next verse.
            preview = dict(song(4), currentIndex=-1, positionSeconds=11.2)
            show(position, displayMode=mode, music=preview)
            gap_rows = [item(prefix + str(i)) for i in (3, 4, 5)]
            center = gap_rows[1]
            check(label + ' interlude keeps three dim lines with no sung cue',
                  value(overlay, 'currentText') == '' and all(
                      row.isVisible() and 0 < row.opacity() < .75 and not value(row, 'current')
                      for row in gap_rows))
            check(label + ' next line occupies the reading position before vocals',
                  value(overlay, 'scrollIndex') == 4 and abs(value(center, 'wheelPhase')) < .001
                  and abs(center.scale()-1) < .001 and value(center, 'showOriginal') == (mode == 2))
            point = center.mapToScene(QPointF(center.width()/2, center.height()/2))
            show(position, displayMode=mode, index=4)
            check(label + ' singing emphasizes the same row without a second scroll',
                  item(prefix+'4') == center and value(center, 'current') and center.opacity() == 1
                  and (point-center.mapToScene(QPointF(center.width()/2, center.height()/2))).manhattanLength()<.5)
        show(position)
        rows = [item(prefix + str(i)) for i in (2, 3, 4)]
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
        for row in (rows[0], rows[2]):
            neighbor = next(x for x in row.childItems() if x.objectName() == 'neighborLyric')
            check(position + ' Chinese neighbors stay white and keep natural glyph proportions',
                  value(neighbor, 'color').name() == '#fafafa' and value(row, 'wheelCompression') == 1)
        if not side:
            show(position, displayMode=1, reducedMotion=False)
            check(position + ' non-Chinese neighbors keep their existing projection',
                  all(0 < value(row, 'wheelCompression') < .85 for row in (rows[0], rows[2])))
            show(position, reducedMotion=False)
        show(position, index=4, reducedMotion=False)
        incoming = item(prefix+'4')
        check(position + ' incoming type moves continuously toward the front',
              0 < value(incoming, 'wheelPhase') < 1 and
              value(incoming, 'wheelCompression') == 1
              and (.66 < incoming.scale() < 1 and .45 < incoming.opacity() < 1 if side
                   else .66 < incoming.scale() < 1))
        x = incoming.mapToScene(QPointF(100, 0)) - incoming.mapToScene(QPointF())
        y = incoming.mapToScene(QPointF(0, 100)) - incoming.mapToScene(QPointF())
        check(position + ' moving Chinese lyric keeps original glyph aspect ratio',
              abs(x.x() - y.y()) < .1)
        if side:
            outgoing=item(prefix+'3')
            original=next(x for x in outgoing.childItems() if x.objectName()=='lyricOriginal3')
            check(position + ' fading previous lyric keeps its single-line original',
                  outgoing.opacity()>0 and original.isVisible() and value(original,'lineCount')==1)
        settle(350)
        check(position + ' completed rotation restores normal glyph proportions',
              abs(value(incoming, 'wheelPhase')) < 1e-6
              and abs(value(incoming, 'wheelCompression')-1) < 1e-6)
        # Hold the pending line across refreshes and only light it on cue.
        interlude = dict(song(5), currentIndex=-1, positionSeconds=14.1)
        show(position, reducedMotion=False, music=interlude)
        pending = item(prefix+'5')
        check(position + ' interlude moves to the next line while it is still dim',
              0 < value(pending, 'wheelPhase') < 1 and pending.opacity() < .75)
        settle(420)
        show(position, reducedMotion=False, music=dict(interlude, positionSeconds=14.7))
        check(position + ' a refresh holds the dim center in place',
              abs(value(pending, 'wheelPhase')) < .001 and .25 < pending.opacity() < .75)
        show(position, index=5, reducedMotion=False)
        check(position + ' vocal onset changes emphasis in place',
              pending == item(prefix+'5') and abs(value(pending, 'wheelPhase')) < .001
              and value(pending, 'current') and pending.opacity() == 1)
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
    show('right', active=False)
    check('disabled HUD stops the pulse timer', not value(window.findChild(QObject, 'songEqualizerTimer'), 'running'))

    show('right')
    before = capture_overlay(window)
    veil = value(overlay, 'contrastBounds')
    edge_alpha = before.pixelColor(1915, int(veil.top()+2)).alpha()
    inner_alpha = before.pixelColor(1915, int(veil.top()+28)).alpha()
    check('contrast veil feathers its upper edge', edge_alpha < inner_alpha)
    check('contrast veil stays faint even at the outer side', 0 < inner_alpha <= 65)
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
