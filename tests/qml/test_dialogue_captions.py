#!/usr/bin/env python3
"""Render NPC dialogue and verify exclusive radio priority through the production HUD."""
import argparse
import json
import os
from pathlib import Path

os.environ.setdefault('QT_QPA_PLATFORM', 'offscreen')
os.environ.setdefault('QT_QUICK_BACKEND', 'software')
from PySide6.QtCore import QObject, QUrl, QPointF, QRectF, QEventLoop, QTimer, qVersion
from PySide6.QtGui import QGuiApplication, QFontDatabase, QFont, QFontInfo
from PySide6.QtQml import QQmlApplicationEngine, QJSValue
from PySide6.QtQuick import QQuickItem

ROOT = Path(__file__).resolve().parents[2]


def value(obj, name):
    result = obj.property(name)
    return result.toVariant() if isinstance(result, QJSValue) else result


def settle():
    loop = QEventLoop()
    QTimer.singleShot(90, loop.quit)
    loop.exec()


def descendants(item):
    for child in item.childItems():
        yield child
        yield from descendants(child)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out-dir', type=Path, required=True)
    parser.add_argument('--font-file', type=Path, help='Private font file for cross-platform QA')
    args = parser.parse_args()
    args.out_dir.mkdir(parents=True, exist_ok=True)
    app = QGuiApplication([])
    if args.font_file and QFontDatabase.addApplicationFont(str(args.font_file)) < 0:
        raise RuntimeError('Cannot load QA font: '+str(args.font_file))
    engine = QQmlApplicationEngine()
    warnings, checks, frames = [], [], []
    engine.warnings.connect(lambda ws: warnings.extend(str(w) for w in ws))
    engine.loadData(b'''import QtQuick
Window { width:1920; height:1080; visible:true; color:"transparent"
    VideoHudHost { objectName:"host"; anchors.fill:parent; active:true }
}''', QUrl.fromLocalFile(str(ROOT/'qml/Veyra/DialogueTest.qml')))
    if not engine.rootObjects():
        raise RuntimeError(warnings)
    window = engine.rootObjects()[0]
    host = window.findChild(QObject, 'host')
    host.setProperty('source', QUrl.fromLocalFile(str(ROOT/'qml/Veyra/overlay/Hud.qml')))
    settle()
    caption = window.findChild(QQuickItem, 'gameSubCaption')
    block = window.findChild(QQuickItem, 'gameSubTextBlock')
    npc = dict(visible=True, source='npc', original='Hey, you left your bag over there.', translation='嘿，你的包落在那边了。')
    radio = dict(visible=True, source='radio', original='Another warm night in Vice City.', translation='罪恶都市，又是一个温暖的夜晚。')

    def check(name, ok):
        if not ok:
            raise AssertionError(name)
        checks.append(name)

    def show(channels, mode=2, position='belowOfficial', active=True, rect=None, **extra):
        state = dict(active=active, displayMode=mode, size=1, position=position,
            reducedMotion=True, caption=dict(visible=True, channels=channels), **extra)
        if rect is not None:
            r = rect
            if position == 'belowOfficial':
                band = QRectF(r.x()+r.width()*.1, r.y()+r.height()*.872, r.width()*.8, r.height()*.078)
            else:
                band = QRectF(r.x()+r.width()*.1, r.y()+r.height()*.468, r.width()*.8, r.height()*.28)
            state['layout'] = dict(videoRect=r, captionRect=band, fontPx=27*min(r.width()/1920, r.height()/1080))
        host.setProperty('hudState', state)
        settle()

    def lines(name):
        return [item for item in descendants(caption) if item.objectName() == name and item.isVisible()]

    def visible_lyric_rows(overlay):
        return [item for item in descendants(overlay) if item.objectName().startswith('verticalLyric')
                and item.objectName() != 'verticalLyricsFlow' and item.isVisible() and item.opacity() > 0]

    def shot(name):
        image = window.grabWindow()
        check(name+' transparent rendering', not image.isNull() and image.pixelColor(960, 540).alpha() == 0)
        check(name+' saved', image.save(str(args.out_dir/name)))
        frames.append(name)

    # The 1440p dialogue reference advances by 32 px per Han character.
    # Include a legacy host projection and bilingual relocation above the native band.
    for source in ('npc', 'radio', 'podcast'):
        for mode, rect, expected in ((0, None, 24), (0, QRectF(0, 0, 2560, 1440), 32),
                                     (2, QRectF(0, 0, 2560, 1440), 32)):
            show([dict(radio, source=source)], mode=mode, rect=rect)
            check(f'{source} medium mode {mode} uses {expected}px',
                  value(lines('gameSubPrimaryLine')[0], 'font').pixelSize() == expected)
    show([npc])
    check('NPC uses the bundled Chinese Medium face with regular English',
          value(caption, 'uiFont') == 'Source Han Sans SC'
          and value(caption, 'stretch') == 1 and value(caption, 'tracking') == 0
          and QFontInfo(value(lines('gameSubPrimaryLine')[0], 'font')).weight() == QFont.Medium
          and value(lines('gameSubOriginalLine')[0], 'font').weight() == QFont.Normal)
    check('NPC uses pale yellow only for its source prefix', value(caption, 'prefix') == '路人：'
          and value(lines('gameSubPrimaryLine')[0], 'text') == '<font color="#f7e6a5">路人：</font>'+npc['translation']
          and value(lines('gameSubPrimaryLine')[0], 'color').name() == '#fafafa')
    check('both dialogue lines draw the stronger black outline',
          all(value(line, 'strongOutline') is True and value(line, 'styleColor').name() == '#000000'
              for name in ('gameSubPrimaryLine', 'gameSubOriginalLine') for line in lines(name)))
    check('NPC bilingual pair is retained', value(caption, 'primary') == npc['translation']
          and value(caption, 'secondary') == npc['original'] and len(lines('gameSubOriginalLine')) == 1)
    check('NPC never infers a speaker identity', '杰森' not in value(lines('gameSubPrimaryLine')[0], 'text'))
    check('NPC remains passive', not caption.isEnabled() and not caption.hasActiveFocus())
    shot('01_npc_bilingual.png')
    show([radio])
    check('radio keeps its existing source label', value(caption, 'prefix') == '电台：')
    check('radio English appears below Chinese', lines('gameSubOriginalLine')[0].mapToScene(QPointF()).y() > lines('gameSubPrimaryLine')[0].mapToScene(QPointF()).y())
    shot('02_radio_bilingual.png')
    def drawn_width(item):
        return item.mapToScene(QPointF(100, 0)).x() - item.mapToScene(QPointF()).x()

    for source in ('radio', 'podcast'):
        show([dict(radio, source=source)])
        primary, original = [lines(name)[0] for name in ('gameSubPrimaryLine', 'gameSubOriginalLine')]
        check(source + ' draws Chinese Medium white at natural width in a bilingual pair',
              value(primary, 'color').name() == '#fafafa'
              and QFontInfo(value(primary, 'font')).weight() == QFont.Medium
              and abs(drawn_width(primary) - 100) < .1
              and value(primary, 'font').letterSpacing() == 0
              and abs(drawn_width(original) - 93) < .1)
        show([dict(radio, source=source, translation='The coast road.', original='沿海公路。')])
        original = lines('gameSubOriginalLine')[0]
        check(source + ' applies the same rule to a Chinese original line',
              abs(drawn_width(original) - 100) < .1
              and QFontInfo(value(original, 'font')).weight() == QFont.Medium
              and value(original, 'color').name() == '#fafafa')
    show([npc], mode=1)
    check('original mode has no translation line', value(caption, 'primary') == npc['original']
          and not lines('gameSubOriginalLine'))
    show([dict(npc, translation='')], mode=0)
    check('missing NPC translation falls back to actual source', value(caption, 'primary') == npc['original'])
    show([dict(npc, original='')], mode=1)
    check('original mode never invents missing source', not value(host, 'hasContent'))
    show([dict(npc, translation='第一行\n第二行 <街角> & 店门')], mode=0)
    markup = value(lines('gameSubPrimaryLine')[0], 'text')
    check('line breaks and literal markup stay safe', '<br/>' in markup and '&lt;街角&gt; &amp;' in markup)
    check('explicit NPC line break is rendered', value(lines('gameSubPrimaryLine')[0], 'lineCount') == 2)
    for channels in ([radio, npc], [npc, radio]):
        show(channels)
        check('radio suppresses NPC regardless of input order', value(caption, 'primary') == radio['translation']
              and value(caption, 'prefix') == '电台：' and npc['translation'] not in value(caption, 'primary'))
    shot('03_radio_priority.png')
    show([dict(radio, source='podcast'), npc])
    check('podcast also suppresses NPC', value(caption, 'prefix') == '播客：' and value(caption, 'primary') == radio['translation'])
    shot('04_podcast_priority.png')
    show([dict(radio, visible=False), npc])
    check('hidden radio does not suppress current NPC', value(caption, 'prefix') == '路人：')
    show([dict(radio, original='', translation=''), npc])
    check('empty radio does not occupy the channel', value(caption, 'prefix') == '路人：')
    show([dict(radio, original=''), npc], mode=1)
    check('original mode never substitutes NPC for an active untranslated radio line', not value(host, 'hasContent'))
    show([npc])
    check('NPC returns from the current snapshot after radio clears', value(caption, 'primary') == npc['translation'])
    for w, h in [(1920, 1080), (960, 540), (480, 270), (3840, 2160)]:
        window.resize(w, h)
        show([npc], mode=0)
        check(f'{w} NPC dialogue fits or hides the whole band', not value(caption, 'captionVisible')
              or block.height()+4 <= value(caption, 'band').height()+.5)
        check(f'{w} NPC dialogue stays below native band', value(caption, 'band').top() >= h*.872-.1)
    window.resize(1920, 1080)
    music = dict(visible=True, audioId='preview-song', title='Coastline Drive', artist='Demo Artist', currentIndex=1,
        cues=[dict(index=0, original='The city lights are fading', translation='城市的灯火渐渐远去'),
              dict(index=1, original='We keep driving by the ocean', translation='我们沿着海岸继续前行'),
              dict(index=2, original='Until the morning comes', translation='直到晨光洒满天际')])
    for index in (1, -1):
        track = dict(music, currentIndex=index, cues=music['cues'] if index >= 0 else [])
        show([npc], music=track, musicPosition='right')
        lyrics = window.findChild(QObject, 'radioLyricsOverlay')
        check('song and instrumental/intro sections suppress NPC', not value(caption, 'captionVisible')
              and value(lyrics, 'hasTrack'))
    show([npc], music=music, musicPosition='right')
    shot('05_song_priority.png')
    legacy_lyric = dict(visible=True, source='music', original=music['cues'][1]['original'],
                        translation=music['cues'][1]['translation'], channel='music')
    for side in ('left', 'right'):
        show([legacy_lyric], music=music, musicPosition=side)
        check(side+' a playing lyric remains in its configured region',
              value(lyrics,'hasLyrics') and not value(caption,'captionVisible'))
        for lingering in (legacy_lyric, dict(legacy_lyric, source='radio')):
            show([lingering], music=None, musicPosition=side)
            check(side+' a lingering lyric never moves into the dialogue band when song state clears',
                  not value(caption,'captionVisible') and not value(host,'hasContent'))
        for channels in ([legacy_lyric, radio], [radio, legacy_lyric]):
            show(channels, musicPosition=side)
            check(side+' missing song snapshot keeps only the dialogue',
                  value(caption, 'primary') == radio['translation'] and value(caption, 'prefix') == '电台：'
                  and not value(lyrics, 'hasTrack'))
        show([legacy_lyric, radio], mode=0, music=music, musicPosition=side)
        check(side+' lyrics and bottom dialogue are both visible in separate bands',
              value(caption, 'captionVisible') and value(caption, 'primary') == radio['translation']
              and value(lyrics, 'hasLyrics') and value(lyrics, 'currentText') == music['cues'][1]['translation']
              and not value(caption, 'band').intersects(value(lyrics, 'lyricsBounds')))
        cues = [dict(c, startSeconds=i*3, endSeconds=i*3+2) for i,c in enumerate(music['cues'])]
        for at, context in ((-0.5,[cues[0]]),(5.4,[cues[1],cues[2]]),(9.0,[cues[2]])):
            gap = dict(music, currentIndex=-1, positionSeconds=at, cues=context)
            show([radio], music=gap, musicPosition=side)
            rows = visible_lyric_rows(lyrics)
            check(f'{side} at {at} keeps context visible without a highlighted lyric',
                  len(rows)==len(context) and all(not value(row,'current') and row.opacity()<.75 for row in rows)
                  and value(lyrics,'currentText')=='')
            check(f'{side} at {at} keeps dialogue and song metadata independent',
                  value(caption, 'primary') == radio['translation'] and value(lyrics, 'metadataVisible'))
        show([], music=gap, musicPosition=side)
        check(side+' dialogue can clear without clearing the dim context',
              not value(caption,'captionVisible') and len(visible_lyric_rows(lyrics))==1)
        show([], music=dict(music,currentIndex=2,cues=cues), musicPosition=side)
        check(side+' highlights only the resumed sung line',
              [value(row,'cueNumber') for row in visible_lyric_rows(lyrics) if value(row,'current')]==[2])
    for position in ('top', 'bottom'):
        show([radio], music=gap, musicPosition=position)
        check(position+' leaves the band free of dim context',
              not value(lyrics,'hasLyrics') and value(caption,'captionVisible'))
    show([legacy_lyric], music=music, musicPosition='bottom')
    check('explicit bottom lyrics still use the lyric overlay only',
          value(lyrics,'horizontal') and value(lyrics,'hasLyrics') and not value(caption,'captionVisible'))
    show([], music=gap, active=False)
    check('pause clears the lyric context together with the song', not value(host,'hasContent'))
    show([npc], music=music, musicPosition='right', musicEnabled=False)
    check('hiding lyrics does not expose unrelated NPC output', not value(caption, 'captionVisible'))
    for track in (dict(music, visible=False), dict(music, audioId='')):
        show([npc], music=track)
        check('inactive music does not occupy NPC channel', value(caption, 'captionVisible'))
    police = dict(visible=True, source='police', original='Unit on scene.', translation='警员已到场。')
    show([npc, police], timeSeconds=20)
    police_item = window.findChild(QObject, 'policeOverlay')
    check('police is independent of radio priority', value(caption, 'prefix') == '路人：'
          and value(police_item, 'captionVisible'))
    shot('06_npc_and_police.png')
    show([npc], rect=QRectF(160, 90, 1600, 900))
    check('NPC honors authoritative letterbox projection', QRectF(160, 90, 1600, 900).contains(value(caption, 'band')))
    show([npc], active=False)
    check('inactive HUD immediately clears all dialogue', not value(host, 'hasContent'))
    show([])
    check('cleared snapshot releases the surface', not value(host, 'hasContent'))
    check('no QML warnings', not warnings)
    result = dict(qt=qVersion(), passed=len(checks), checks=checks, frames=frames, fontFamily=value(caption, 'uiFont'),
                  exactFontLoaded=args.font_file is not None,
                  qmlWarnings=warnings, demoDialogue=True, nativeWindowsD3DTested=False)
    (args.out_dir/'validation.json').write_text(json.dumps(result, ensure_ascii=False, indent=2)+'\n')
    window.hide()
    print(f'Passed {len(checks)} dialogue checks; Qt {qVersion()}')


if __name__ == '__main__':
    main()
