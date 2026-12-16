#!/usr/bin/env python3
"""Render the shipped HUD with real song events, four positions and playback clears."""
import argparse
import json
import sqlite3
from contextlib import closing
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


def capture_overlay(window):
    # Native-window grabs can flatten alpha on software/offscreen platforms.
    # Read the actual rendered HUD item, as the player composites this layer.
    result=window.contentItem().grabToImage()
    if result is None: raise RuntimeError('Cannot capture the HUD item')
    if result.image().isNull():
        loop=QEventLoop();result.ready.connect(loop.quit)
        QTimer.singleShot(3000,loop.quit);loop.exec()
    image=result.image()
    if image.isNull(): raise RuntimeError('HUD item capture timed out')
    return image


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
    parser.add_argument('--mission-db',type=Path,help='Check every story cue from a built music.sqlite language pack')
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
        image=capture_overlay(window);check(name+' renders',not image.isNull())
        check(name+' saves',image.save(str(args.out_dir/name)));frames.append(name)
        return image
    show();check('empty music releases the surface',not value(host,'hasContent'))
    def visible_item(item_name):
        return next(i for i in descendants(overlay) if i.objectName()==item_name and i.isVisible())
    def face(item_name):
        return QFontInfo(value(visible_item(item_name), 'font'))
    show('right',song())
    zh, en = face('currentVerticalLyric'), face('lyricOriginal3')
    check('default bilingual lyrics use 30px Chinese Medium and 20px English Regular Italic',
          zh.family().startswith('Source Han Sans SC') and en.family().startswith('Roboto Condensed')
          and zh.weight() == QFont.Medium and en.weight() == QFont.Normal
          and (zh.pixelSize(),en.pixelSize()) == (30,20) and not zh.italic() and en.italic())
    title, artist = face('songTitle'), face('songArtist')
    check('English song titles use Medium and artists use Regular',
          title.family().startswith('Roboto Condensed') and artist.family().startswith('Roboto Condensed')
          and title.weight()==QFont.Medium and artist.weight()==QFont.Normal)
    show('right',song(title='海岸公路',artist='示例歌手'),displayMode=1)
    en, title, artist = (face(n) for n in ('currentVerticalLyric','songTitle','songArtist'))
    check('original-only English uses the same 25px Regular face',
          en.family().startswith('Roboto Condensed') and en.weight()==QFont.Normal and en.pixelSize()==25 and not en.italic())
    check('Chinese song titles and artists use Medium',
          title.family().startswith('Source Han Sans SC') and artist.family().startswith('Source Han Sans SC')
          and title.weight()==artist.weight()==QFont.Medium)
    reverse = song()
    reverse['cues'][1].update(translation='Along the coast', original='沿着海岸向前开')
    show('right', reverse)
    check('Chinese original uses Medium below a Regular English translation',
          face('currentVerticalLyric').weight() == QFont.Normal and face('lyricOriginal3').weight() == QFont.Medium)
    check('passive overlay does not take input',not overlay.isEnabled() and not overlay.hasActiveFocus())
    for position in ('right','left','top','bottom'):
        show(position,song())
        check(position+' draws actual current lyrics',value(overlay,'hasLyrics') and value(overlay,'currentText')=='第3句，沿着海岸向前开')
        check(position+' metadata rule',value(overlay,'metadataVisible')==(position in ('right','left')))
        if position in ('right','left'):
            previous,following=(next(x for x in descendants(overlay) if x.objectName()==f'verticalLyric{i}') for i in (2,4))
            check(position+' keeps both short-cue neighbors subdued',0<previous.opacity()<following.opacity()<1)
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
            check(f'{position} {w}x{h} keeps the current Chinese lyric at medium weight',value(item,'font').weight()==QFont.Medium)
    window.resize(1920,1080)
    wrap_song=song(title='沿着海岸线穿过夜色去看城市灯火')
    current_cue=wrap_song['cues'][1]
    current_cue['translation']='沿着海岸线穿过夜色去看城市灯火'
    current_cue['original']='We follow the coastline through the night to see the city lights.'
    for position in ('right','left'):
        show(position,wrap_song)
        lyric, metadata=(value(overlay,n) for n in ('lyricsBounds','metadataBounds'))
        check(position+' lyrics and metadata share a 360px column',lyric.width()==metadata.width()==360 and lyric.x()==metadata.x())
        margin=lyric.left() if position=='left' else 1920-lyric.right()
        check(position+' retains its edge margin',abs(margin-28.8)<.01)
        for name in ('currentVerticalLyric','lyricOriginal3','songTitle'):
            item=visible_item(name)
            check(position+' '+name+' wraps without truncation',value(item,'lineCount')==2 and not value(item,'truncated'))
        shot(position+'-wrapped.png')
    scene_song=dict(song(3), audioId='mission:game-song-01', lyricsSource='mission')
    scene_song['cues'][1]['translation']='走过这段长路\n也记得那片海'
    show('right',scene_song)
    check('scene shows only the current lyric in the central band',
          value(visible_item('missionLyricPrimary'),'lineCount')==2
          and visible_item('missionLyricOriginal') and not value(overlay,'metadataVisible')
          and not any(i.isVisible() for i in descendants(overlay) if i.objectName()=='neighborLyric'))
    check('scene band leaves original game dialogue clear',value(overlay,'lyricsBounds').bottom()<=1080*.748+.1)
    viewport = visible_item('lyricsViewport')
    for name in ('missionLyricPrimary', 'missionLyricOriginal'):
        label = visible_item(name)
        bounds = label.mapRectToItem(viewport, label.boundingRect())
        check(name+' fits without clipping',bounds.top() >= 2 and bounds.bottom() <= viewport.height()-2
              and bounds.left() >= 2 and bounds.right() <= viewport.width()-2 and not value(label,'truncated'))
    shot('mission-lyrics.png')
    if args.mission_db:
        takes = {}
        with closing(sqlite3.connect(args.mission_db.resolve().as_uri()+'?mode=ro',uri=True)) as db:
            for key, *row in db.execute(
                    "SELECT audio_id,a,b,src,zh,speaker FROM subtitle_cue "
                    "WHERE audio_id GLOB 'mission_edit_*' OR audio_id GLOB 'mission_scene_*' "
                    "ORDER BY audio_id,a"):
                takes.setdefault(key.split('_',2)[2], []).append(row)
        check('music language pack contains story cues', bool(takes))
        for take, rows in takes.items():
            data = dict(song(), audioId='mission:'+take, lyricsSource='mission')
            for i, (a, b, src, zh, _) in enumerate(rows):
                data.update(currentIndex=i, positionSeconds=a, cues=[
                    dict(index=i,startSeconds=a,endSeconds=b,original=src,translation=zh)])
                host.setProperty('hudState', state('left',data))
                settle(40 if i == 0 else 1)
                viewport = visible_item('lyricsViewport')
                bounds = value(overlay, 'lyricsBounds')
                check(f'{take}/{i} avoids native dialogue and video edges',
                      bounds.left()>=0 and bounds.right()<=1920 and bounds.top()>=0 and bounds.bottom()<=1080
                      and (bounds.bottom()<=808 or bounds.top()>=928))
                for label_name in (['missionLyricPrimary','missionLyricOriginal'] if zh and src and zh!=src
                                   else ['missionLyricPrimary']):
                    label=visible_item(label_name)
                    rect=label.mapRectToItem(viewport,label.boundingRect())
                    check(f'{take}/{i} {label_name} is complete',
                          rect.top()>=1 and rect.bottom()<=viewport.height()-1
                          and rect.left()>=1 and rect.right()<=viewport.width()-1 and not value(label,'truncated'))
                if i == 0:
                    shot('mission-'+take+'.png')
    show('left',dict(song(),audioId='mission:03',lyricsSource='mission'),displayMode=1)
    check('original-only mode uses horizontal source even for a vertical Chinese layout',
          value(visible_item('missionLyricPrimary'),'text')=='Original lyric 3'
          and not any(i.isVisible() for i in descendants(overlay) if i.objectName()=='missionLyricOriginal'))
    for w,h in ((1920,1080),(960,540),(480,270),(3840,2160)):
        window.resize(w,h)
        show('left',dict(song(),audioId='mission:01b',lyricsSource='mission'),size=(w,h))
        bounds = value(overlay,'lyricsBounds')
        check(f'story layout follows the video at {w}x{h}: {bounds}',
              abs(bounds.right()*1920/w - 1786)<1 and bounds.top()/h>=.86 and bounds.bottom()/h<=.95)
    window.resize(1920,1080)
    show('right',dict(song(),audioId='mission:01',lyricsSource='mission'),musicEnabled=False)
    check('music switch also hides story lyrics',not value(host,'hasContent'))
    show('right',dict(song(-1),lyricsSource='mission'))
    check('scene instrumentals do not show surrounding lines or metadata',not value(host,'hasContent'))
    show('right',song(3))
    check('the same track returns to ordinary side lyrics without scene proof',
          not value(overlay,'cinematic') and value(overlay,'metadataVisible')
          and visible_item('currentVerticalLyric'))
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
                conflict=((caption_position,lyric_position)==('top','top')
                          or (mode != 2 and (caption_position,lyric_position)==('belowOfficial','bottom')))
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
    show('bottom',song(),caption=dict(visible=True,channels=[speech]),displayMode=0,position='belowOfficial',layout=None)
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
    def ink_band(row):
        inset=(row.height()-value(row,'textHeight'))/2
        return row.mapRectToScene(QRectF(0,inset-1,row.width(),value(row,'textHeight')+2))
    for preset in range(3):
        show('right',long_song,musicSize=preset)
        rows=[next(item for item in descendants(window.contentItem())
                   if item.objectName()==f'verticalLyric{i}') for i in (2,3,4)]
        check(f'oversized bilingual lyric preset {preset} yields the space to the current sentence',
              rows[0].opacity()==rows[2].opacity()==0
              and value(overlay,'lyricsBounds').adjusted(-.01,-.01,.01,.01).contains(ink_band(rows[1])))
    # This 24-character cue previously elided at the default size in 360 px.
    moderate=song()
    moderate['cues'][1]['translation']='今晚沿着海岸公路一直开直到清晨我们再一起回到熟悉'
    moderate['cues'][1]['original']='The sun will rise when the night is over'
    long_pair=song()
    long_pair['cues'][1]['translation']='我们沿着没有路灯的海岸一路往前开经过最后一座桥等第一道晨光慢慢照亮海面再把车窗摇下来'
    long_pair['cues'][1]['original']='We drove along the unlit coast, passed the last bridge, and waited for the first light to reach the water before rolling down the windows.'
    long_neighbor=song()
    for language in ('translation','original'):
        long_neighbor['cues'][2][language]=long_pair['cues'][1][language]
    for position in ('right','left'):
        show(position,long_neighbor)
        next_row=visible_item('verticalLyric4')
        next_texts=[x for x in next_row.childItems() if x.objectName() in ('neighborLyric','lyricOriginal4')]
        check(position+' shows the long next lyric with one elided line per language',
              next_row.opacity()>0 and len(next_texts)==2
              and all(x.isVisible() and value(x,'lineCount')==1 and value(x,'truncated') for x in next_texts))
        centers=[]
        for name,fixture in (('short',song()),('medium',moderate),('long',long_pair)):
            show(position,fixture)
            main,original=(visible_item(n) for n in ('currentVerticalLyric','lyricOriginal3'))
            centers.append(ink_band(main.parentItem()).center().y())
            check(f'{position} {name} retains both languages',not value(main,'truncated') and not value(original,'truncated'))
            if name=='medium':check(position+' former two-line regression wraps to three',value(main,'lineCount')==3)
            if name=='long':
                following=next(x for x in descendants(overlay) if x.objectName()=='verticalLyric4')
                check(position+' long pair removes the next preview',following.opacity()==0)
                shot(position+'-long-focus.png')
        check(position+' steady reading center is independent of text height',max(centers)-min(centers)<.01)
    # With a longer cue, the same text first elides and then scrolls to the
    # remainder. This is a display transition, not a change of cue.
    continuation_song=song()
    continuation_song['cues'][1].update(
        translation=long_pair['cues'][1]['translation'],
        original=long_pair['cues'][1]['original'],
        endSeconds=12.0)
    continuation_song['positionSeconds']=9.1
    show('right',continuation_song,reducedMotion=False)
    continuation=visible_item('lyricContinuation')
    preview=[x for x in descendants(continuation) if x.objectName()=='lyricContinuationPreview']
    full=[x for x in descendants(continuation) if x.objectName()=='lyricContinuationText']
    check('long bilingual cue starts with two elided previews',len(preview)==len(full)==2
          and all(x.isVisible() and value(x,'lineCount')==2 and value(x,'truncated') for x in preview))
    current,following=(visible_item('verticalLyric'+str(i)) for i in (3,4))
    following_top=ink_band(following).top()
    check('both languages of the next cue fit below the fixed reading area',
          following.opacity()>0 and following_top>ink_band(current).bottom()
          and visible_item('lyricOriginal4').parentItem()==following)
    shot('right-continuation-start.png')
    available=value(continuation,'availableMs')
    refreshed=dict(continuation_song,positionSeconds=9.3)
    show('right',refreshed,reducedMotion=False)
    check('recognition refresh keeps the same reading budget',
          visible_item('lyricContinuation')==continuation and value(continuation,'availableMs')==available)
    intermediate=False
    for _ in range(120):
        if 0<value(continuation,'progress')<1:
            intermediate=True
            break
        settle(20)
    check('the remaining text scrolls upward from below the preview',
          intermediate and all(x.isVisible() and x.y()<0 for x in full))
    check('scrolling does not promote a different cue',
          value(overlay,'currentCueIndex')==3 and value(overlay,'scrollIndex')==3)
    settle(500)
    check('both complete original texts remain in the scroll, with the endings visible',
          value(continuation,'progress')==1 and
          [value(x,'text') for x in full]==[continuation_song['cues'][1][k] for k in ('translation','original')]
          and all(abs(x.y()+x.height()-x.parentItem().height())<.01 for x in full))
    check('continuation leaves the next cue in the same position',
          following.opacity()>0 and abs(ink_band(following).top()-following_top)<.01)
    check('long-cue continuation gives priority to its next preview',
          visible_item('verticalLyric2').opacity()==0)
    shot('right-continuation-end.png')
    show('right',continuation_song,reducedMotion=True)
    check('reduced motion keeps the static current lyric',visible_item('currentVerticalLyric').isVisible()
          and not any(x.isVisible() and x.objectName()=='lyricContinuation' for x in descendants(overlay)))
    show('left',dict(continuation_song,positionSeconds=11.0),reducedMotion=False)
    check('joining near the end does not start a rushed scroll',visible_item('currentVerticalLyric').isVisible())
    overlong=dict(continuation_song,audioId='long-continuation',
                  cues=[dict(cue) for cue in continuation_song['cues']])
    for language in ('translation','original'):
        overlong['cues'][1][language]*=2
    show('left',overlong,reducedMotion=False)
    current,following=(visible_item('verticalLyric'+str(i)) for i in (3,4))
    check('next preview fits even when the complete lyric exceeds the column',
          not value(overlay,'sidePairFits') and value(current,'readingContinuation') and following.opacity()>0
          and ink_band(following).top()>ink_band(current).bottom()
          and value(overlay,'lyricsBounds').adjusted(-.01,-.01,.01,.01).contains(ink_band(following)))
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
    fast=song(4)
    fast['cues'][1].update(startSeconds=12.0,endSeconds=12.24)
    show('right',song(3),reducedMotion=False)
    host.setProperty('hudState',state('right',fast,reducedMotion=False))
    settle(160)
    check('fast lyrics finish the roll within the short cue',
          95<=value(overlay,'sideScrollDuration')<=105 and value(overlay,'scrollIndex')==4)
    show('right',None);check('lost match removes stale song information',not value(host,'hasContent'))
    check('no QML warnings',not warnings)
    receipt=dict(qt=qVersion(),checks=checks,passed=len(checks),warnings=warnings,frames=frames,
                 fontFamilies=[value(overlay,'uiFont'),value(overlay,'englishFont')],exactFontLoaded=True)
    (args.out_dir/'validation.json').write_text(json.dumps(receipt,ensure_ascii=False,indent=2)+'\n')
    print(f'Passed {len(checks)} song HUD checks; Qt {qVersion()}')


if __name__=='__main__':main()
