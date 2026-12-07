#!/usr/bin/env python3
"""Keep complete lyric glyphs inside the viewport in every placement."""
import argparse
import json
from pathlib import Path
from test_radio_lyrics import (capture_overlay, QGuiApplication, QFontDatabase, QQmlApplicationEngine,
    QObject, QUrl, QRectF, descendants, settle, song, value, qVersion)

ROOT = Path(__file__).resolve().parents[2]


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--out-dir', type=Path, required=True)
    p.add_argument('--font-file', type=Path)
    args = p.parse_args()
    args.out_dir.mkdir(parents=True, exist_ok=True)
    app = QGuiApplication([])
    if args.font_file and QFontDatabase.addApplicationFont(str(args.font_file)) < 0:
        raise RuntimeError('Cannot load QA font')
    engine = QQmlApplicationEngine()
    warnings = []
    engine.warnings.connect(lambda ws: warnings.extend(str(w) for w in ws))
    engine.loadData(b'''import QtQuick
Window { width:1920; height:1080; visible:true; color:"#38424b"
    VideoHudHost { objectName:"host"; anchors.fill:parent; active:true }
}''', QUrl.fromLocalFile(str(ROOT/'qml/Veyra/LyricClippingTest.qml')))
    if not engine.rootObjects():
        raise RuntimeError(warnings)
    window = engine.rootObjects()[0]
    host = window.findChild(QObject, 'host')
    host.setProperty('source', QUrl.fromLocalFile(str(ROOT/'qml/Veyra/overlay/Hud.qml')))
    settle()
    overlay = window.findChild(QObject, 'radioLyricsOverlay')
    cases = []
    for position in ('right', 'left', 'top', 'bottom'):
        for size in (0, 1, 2):
            for mode in (0, 1, 2):
                music = song()
                for cue in music['cues']:
                    cue['original'] = 'The night keeps rolling over and I am driving down the coastline'
                    cue['translation'] = '沿着这条海岸公路一直向前开，直到天边出现第一道晨光'
                host.setProperty('hudState', dict(active=True, reducedMotion=True, displayMode=mode,
                    music=music, musicPosition=position, musicSize=size,
                    layout=dict(videoRect=QRectF(0,0,1920,1080))))
                settle(300 if not cases else 70)
                items = list(descendants(window.contentItem()))
                viewport = next(x for x in items if x.objectName() == 'lyricsViewport')
                prefix = 'horizontalLyric' if position == 'bottom' else 'verticalLyric'
                rows = [next(x for x in items if x.objectName() == prefix+str(i)) for i in (2,3,4)]
                bounds = QRectF(0,0,viewport.width(),viewport.height())
                for row in rows:
                    if row.opacity()==0:
                        continue
                    for text in row.childItems():
                        if not text.isVisible() or not text.objectName():
                            continue
                        # Include outline and neighbor texture padding, not just the font box.
                        rect = text.mapRectToItem(viewport, QRectF(-3,-3,text.width()+6,text.height()+6))
                        assert bounds.adjusted(-.01,-.01,.01,.01).contains(rect), (position,size,mode,row.objectName(),rect,bounds)
                clipped = capture_overlay(window)
                viewport.setClip(False)
                settle()
                unclipped = capture_overlay(window)
                viewport.setClip(True)
                settle()
                if clipped != unclipped:
                    clipped.save(str(args.out_dir/'clipped-fail.png'))
                    unclipped.save(str(args.out_dir/'unclipped-fail.png'))
                assert clipped == unclipped, (position,size,mode,'viewport cuts rendered pixels')
                cases.append(dict(position=position,size=size,mode=mode,complete_glyphs=True))
                if size == 2 and mode == 2:
                    clipped.save(str(args.out_dir/(position+'.png')))
    # A new current line can expand to bilingual text before the wheel reaches
    # it. Sample intermediate scroll positions deterministically.
    for position in ('left', 'right', 'top'):
        music = song(4)
        for cue in music['cues']:
            cue['original'] = 'The night keeps rolling over and I am driving down the coastline ' * 3
            cue['translation'] = '沿着这条海岸公路一直向前开，直到天边出现第一道晨光' * 3
        host.setProperty('hudState', dict(active=True, reducedMotion=False, displayMode=2,
            music=music, musicPosition=position, musicSize=2,
            layout=dict(videoRect=QRectF(0,0,1920,1080))))
        settle(410)
        overlay.setProperty('animateMoves', False)
        for progress in (0., .1, .3, .5, .7, .9):
            overlay.setProperty('scrollIndex',3+progress)
            items = list(descendants(window.contentItem()))
            viewport = next(x for x in items if x.objectName()=='lyricsViewport')
            bands = []
            for row in items:
                if not row.objectName().removeprefix('verticalLyric').isdigit() or not row.isVisible() or row.opacity()<.12:
                    continue
                ink = []
                for text in row.childItems():
                    if not text.isVisible() or not text.objectName():
                        continue
                    rect = text.mapRectToItem(viewport,QRectF(-3,-3,text.width()+6,text.height()+6))
                    assert -.05<=rect.top() and rect.bottom()<=viewport.height()+.05, (position,progress,row.objectName(),rect)
                    ink.append(rect)
                if ink:
                    bands.append((min(r.top() for r in ink),max(r.bottom() for r in ink)))
            if position in ('left','right'):
                bands.sort()
                assert all(a[1]<=b[0] for a,b in zip(bands,bands[1:])), (position,progress,bands)
            cases.append(dict(position=position,scroll_progress=progress,complete_glyphs=True))
    assert not warnings, warnings
    (args.out_dir/'validation.json').write_text(json.dumps(dict(qt=qVersion(),
        passed=len(cases),cases=cases,warnings=warnings),ensure_ascii=False,indent=2)+'\n')
    print(f'Passed {len(cases)} lyric clipping scenes; Qt {qVersion()}')


if __name__ == '__main__':
    main()
