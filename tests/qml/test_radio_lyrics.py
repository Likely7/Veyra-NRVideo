#!/usr/bin/env python3
"""Render the shipped HUD with real song events, four positions and playback clears."""
import argparse
import json
import os
from pathlib import Path
import sys

os.environ.setdefault('QT_QPA_PLATFORM','offscreen')
os.environ.setdefault('QT_QUICK_BACKEND','software')
os.environ.setdefault('QML_DISABLE_DISK_CACHE','1')
from PySide6.QtCore import QObject,QUrl,QRectF,QEventLoop,QTimer,qVersion
from PySide6.QtGui import QGuiApplication,QFontDatabase,QFont,QFontInfo
from PySide6.QtQml import QQmlApplicationEngine,QJSValue
from PySide6.QtQuick import QQuickItem

ROOT=Path(__file__).resolve().parents[2]


def value(obj,name):
    v=obj.property(name)
    return v.toVariant() if isinstance(v,QJSValue) else v


def settle(ms=70):
    loop=QEventLoop();QTimer.singleShot(ms,loop.quit);loop.exec()


def descendants(item):
    for child in item.childItems():
        yield child
        yield from descendants(child)


def song(index=3,title='Coastline Drive',artist='Demo Artist'):
    rows=[dict(index=i,startSeconds=i*3,endSeconds=i*3+2,
               original=f'Original lyric {i}',translation=f'第{i}句，沿着海岸向前开')
          for i in range(max(0,index-1),min(40,index+2))] if index>=0 else []
    return dict(visible=True,audioId='game-song-01',title=title,artist=artist,currentIndex=index,cues=rows)


def main():
    parser=argparse.ArgumentParser();parser.add_argument('--out-dir',type=Path,required=True)
    parser.add_argument('--font-file',type=Path);args=parser.parse_args()
    args.out_dir.mkdir(parents=True,exist_ok=True)
    app=QGuiApplication([])
    if args.font_file and QFontDatabase.addApplicationFont(str(args.font_file))<0:raise RuntimeError('Cannot load QA font')
    engine=QQmlApplicationEngine();warnings=[]
    engine.warnings.connect(lambda ws:warnings.extend(str(w) for w in ws))
    engine.loadData(b'''import QtQuick
Window { width:1920; height:1080; visible:true; color:"transparent"
    VideoHudHost { objectName:"host"; anchors.fill:parent; active:true }
}''',QUrl.fromLocalFile(str(ROOT/'qml/Veyra/LyricsTest.qml')))
    if not engine.rootObjects(): raise RuntimeError(warnings)
    window=engine.rootObjects()[0];host=window.findChild(QObject,'host')
    host.setProperty('source',QUrl.fromLocalFile(str(ROOT/'qml/Veyra/overlay/Hud.qml')));settle()
    overlay=window.findChild(QObject,'radioLyricsOverlay');radio=window.findChild(QObject,'gameSubCaption')
    checks=[];frames=[]
    def check(name,ok):
        if not ok: raise AssertionError(name)
        checks.append(name)
    def state(lyric_position='right',music=None,active=True,size=(1920,1080),rect=None,**extra):
        w,h=size
        result=dict(active=active,reducedMotion=True,displayMode=2,size=1,music=music,musicPosition=lyric_position,
                    layout=dict(videoRect=rect or QRectF(0,0,w,h),captionRect=QRectF(w*.1,h*.872,w*.8,h*.078),fontPx=27*w/1920))
        result.update(extra)
        return result
    def show(lyric_position='right',music=None,**extra):
        host.setProperty('hudState',state(lyric_position,music,**extra));settle()
    def shot(name):
        image=window.grabWindow();check(name+' renders',not image.isNull())
        check(name+' saves',image.save(str(args.out_dir/name)));frames.append(name)
        return image
    show();check('empty music releases the surface',not value(host,'hasContent'))
    def face(item_name):
        return QFontInfo(value(next(i for i in descendants(overlay) if i.objectName()==item_name and i.isVisible()), 'font'))
    show('right',song())
    zh, en = face('currentVerticalLyric'), face('lyricOriginal3')
    check('default bilingual lyrics use 30px Chinese Regular and 20px English Regular Italic',
          zh.family().startswith('Source Han Sans SC') and en.family().startswith('Roboto Condensed')
          and zh.weight() == en.weight() == QFont.Normal
          and (zh.pixelSize(),en.pixelSize()) == (30,20) and not zh.italic() and en.italic())
    title, artist = face('songTitle'), face('songArtist')
    check('English song titles use Medium and artists use Regular',
          title.family().startswith('Roboto Condensed') and artist.family().startswith('Roboto Condensed')
          and title.weight()==QFont.Medium and artist.weight()==QFont.Normal)
    show('right',song(title='海岸公路',artist='示例歌手'),displayMode=1)
    en, title, artist = (face(n) for n in ('currentVerticalLyric','songTitle','songArtist'))
    check('original-only English uses the same 25px Regular face',
          en.family().startswith('Roboto Condensed') and en.weight()==QFont.Normal and en.pixelSize()==25 and not en.italic())
    check('Chinese song titles use Medium and artists use Regular',
          title.family().startswith('Source Han Sans SC') and artist.family().startswith('Source Han Sans SC')
          and title.weight()==QFont.Medium and artist.weight()==QFont.Normal)
    check('passive overlay does not take input',not overlay.isEnabled() and not overlay.hasActiveFocus())
    for position in ('right','left','top','bottom'):
        show(position,song())
        check(position+' draws actual current lyrics',value(overlay,'hasLyrics') and value(overlay,'currentText')=='第3句，沿着海岸向前开')
        check(position+' metadata rule',value(overlay,'metadataVisible')==(position in ('right','left')))
        if position in ('right','left'):check(position+' short bilingual neighbors fit fully',value(overlay,'rowHeight')*3<=value(overlay,'lyricsRect').height())
        check(position+' surface is visible',value(host,'hasContent'))
        rect=value(overlay,'lyricsBounds')
        check(position+' stays inside video',QRectF(0,0,1920,1080).contains(rect))
        check(position+' avoids original dialogue',not rect.intersects(QRectF(1920*.22,1080*.76,1920*.56,1080*.10)))
        check(position+' avoids minimap',not rect.intersects(QRectF(1920*.02,1080*.76,1920*.17,1080*.21)))
        check(position+' avoids wanted area',not rect.intersects(QRectF(1920*.74,1080*.03,1920*.24,1080*.14)))
        image=shot(position+'.png')
        check(position+' uses a transparent overlay',image.pixelColor(960,540).alpha()==0)
    for position in ('right','left','top','bottom'):
        expected=None
        for w,h in ((1920,1080),(960,540),(480,270),(3840,2160)):
            window.resize(w,h);show(position,song(),size=(w,h))
            rect=value(overlay,'lyricsBounds');normalized=(rect.x()/w,rect.y()/h,rect.width()/w,rect.height()/h)
            if expected is None:expected=normalized
            check(f'{position} {w}x{h} preserves game proportions',all(abs(a-b)<1e-5 for a,b in zip(normalized,expected)))
            name='currentHorizontalLyric' if position=='bottom' else 'currentVerticalLyric'
            item=next(x for x in descendants(window.contentItem()) if x.objectName()==name)
            check(f'{position} {w}x{h} has a current text item',item is not None)
            check(f'{position} {w}x{h} keeps line count',value(item,'lineCount')==1)
            check(f'{position} {w}x{h} keeps the current lyric at regular weight',value(item,'font').weight()==QFont.Normal)
    window.resize(1920,1080)
    show('right',song(-1));check('intro preserves side metadata',value(overlay,'metadataVisible') and not value(overlay,'hasLyrics'))
    show('top',song(-1));check('top intro releases surface',not value(host,'hasContent'))
    show('bottom',song(-1));check('bottom intro releases surface',not value(host,'hasContent'))
    show('right',song(),active=False);check('disabled HUD clears lyrics and metadata',not value(host,'hasContent'))
    show('right',song(),musicEnabled=False);check('lyrics option can disable song HUD',not value(host,'hasContent'))
    for index in range(3,26):
        show('right',song(index))
        model=window.findChild(QObject,'lyricsCueModel')
        check(f'cue {index} cache remains bounded',value(model,'count')<=9)
        check(f'cue {index} selects current line',value(overlay,'currentCueIndex')==index)
    show('right',song(1));check('backward replay uses new window',value(overlay,'currentCueIndex')==1)
    music_caption=dict(visible=True,source='music',original='Original lyric 3',translation='第3句，沿着海岸向前开',audioId='game-song-01')
    show('right',song(),caption=dict(visible=True,channels=[music_caption]))
    check('music caption is not drawn twice',not value(radio,'captionVisible'))
    npc=dict(visible=True,source='npc',original='NPC line',translation='路人的一句话。',audioId='npc-01')
    show('right',song(),caption=dict(visible=True,channels=[music_caption,npc]))
    check('side lyrics suppress NPC captions',not value(radio,'captionVisible') and value(overlay,'hasLyrics'))
    s=state('bottom',song(),caption=dict(visible=True,channels=[npc]));s['position']='belowOfficial';host.setProperty('hudState',s);settle()
    check('bottom lyrics retain priority over NPC captions',not value(radio,'captionVisible') and value(overlay,'hasLyrics'))
    show('left',song(),rect=QRectF(160,90,1600,900))
    check('letterbox geometry uses the video content',QRectF(160,90,1600,900).contains(value(overlay,'lyricsBounds')))
    # Radio speech can be mixed with music. Only shared positions arbitrate.
    speech=dict(visible=True,source='radio',original='The host speaks over this song.',translation='主持人正在这首歌上说话。',audioId='radio-host')
    for mode in (0,1,2):
        for caption_position in ('belowOfficial','top','aboveOfficial'):
            for lyric_position in ('right','left','top','bottom'):
                show(lyric_position,song(3),caption=dict(visible=True,channels=[music_caption,speech,npc]),
                     displayMode=mode,position=caption_position,layout=None)
                conflict=(caption_position,lyric_position) in (('belowOfficial','bottom'),('top','top'))
                label=f'mode {mode} radio {caption_position} lyrics {lyric_position}'
                check(label+' preserves radio speech',value(radio,'captionVisible') and value(radio,'prefix')=='电台：')
                check(label+' displays lyrics exactly when positions differ',overlay.isVisible()!=conflict)
                check(label+' preserves the song while temporarily hidden',value(overlay,'hasTrack'))
                # Let the current line advance behind the radio, then end speech.
                show(lyric_position,song(4),caption=dict(visible=True,channels=[speech]),
                     displayMode=mode,position=caption_position,layout=None)
                check(label+' follows the current lyric while hidden',value(overlay,'currentCueIndex')==4)
                show(lyric_position,song(5),caption=None,displayMode=mode,position=caption_position,layout=None)
                check(label+' resumes current lyrics when speech ends',overlay.isVisible() and value(overlay,'currentCueIndex')==5)
    # Empty/non-renderable speech must never reserve the lyric position.
    for speech_variant in (dict(speech,visible=False),dict(speech,original='',translation='')):
        show('bottom',song(),caption=dict(visible=True,channels=[speech_variant]),position='belowOfficial')
        check('inactive radio does not hide bottom lyrics',overlay.isVisible())
    show('bottom',song(),caption=dict(visible=True,channels=[dict(speech,original='')]),displayMode=1,position='belowOfficial')
    check('unrenderable original-only radio does not hide lyrics',overlay.isVisible())
    show('right',song(),caption=dict(visible=True,channels=[speech]),layout=None)
    shot('radio-bottom-lyrics-right.png')
    show('bottom',song(),caption=dict(visible=True,channels=[speech]),position='belowOfficial',layout=None)
    shot('radio-bottom-priority.png')
    # Independent lyric presets must leave dialogue settings unchanged.
    for preset,(px,english_px,secondary_px) in enumerate(((26,22,17),(30,25,20),(34,28,23))):
        show('right',song(),musicSize=preset)
        check(f'lyric preset {preset} uses {px}/{english_px}/{secondary_px}px',
              value(overlay,'mainFontPx')==px and value(overlay,'englishFontPx')==english_px
              and value(overlay,'englishSecondaryPx')==secondary_px)
        check(f'lyric preset {preset} does not change dialogue size',value(radio,'sizePreset')==1)
    show('right',song(),musicSize=1)
    check('medium is two pixels smaller than the previous 32px',value(overlay,'mainFontPx')==30)
    long_song=song()
    for cue in long_song['cues']:
        cue['original']='The coastline keeps calling through the city lights. '*6
        cue['translation']='我们沿着海岸线一路向前开，城市的灯火仍在远处闪耀。'*6
    for preset in range(3):
        show('right',long_song,musicSize=preset)
        rows=[next(item for item in descendants(window.contentItem())
                   if item.objectName()==f'verticalLyric{i}') for i in (2,3,4)]
        def ink_band(row):
            inset=(row.height()-value(row,'textHeight'))/2
            return row.mapRectToScene(QRectF(0,inset-1,row.width(),value(row,'textHeight')+2))
        previous, current, following = (ink_band(row) for row in rows)
        check(f'long bilingual lyric preset {preset} cannot overlap adjacent rows',
              previous.bottom() <= current.top() and current.bottom() <= following.top())
    # Inspect intermediate geometry; a final screenshot cannot prove scrolling.
    for position in ('right','left','top','bottom'):
        show(position,song(3),reducedMotion=False)
        settle(410)
        def row(number):
            name=('horizontalLyric' if position=='bottom' else 'verticalLyric')+str(number)
            return next(item for item in descendants(window.contentItem()) if item.objectName()==name)
        item=row(3)
        axis='x' if position=='bottom' else 'y'
        before=value(item,axis)
        host.setProperty('hudState',state(position,song(4),reducedMotion=False))
        settle(115)
        middle=value(item,axis)
        mid_index=value(overlay,'scrollIndex')
        check(position+' moves through an intermediate scroll position',3<mid_index<4)
        check(position+' preserves existing delegates during scroll',row(3)==item)
        shot(position+'-scroll-mid.png')
        settle(360)
        after=value(item,axis)
        check(position+' scroll position progresses smoothly',after<middle<before)
        check(position+' completes at the next cue',abs(value(overlay,'scrollIndex')-4)<.001)
        for index in range(5,16):
            host.setProperty('hudState',state(position,song(index),reducedMotion=False));settle(410)
            check(f'{position} cue {index} keeps scrolling after cache pruning',value(overlay,'animateMoves'))
        show(position,song(16),reducedMotion=True)
        check(position+' reduced motion jumps directly to the selected cue',value(overlay,'scrollIndex')==16)
        show(position,song(2),reducedMotion=False)
        check(position+' seek resets without scrolling through old lyrics',value(overlay,'scrollIndex')==2 and not value(overlay,'animateMoves'))
    show('right',None);check('lost match removes stale song information',not value(host,'hasContent'))
    check('no QML warnings',not warnings)
    receipt=dict(qt=qVersion(),checks=checks,passed=len(checks),warnings=warnings,frames=frames,
                 fontFamilies=[value(overlay,'uiFont'),value(overlay,'englishFont')],exactFontLoaded=True)
    (args.out_dir/'validation.json').write_text(json.dumps(receipt,ensure_ascii=False,indent=2)+'\n')
    print(f'Passed {len(checks)} song HUD checks; Qt {qVersion()}')


if __name__=='__main__':main()
