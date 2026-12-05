#!/usr/bin/env python3
"""Real Qt Quick shared-subtitle checks and transparent-window contract checks.

Run: uv run --with PySide6-Essentials python3 tests/qml/test_video_overlay.py
These tests do not load the Windows video engine or claim native D3D acceptance.
"""
import argparse
import json
import os
import sys
from pathlib import Path

os.environ.setdefault('QT_QPA_PLATFORM', 'offscreen')
os.environ.setdefault('QT_QUICK_BACKEND', 'software')
from PySide6.QtCore import (QObject, Property, Signal, Slot, QUrl, QRectF,
                           QEventLoop, QTimer, Qt, qVersion)
from PySide6.QtGui import QGuiApplication, QFontDatabase
from PySide6.QtQml import QQmlApplicationEngine, QJSValue
from PySide6.QtQuick import QQuickItem, QQuickWindow  # register metatypes

ROOT = Path(__file__).resolve().parents[2]


def value(obj, name):
    v = obj.property(name)
    return v.toVariant() if isinstance(v, QJSValue) else v


def wait(ms=60):
    loop = QEventLoop()
    # A coarse singleShot may wake up early by 5% for multi-second intervals,
    # before the production QML page timer has actually reached its deadline.
    timer = QTimer()
    timer.setSingleShot(True)
    timer.setTimerType(Qt.PreciseTimer)
    timer.timeout.connect(loop.quit)
    timer.start(ms)
    loop.exec()


class Bridge(QObject):
    snapshotChanged = Signal()
    preferencesChanged = Signal()
    subtitlesChanged = Signal()
    compareChanged = Signal()
    captionChanged = Signal()
    recordingChanged = Signal()
    def __init__(self):
        super().__init__()
        self.caption = dict(visible=True, source='radio', original='Hello, Vice City.', translation='你好，罪恶都市。')
        self.enabled = True
        self.hud_source = QUrl.fromLocalFile(str(ROOT/'qml/Veyra/overlay/Hud.qml'))
        self.calls = 0
        self.include_hud = False
        self.recorded_states = []
    @Property('QVariantMap', notify=captionChanged)
    def gameSubCaption(self): return self.caption
    @Property('QVariantMap', notify=recordingChanged)
    def recordingState(self): return dict(includeGameSubHud=self.include_hud)
    @Slot('QVariantMap')
    def updateRecordingHud(self, state): self.recorded_states.append(state)
    @Property('QVariantMap', notify=captionChanged)
    def gameSubMusic(self): return {}
    @Property('QVariantMap', notify=captionChanged)
    def gameSubPolice(self): return dict(status={}, timeSeconds=0.)
    @Property(bool, notify=snapshotChanged)
    def hasSource(self): return True
    @Property(bool, notify=captionChanged)
    def gameSubEnabled(self): return self.enabled
    @gameSubEnabled.setter
    def gameSubEnabled(self, enabled):
        self.enabled = enabled
        self.captionChanged.emit()
    @Property(QUrl, notify=captionChanged)
    def gameSubHudSource(self): return self.hud_source
    @Property(int, constant=True)
    def gameSubDisplayMode(self): return 0
    @Property('QVariantMap', constant=True)
    def preferences(self): return dict(gameSubSize=1, gameSubPosition=0)
    @Property(int, constant=True)
    def subtitleBottomInset(self): return 0
    @Property(bool, constant=True)
    def reducedMotion(self): return True
    @Slot(str, str)
    def logUi(self, category, text): pass
    @Slot(float, float, float, result='QVariantMap')
    def videoOverlayLayout(self, w, h, ratio):
        self.calls += 1
        return dict(videoRect=QRectF(0,0,w,h), captionRect=QRectF(w*.1,h*.872,w*.8,h*.078),fontPx=27*min(w/1920,h/1080))


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--out-dir',type=Path,default=Path('/tmp/veyra-overlay-tests'))
    parser.add_argument('--font-file',type=Path,help='Private subtitle font for cross-platform QA')
    args=parser.parse_args()
    args.out_dir.mkdir(parents=True,exist_ok=True)
    app=QGuiApplication(sys.argv)
    if args.font_file and QFontDatabase.addApplicationFont(str(args.font_file))<0:
        raise RuntimeError('Cannot load QA font: '+str(args.font_file))
    engine=QQmlApplicationEngine()
    warnings=[]
    engine.warnings.connect(lambda ws:warnings.extend(str(w) for w in ws))
    engine.loadData(b'''import QtQuick
import "overlay" as Display
Window {
    width: 1920; height: 1080; visible: true; color: "transparent"
    Display.VideoOverlayLayer { objectName: "testLayer"; anchors.fill: parent; reducedMotion: true }
}''',QUrl.fromLocalFile(str(ROOT/'qml/Veyra/OverlayTest.qml')))
    if not engine.rootObjects(): raise RuntimeError(warnings)
    win=engine.rootObjects()[0]
    layer=win.findChild(QObject,'testLayer')
    radio=win.findChild(QObject,'gameSubCaption')
    police=win.findChild(QObject,'policeOverlay')
    band=win.findChild(QObject,'gameSubBand')
    block=win.findChild(QObject,'gameSubTextBlock')
    primary=win.findChild(QObject,'gameSubPrimaryLine')
    checks=[]; frames=[]
    def check(name,ok):
        if not ok: raise AssertionError(name)
        checks.append(name)
    def caption(original='Hello, Vice City.',translation='你好，罪恶都市。',source='radio',**extra):
        layer.setProperty('gameSubCaption',dict(visible=True,original=original,translation=translation,source=source,**extra))
        wait()
    def shot(name):
        wait(180)
        image=win.grabWindow()
        check(name+' nonempty image',not image.isNull())
        check(name+' saved',image.save(str(args.out_dir/name)))
        frames.append(name)
        return image
    check('empty channels release surface',not value(layer,'hasContent'))
    caption()
    check('translation first',value(radio,'primary')=='你好，罪恶都市。')
    check('radio prefix',value(radio,'prefix')=='电台：')
    check('radio visible',value(radio,'captionVisible') and value(layer,'hasContent'))
    check('passive display',not layer.isEnabled() and not layer.hasActiveFocus())
    check('below native band',value(radio,'band').top()>=1080*.872-.01)
    image=shot('01_radio_translation_alpha.png')
    check('transparent background',image.pixelColor(960,540).alpha()==0 and image.pixelColor(193,944).alpha()==0)
    layer.setProperty('gameSubDisplayMode',1);wait()
    check('original-only mode',value(radio,'primary')=='Hello, Vice City.' and not value(radio,'secondary'))
    caption(original='',translation='仅有译文')
    check('original-only no false translation fallback',not value(radio,'captionVisible') and not value(layer,'hasContent'))
    layer.setProperty('gameSubDisplayMode',0);wait()
    caption(translation='')
    check('missing translation falls back to original',value(radio,'primary')=='Hello, Vice City.')
    layer.setProperty('gameSubDisplayMode',2);wait()
    caption(source='podcast')
    check('bilingual text retained',value(radio,'primary')=='你好，罪恶都市。' and value(radio,'secondary')=='Hello, Vice City.')
    check('podcast prefix',value(radio,'prefix')=='播客：')
    shot('02_podcast_bilingual_alpha.png')
    check('bilingual block fits band',value(block,'height')+4<=value(band,'height')+.5)
    caption(original='same',translation='same')
    check('duplicate line suppressed',not value(radio,'secondary'))
    caption(translation='A < B & C > D')
    check('literal text escaped', 'A &lt; B &amp; C &gt; D' in value(primary,'text'))
    caption(translation='这是一条需要换行并按可用空间截断的很长字幕。'*30)
    check('long subtitle respects line limit',value(primary,'lineCount')<=value(radio,'primaryLines') and value(primary,'truncated'))
    check('long subtitle fits band',value(block,'height')+4<=value(band,'height')+.5)
    caption(original='',translation='')
    check('empty text hidden',not value(layer,'hasContent'))
    caption()
    layer.setProperty('gameSubCaption',dict(visible=False,original='old',translation='旧字幕',source='radio'));wait()
    check('pause/source clear hides display',not value(layer,'hasContent'))
    caption(source='police')
    check('police source routes into police strip',not value(radio,'captionVisible') and value(police,'captionVisible'))
    check('police text uses display mode',value(police,'captionDisplayPlain')=='你好，罪恶都市。')
    check('police bilingual source',value(police,'captionShowEnglish'))
    caption(source='police',speakerRole='dispatcher')
    check('explicit central dispatcher role reaches police caption',value(police,'captionSpeakerLabel')=='调度中心')
    caption(source='police',speakerRole='officer')
    check('explicit officer role reaches police caption',value(police,'captionSpeakerLabel')=='警员')
    caption(source='police',speakerRole='unclassified')
    check('unclassified voice is not guessed',value(police,'captionSpeakerLabel')=='警频')

    shot('03_police_caption_alpha.png')
    caption(source='police',translation='警用频道的长句必须遵守所选窗口的行数限制。'*30)
    policeLine=police.findChild(QObject,'policeCaptionPrimaryLine')
    plates=[x for x in police.findChildren(QObject,'policeCaptionPlate') if value(x,'active')]
    activePlate=plates[0]
    pages=value(activePlate,'pages')
    check('long police caption uses two-line pages',len(pages)>1 and value(policeLine,'lineCount')<=2 and not value(policeLine,'truncated'))
    check('pages preserve full original translation',''.join(p['source'] for p in pages)==value(police,'captionDisplayPlain'))
    layer.setProperty('gameSubCaption',dict(visible=True,source='mixed',original='joined',translation='不应整段显示',channels=[
        dict(visible=True,source='police',original='Suspect is heading north.',translation='嫌犯正向北行驶。'),
        dict(visible=True,source='radio',original='Welcome back to Vice City.',translation='欢迎回到罪恶都市。')]))
    wait()
    check('simultaneous radio and police visible',value(radio,'captionVisible') and value(police,'captionVisible'))
    check('channels retain their own text',value(radio,'primary')=='欢迎回到罪恶都市。' and value(police,'captionDisplayPlain')=='嫌犯正向北行驶。')
    shot('06_simultaneous_channels_alpha.png')
    layer.setProperty('gameSubDisplayMode',1);wait()
    check('police original-only mode',value(police,'captionDisplayPlain')=='Suspect is heading north.')
    layer.setProperty('gameSubDisplayMode',2)
    layer.setProperty('policeStatus',dict(visual=dict(state='lost',updatedAt=0),location=dict(place='滨海车道',source='officer',updatedAt=0),mobility=dict(description='红色轿车',updatedAt=0)))
    layer.setProperty('policeCaption',dict(visible=True,text='各单位注意，嫌犯已驶入滨海车道。'))
    caption(source='radio')
    layer.setProperty('gameSubPosition','top');wait()
    check('top GameSub moves police strip',value(police,'relocateCaptionAboveNative'))
    shot('04_shared_top_and_hud_alpha.png')
    layer.setProperty('gameSubPosition','aboveOfficial');wait()
    check('above official stays out of native reserve',value(radio,'band').bottom()<=1080*.748+.1)
    check('above official restores police strip',not value(police,'relocateCaptionAboveNative'))
    layer.setProperty('policeCaption',None);layer.setProperty('policeStatus',None)
    # Clothing belongs to a reported person, never to the whole police channel.
    def descendants(item):
        for child in item.childItems():
            yield child
            yield from descendants(child)
    def person_rows():
        return [x for x in descendants(police) if x.objectName()=='policeAppearanceRow']
    def row_text(row,name):
        item=next(x for x in descendants(row) if x.objectName()==name)
        return value(item,'text')
    def people_state(people,**extra):
        layer.setProperty('policeStatus',dict(appearances=people,**extra));wait()
    a=dict(subjectId='suspect_a',name='杰森',description='蓝色上衣 · 黑帽',updatedAt=0)
    b=dict(subjectId='suspect_b',name='露西娅',description='红色外套 · 深色长裤',updatedAt=4)
    layer.setProperty('currentTimeSec',20.)
    people_state([a,b])
    rows=person_rows()
    check('two reported people produce two rows',len(rows)==2)
    check('unconfirmed names withheld',[row_text(r,'policeAppearanceSubject') for r in rows]==['嫌犯 A','嫌犯 B'])
    check('person clothing clocks remain independent',[row_text(r,'policeAppearanceAge') for r in rows]==['20秒前','16秒前'])
    a=dict(a,identityConfirmed=True);b=dict(b,identityConfirmed=True)
    people_state([a,b]);rows=person_rows()
    check('confirmed names label the right rows',[row_text(r,'policeAppearanceSubject') for r in rows]==['杰森','露西娅'])
    check('identity does not refresh clothing timestamps',[value(r,'updatedAt') for r in rows]==[0.,4.])
    layer.setProperty('currentTimeSec',24.)
    updated_a=dict(a,description='深灰色上衣 · 未戴帽',marking='衣物有染料标记',updatedAt=24)
    people_state([updated_a,b]);rows=person_rows()
    check('one person changes without overwriting the other',[row_text(r,'policeAppearanceDescription') for r in rows]==['深灰色上衣 · 未戴帽','红色外套 · 深色长裤'])
    check('updated person alone gets fresh age',[row_text(r,'policeAppearanceAge') for r in rows]==['刚刚','20秒前'])
    check('surface markings stay out of compact clothing view', all(not next(x for x in descendants(r) if x.objectName()=='policeAppearanceMarking').isVisible() for r in rows))
    layer.setProperty('policeCaption',dict(visible=True,provisional=True,text='候选录音：露西娅可能穿白色上衣'))
    wait()
    check('candidate subtitle cannot change either outfit',[row_text(r,'policeAppearanceDescription') for r in person_rows()]==['深灰色上衣 · 未戴帽','红色外套 · 深色长裤'])
    layer.setProperty('policeCaption',None)
    people_state([b,updated_a]);rows=person_rows()
    check('reordered people retain identity and garment association',[row_text(r,'policeAppearanceSubject') for r in rows]==['杰森','露西娅'] and value(rows[1],'updatedAt')==4.)
    people_state([b]);rows=person_rows()
    check('only one reported person creates no second placeholder',len(rows)==1 and row_text(rows[0],'policeAppearanceSubject')=='露西娅')
    people_state([dict(subjectId='suspect_b',description='红色外套',updatedAt=4)])
    check('only suspect B is not relabeled as suspect A',row_text(person_rows()[0],'policeAppearanceSubject')=='嫌犯 B')
    people_state([dict(description='白色上衣',name='杰森',updatedAt=15)])
    check('unattributed outfit never acquires a protagonist name',row_text(person_rows()[0],'policeAppearanceSubject')=='未归属')
    people_state([a,dict(b,updatedAt=25)])
    check('future second-person report remains hidden',len(person_rows())==1)
    layer.setProperty('currentTimeSec',70.)
    people_state([a,b]);rows=person_rows()
    check('silence preserves both known outfits',len(rows)==2 and [value(r,'updatedAt') for r in rows]==[0.,4.])
    layer.setProperty('policeStatus',dict(appearance=dict(description='旧单人描述',updatedAt=0)));wait()
    check('legacy single report stays unattributed',len(person_rows())==1 and row_text(person_rows()[0],'policeAppearanceSubject')=='未归属')
    people_state([],appearance=dict(description='已清除的旧描述',updatedAt=0))
    check('explicit empty people list clears legacy aggregate',not person_rows() and not value(police,'hasAnyStatus'))
    # Review regressions: retain report meaning and independent clocks.
    layer.setProperty('currentTimeSec',60.)
    for st,label in [('lost','失去目视'),('visual','报告目视')]:
        people_state([],visual=dict(state=st,updatedAt=8))
        check('stale '+st+' retains last state and glyph',value(police,'visualHeadline')=='末次：'+label
              and value(police,'visualIconState')==st and not value(police,'isVisualConfirmed'))
    layer.setProperty('currentTimeSec',20.)
    people_state([],visual=dict(state='lost',updatedAt=8),search=dict(state='active',updatedAt=8))
    check('simultaneous lost and search share a compact row',value(police,'mergeSearch')
          and not police.findChild(QObject,'policeSearchDetail').isVisible())
    people_state([],visual=dict(state='lost',updatedAt=8),search=dict(state='active',updatedAt=12))
    check('different search timestamp remains independently visible',value(police,'mergeSearch')
          and not value(police,'searchSharesClock') and police.findChild(QObject,'policeSearchDetail').isVisible())
    people_state([],tracker=dict(state='lost',hasNewLocation=False,updatedAt=14))
    check('tracker-only report has no standalone HUD',not value(police,'hasAnyStatus') and police.findChild(QObject,'policeTrackerStrip') is None)
    people_state([],tracker=dict(state='restored',hasNewLocation=False,updatedAt=19))
    check('restored tracker does not create a redundant status bar',not value(police,'hasAnyStatus'))
    people_state([],tracker=dict(state='restored',hasNewLocation=False,updatedAt=19),
                 mobility=dict(description='新通报的蓝色皮卡',updatedAt=19))
    check('fresh vehicle is independent of tracker coordinates',value(police,'mobilityInk')==value(police,'cInkPrimary'))
    for source in ['tracker','cctv']:
        people_state([],visual=dict(state='lost',updatedAt=8),location=dict(place='滨海车道北段',source=source,updatedAt=19))
        check(source+' new location stays salient without restoring sight',value(police,'freshSensorLocation')
              and value(police,'locationAccent')==value(police,'cTracker') and value(police,'visualState')=='lost')
    long_place = "繁缕街上的Powell's Construction and Lumber用品供应"
    people_state([], visual=dict(state='lost',updatedAt=8),
                 location=dict(place=long_place, direction='向东北', source='tracker', updatedAt=19))
    location_text = police.findChild(QObject, 'policeLocationValue')
    check('tracker location label is last position', value(police.findChild(QObject, 'policeLocationLabel'),'text') == '最后位置')
    check('tracker source badge is hidden', not police.findChild(QObject, 'policeLocationSourceLabel').isVisible())
    check('position renders only the place, without direction or arrow', value(location_text,'text') == long_place)
    check('long native location stays on one elided line', value(location_text,'lineCount') == 1
          and value(location_text,'truncated') and value(location_text,'paintedWidth') <= location_text.width()+.75
          and value(location_text,'paintedHeight') <= location_text.height()+.75)
    people_state([], visual=dict(state='lost',updatedAt=8),
                 location=dict(place='',direction='向北',heading='N',source='officer',updatedAt=19))
    check('direction-only report does not create an empty position row', value(police,'locationObj') is None
          and not location_text.isVisible())
    check('direction remains in source metadata', value(police,'status')['location']['direction'] == '向北')
    for w,h in [(1920,1080),(960,640),(640,400)]:
        win.setWidth(w);win.setHeight(h);layer.setProperty('videoRect',QRectF(0,0,w,h));wait()
        for role,source in [('departure_location','tracker'),('destination','cctv'),
                            ('passed','officer'),('reported_location','cctv'),('incident','witness')]:
            people_state([],location=dict(place='测试路口',role=role,source=source,updatedAt=19))
            name='policeLocationLabel'
            check(f'{w} {role}/{source} uses last position label',value(police.findChild(QObject,name),'text') == '最后位置')
    people_state([],visual=dict(state='lost',updatedAt=0),location=dict(place='测试地点',source='officer',updatedAt=0))
    for elapsed,label in [(0,'刚刚'),(59,'59秒前'),(60,'1分钟前'),(119,'1分钟前'),(120,'2分钟前'),(3600,'60分钟前')]:
        layer.setProperty('currentTimeSec',elapsed);wait()
        check(str(elapsed)+' time formats only seconds/minutes',
              value(police.findChild(QObject,'policeLocationAge'),'text') == label)
    check('minute formatting does not change fact timestamp',value(police,'locationObj')['updatedAt'] == 0)
    layer.setProperty('currentTimeSec',20.)
    win.setWidth(1920);win.setHeight(1080);layer.setProperty('videoRect',QRectF(0,0,1920,1080));wait()
    people_state([a,dict(b,identityConfirmed=False)],suspects=dict(state='identified',label='警方已确认身份',updatedAt=12))
    badge=police.findChild(QObject,'policeIdentityBadge')
    check('identity report survives one confirmed name as quiet badge',badge.isVisible()
          and value(police,'suspectsObj')['updatedAt']==12 and not value(police,'showSuspectsChip'))
    people_state([],suspects=dict(state='identified',label='警方已确认身份',updatedAt=12))
    check('identity report remains without appearance rows',value(police,'showSuspectsChip'))
    people_state([],threat=dict(label='确认持械',certainty='confirmed',updatedAt=19))
    threat=police.findChild(QObject,'policeThreatChip');confirmedBorder=engine.newQObject(threat).property('border').property('color').toVariant()
    people_state([],threat=dict(label='可能持械',certainty='possible',updatedAt=19))
    check('confirmed and possible threats have different emphasis',confirmedBorder!=engine.newQObject(threat).property('border').property('color').toVariant())
    people_state([],deployments=[dict(unit='空中单位',stage='on_scene',updatedAt=0)])
    layer.setProperty('currentTimeSec',19.);wait()
    dep=next(x for x in descendants(police) if x.objectName()=='policeDeploymentChip')
    border=engine.newQObject(dep).property('border').property('color').toVariant()
    check('support status retains its reported stage during display time',value(dep,'urgent')
          and border.redF()>border.greenF() and '已到场' in value(next(x for x in descendants(dep) if x.objectName()=='policeDeploymentLabel'),'text'))
    layer.setProperty('currentTimeSec',21.);wait()
    check('support status hides after twenty seconds',not value(police,'deploymentItems'))
    check('expiry does not fabricate withdrawal',value(police,'status')['deployments'][0]['stage']=='on_scene')
    layer.setProperty('currentTimeSec',10.)
    people_state([],deployments=[dict(unit=unit,stage='requested',updatedAt=0) for unit in ['特警','急救','路障']])
    check('simultaneous support units are not silently cut to two',len(value(police,'deploymentItems'))==3)
    # Both native-projection and demo paths must avoid the actual status card.
    layer.setProperty('currentTimeSec',20.)
    people_state([a,b],visual=dict(state='lost',updatedAt=8),search=dict(state='active',updatedAt=8))
    layer.setProperty('gameSubPosition','top')
    caption(source='podcast',translation='顶部的长句播客字幕必须避让警方状态卡，不能在同一片画面上叠在一起。'*4)
    for projection in [None,dict(captionRect=QRectF(192,86.4,1536,302.4),fontPx=27)]:
        layer.setProperty('layoutData',projection);wait()
        check('top long caption avoids status with '+('native geometry' if projection else 'fallback geometry'),
              not value(radio,'band').intersects(value(police,'statusBounds')))
    layer.setProperty('layoutData',None);layer.setProperty('gameSubPosition','belowOfficial')
    layer.setProperty('gameSubCaption',None)
    win.setWidth(640);win.setHeight(400);layer.setProperty('videoRect',QRectF(71,77,500,281));wait()
    longTranslation='两名嫌犯：一人穿蓝色上衣、戴黑帽；另一人穿红色外套和深色长裤。杰森现在穿着深灰色上衣，衣物有染料标记。'*2
    layer.setProperty('policeCaption',dict(visible=True,text=longTranslation,identity='page-test'));wait()
    plate=next(x for x in police.findChildren(QObject,'policeCaptionPlate') if value(x,'active'))
    pageList=value(plate,'pages')
    check('small caption has multiple faithful pages',len(pageList)>1 and ''.join(p['source'] for p in pageList)==longTranslation)
    line=next(x for x in descendants(plate) if x.objectName()=='policeCaptionPrimaryLine')
    for i in range(len(pageList)):
        plate.setProperty('pageIndex',i);wait()
        check(f'scaled caption page {i+1} keeps its two reference lines',value(line,'lineCount')<=2 and not value(line,'truncated')
              and value(line,'color')==value(police,'cInkPrimary') and value(plate,'pageIndex')==i
              and value(plate,'pageText')==pageList[i]['text'])
    plate.setProperty('pageIndex',1)
    for w,h in [(1920,1080),(960,540),(480,270),(3840,2160)]:
        win.setWidth(w);win.setHeight(h);layer.setProperty('videoRect',QRectF(0,0,w,h));wait()
        check(f'{w} resize preserves caption page and wrapping',value(plate,'pageIndex')==1 and value(plate,'pages')==pageList)
    win.setWidth(640);win.setHeight(400);layer.setProperty('videoRect',QRectF(71,77,500,281));wait()
    layer.setProperty('policeCaption',dict(visible=True,text=longTranslation,identity='new-presentation'));wait()
    check('a new presentation resets the page',value(plate,'pageIndex')==0)
    # Wait for the production signal rather than racing two independent timers.
    pageLoop=QEventLoop();pageTimeout=QTimer();pageTimeout.setSingleShot(True)
    pageTimeout.setTimerType(Qt.PreciseTimer)
    pageTimeout.timeout.connect(pageLoop.quit)
    def page_advanced():
        if value(plate,'pageIndex')==1:pageLoop.quit()
    plate.pageIndexChanged.connect(page_advanced)
    pageTimeout.start(value(plate,'pageIntervalMs')+1000)
    pageLoop.exec()
    plate.pageIndexChanged.disconnect(page_advanced)
    pageTimeout.stop()
    check('long caption advances its own page timer: index='+str(value(plate,'pageIndex'))+' interval='+str(value(plate,'pageIntervalMs'))+' width='+str(value(plate,'primaryWidth')),value(plate,'pageIndex')==1)
    layer.setProperty('policeCaption',dict(visible=True,text='空中单位已到场。',identity='interrupt'));wait()
    check('new confirmed caption replaces pages immediately',value(plate,'pageIndex')==0 and value(police,'captionDisplayPlain')=='空中单位已到场。')
    shot('07_reviewed_police_small_alpha.png')
    layer.setProperty('policeCaption',None)
    layer.setProperty('policeStatus',None)
    layer.setProperty('gameSubPosition','belowOfficial')
    for w,h in [(960,640),(640,400),(480,270)]:
        win.setWidth(w);win.setHeight(h)
        wait() # settle the default width/height binding before overriding it
        vh=w*9/16; rect=QRectF(0,(h-vh)/2,w,vh)
        check(f'{w} can set video rectangle',layer.setProperty('videoRect',rect));wait()
        actual=value(radio,'band')
        check(f'{w} caption inside picture: {actual} vs {rect}; layer={value(layer,"videoRect")}; radio={value(radio,"videoRect")}',actual.bottom()<=rect.bottom()+.1)
        check(f'{w} readable primary',value(radio,'fontPx')>=12)
        check(f'{w} block fits band: block={value(block,"height")}, band={value(band,"height")}, font={value(radio,"fontPx")}',not value(radio,'captionVisible') or value(block,'height')+4<=value(band,'height')+.5)
    shot('05_small_window_alpha.png')
    layer.setProperty('layoutData',dict(captionRect=QRectF(),fontPx=0));wait()
    check('authoritative empty band is not replaced by fallback',not value(radio,'captionVisible'))
    layer.setProperty('layoutData',None)
    # The default child slot is in video coordinates, not in the black bars.
    engine.loadData(b'''import QtQuick
import "overlay" as Display
Window { width:960; height:640; visible:true
    Display.VideoOverlayLayer { anchors.fill:parent; videoRect:Qt.rect(0,50,960,540)
        Rectangle { objectName:"extraHud"; x:12; y:20; width:20; height:20; color:"cyan" }
    }
}''',QUrl.fromLocalFile(str(ROOT/'qml/Veyra/HudSlotTest.qml')))
    hudWin=engine.rootObjects()[-1];wait()
    hud=hudWin.findChild(QQuickItem,'extraHud')
    check('future HUD slot maps to video origin',hud.parentItem().y()==50 and hud.parentItem().height()==540)
    # Load the exact production Window block with a minimal bridge, not a copy.
    source=(ROOT/'qml/Veyra/Main.qml').read_text()
    start=source.index('    readonly property var gameSubHudState:')
    end=source.index('    // Where the picture sits',start)
    bridge=Bridge();engine.rootContext().setContextProperty('veyra',bridge)
    harness='''import QtQuick
import "overlay" as Display
Window {
    id:root; width:960; height:640; x:100; y:60; visible:true
    property string page:"min"
    property string shownPage:"min"
    property bool onboardingActive:false
    property string loadNotice:""
    QtObject { id:toast; function show(message, persistent) { root.loadNotice=message } }
    Item { id:videoHost; x:20; y:30; width:920; height:540 }
'''+source[start:end]+'\n}'
    engine.loadData(harness.encode(),QUrl.fromLocalFile(str(ROOT/'qml/Veyra/NativeSurfaceTest.qml')))
    check('production window QML loads',len(engine.rootObjects())==3)
    owner=engine.rootObjects()[-1]
    surface=owner.findChild(QQuickWindow,'videoOverlayWindow');wait()
    check('preview does not send HUD pixels to an ordinary recording',not bridge.recorded_states)
    bridge.include_hud=True;bridge.recordingChanged.emit();wait()
    captured=bridge.recorded_states[-1] if bridge.recorded_states else {}
    check('HUD recording receives the displayed caption without preview geometry',
          captured.get('caption',{}).get('original')==bridge.caption['original']
          and 'layout' not in captured and 'bottomInset' not in captured)
    bridge.gameSubEnabled=False;wait()
    check('turning off GameSub clears the recording HUD state',bridge.recorded_states[-1]['active'] is False)
    bridge.gameSubEnabled=True;wait()
    bridge.include_hud=False;bridge.recordingChanged.emit();wait()
    sent=len(bridge.recorded_states)
    bridge.captionChanged.emit();wait()
    check('stopping the recording disconnects HUD updates',len(bridge.recorded_states)==sent)

    check('owned surface',surface.transientParent()==owner)
    check('transparent surface',surface.color().alpha()==0)
    check('pointer and focus pass through',bool(surface.flags() & Qt.WindowTransparentForInput) and bool(surface.flags() & Qt.WindowDoesNotAcceptFocus))
    check('surface follows viewport',surface.x()==120 and surface.y()==90 and surface.width()==920 and surface.height()==540)
    check('source content shows surface',surface.isVisible())
    owner.setX(180);wait()
    check('surface follows owner move',surface.x()==200)
    owner.setProperty('shownPage','set');wait()
    check('page switch hides surface',not surface.isVisible())
    owner.setProperty('shownPage','min');wait()
    surface.setProperty('overlayHasClip',False);wait()
    check('full dialog mask hides surface',not surface.isVisible())
    surface.setProperty('overlayHasClip',True);wait()
    owner.setProperty('onboardingActive',True);wait()
    check('onboarding hides surface',not surface.isVisible())
    owner.setProperty('onboardingActive',False);wait()
    bridge.caption=dict(visible=False,original='',translation='',source='radio');bridge.captionChanged.emit();wait()
    check('empty channel hides owned window',not surface.isVisible())
    previous=bridge.calls;bridge.compareChanged.emit();wait()
    check('view change updates layout',bridge.calls>previous)
    bridge.hud_source=QUrl();bridge.captionChanged.emit();wait()
    check('missing display package turns enhancement off through production handler',not bridge.enabled)
    check('missing display package leaves player open and overlay hidden',owner.isVisible() and not surface.isVisible())
    check('missing display package shows its reason',bool(value(owner,'loadNotice')))
    check('no QML warnings',not warnings)
    result=dict(qt=qVersion(),checks=checks,passed=len(checks),frames=frames,qmlWarnings=warnings,
                nativeWindowsD3DTested=False)
    (args.out_dir/'validation.json').write_text(json.dumps(result,ensure_ascii=False,indent=2))
    for w in engine.rootObjects():w.hide()
    print(f'Passed {len(checks)} shared subtitle/window checks; Qt {qVersion()}; {len(frames)} transparent frames')
    return 0


if __name__=='__main__':raise SystemExit(main())
