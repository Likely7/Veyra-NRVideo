"""Independent police utterances through the production HUD channel input."""
import argparse,copy,json,os
from pathlib import Path
os.environ.setdefault('QT_QPA_PLATFORM','offscreen')
os.environ.setdefault('QT_QUICK_BACKEND','software')
from PySide6.QtCore import QObject,QPointF,QRectF,QUrl
from PySide6.QtGui import QGuiApplication,QFontMetricsF
from PySide6.QtQml import QQmlApplicationEngine,QJSValue
from PySide6.QtQuick import QQuickItem
from PySide6.QtTest import QTest
ROOT=Path(__file__).resolve().parents[2]
def val(o,k):
    v=o.property(k);return v.toVariant() if isinstance(v,QJSValue) else v

def main():
    p=argparse.ArgumentParser();p.add_argument('--out-dir',required=True,type=Path);a=p.parse_args();a.out_dir.mkdir(parents=True,exist_ok=True)
    app=QGuiApplication([]);e=QQmlApplicationEngine();warnings=[];checks=[]
    e.warnings.connect(lambda ws:warnings.extend(str(x) for x in ws))
    e.loadData(b'''import QtQuick
import "overlay" as Display
Window { width:1920; height:1080; visible:true; color:"#465363"
Display.Hud { id:hud; objectName:"hud"; anchors.fill:parent }
}''',QUrl.fromLocalFile(str(ROOT/'qml/Veyra/PoliceConcurrentTest.qml')))
    assert e.rootObjects(),warnings
    w=e.rootObjects()[0];h=w.findChild(QObject,'hud');police=w.findChild(QQuickItem,'policeOverlay')
    plates=police.findChildren(QQuickItem,'policeCaptionPlate') # Pin wrappers for the test lifetime.
    frames={id(x):x.findChild(QQuickItem,'policeCaptionSurface') for x in plates}
    ticks={id(x):x.findChild(QQuickItem,'policeCaptionPrimaryTicker') for x in plates}
    english={id(x):x.findChild(QQuickItem,'policeCaptionSourceTicker') for x in plates}
    state=dict(active=True,timeSeconds=100,reducedMotion=True,policeDisplayMode=1,displayMode=2,policePosition='topLeft')
    report=dict(visual=dict(state='regained',updatedAt=99),wantedStyle=dict(state='pursuit',updatedAt=99))
    def cue(key,role='officer',text='注意前方车辆。',en='Watch the traffic.'):
        return dict(visible=True,source='police',channel='police_officers',presentationId=key,audioId=key,
                    speakerRole=role,translation=text,original=en)
    one=cue('officer-one');two=cue('dispatcher-two','dispatcher','地面单位前往路口支援。','Ground units, proceed to the junction.')
    def apply(values=None,wait=65,**kw):
        state.update(kw)
        if values is not None:state['caption']=dict(visible=True,source='mixed',channels=copy.deepcopy(values)) if values else None
        h.setProperty('hudState',copy.deepcopy(state));QTest.qWait(wait)
    def live():return [x for x in plates if val(x,'active')]
    def shown():return [x for x in plates if val(x,'shown')]
    def plate(key):return next(x for x in live() if json.loads(val(x,'presented')['identity'])[0]==key)
    def rect(x):return x.mapRectToScene(QRectF(0,0,x.width(),x.height()))
    def baseline(item):
        return item.mapToScene(QPointF(0,item.baselineOffset())).y()
    def ink_center(item):
        bounds=QFontMetricsF(val(item,'font')).tightBoundingRect(val(item,'text'))
        return item.mapToScene(QPointF(0,item.baselineOffset()+bounds.center().y())).y()
    def check(name,ok):
        if not ok:(a.out_dir/'failure.json').write_text(json.dumps(dict(check=name,warnings=warnings,plates=[dict(active=val(x,'active'),shown=val(x,'shown'),presented=val(x,'presented'),rect=list(rect(x).getRect())) for x in plates]),ensure_ascii=False,indent=2))
        assert ok,name
        checks.append(name)
    for corner in ['topLeft','bottomRight']:
        for mode in [0,1]:
            prefix=f'{corner} mode {mode}: '
            apply([],policePosition=corner,policeDisplayMode=mode,policeStatus=report,reducedMotion=True)
            apply([one,two])
            check(prefix+'dispatcher and officer both reach separate production plates',len(live())==2 and {val(x,'presented')['role'] for x in live()}=={'officer','dispatcher'})
            a1,a2=plate('officer-one'),plate('dispatcher-two')
            check(prefix+'two independent frames hug their own text',min(a1.width(),a2.width())<300
                  and 0<min(a1.width(),a2.width())<max(a1.width(),a2.width())<=620 and frames[id(a1)]!=frames[id(a2)])
            bounds=sorted([rect(x) for x in live()],key=lambda r:r.y())
            check(prefix+'radio frames do not overlap and have an 8px gap',abs(bounds[1].top()-bounds[0].bottom()-8)<.1)
            check(prefix+'the newest line is fully lit below older speech',
                  rect(a1).top()>rect(a2).top() and abs(a1.opacity()-1)<.01 and abs(a2.opacity()-.5)<.01)
            check(prefix+'both maintain the 32px side margin',all(abs((r.left() if corner=='topLeft' else 1920-r.right())-32)<.1 for r in bounds))
            card=w.findChild(QQuickItem,'policeStatusCard')
            if mode:
                check(prefix+'radio stack grows outward from status card',bounds[0].top()>=rect(card).bottom()+7.5 if corner=='topLeft' else bounds[-1].bottom()<=rect(card).top()-7.5)
            else:
                check(prefix+'simple mode retains the Korean vertical safety boundary',abs(bounds[0].top()-140)<.1 if corner=='topLeft' else abs(bounds[-1].bottom()-948)<.1)
            for x in live():
                zh,en=ticks[id(x)],english[id(x)]
                primary_row=x.findChild(QQuickItem,'policeCaptionMainRow')
                speaker=x.findChild(QQuickItem,'policeCaptionBadgeLabel')
                dialogue=x.findChild(QQuickItem,'policeCaptionBodyLayer')
                translation=zh.findChild(QQuickItem,'policeCaptionPrimaryLine')
                original=en.findChild(QQuickItem,'policeCaptionSourceLine')
                check(prefix+val(x,'presented')['role']+' has Chinese above smaller English without wrapping',
                    en.isVisible() and rect(zh).bottom()+2.9<=rect(en).top() and val(en,'font').pixelSize()<val(zh,'font').pixelSize()
                    and val(translation,'lineCount')==1
                    and val(original,'lineCount')==1)
                check(prefix+'bilingual lines share the text column left edge and the speaker is centered between them',
                      abs(rect(primary_row).left()-rect(x).left()-14)<.51
                      and abs(rect(translation).left()-rect(dialogue).left())<.51
                      and abs(rect(original).left()-rect(dialogue).left())<.51
                      and abs(ink_center(speaker)-rect(dialogue).center().y())<.75)
            two_officer=cue('officer-two','officer','我正在后方跟进。','I am following behind.')
            apply([one,two_officer])
            check(prefix+'two officers are never merged by their shared role or resource channel',len(live())==2 and all(val(x,'presented')['role']=='officer' for x in live()))
            apply([one,dict(two_officer,translation=one['translation'],original=one['original'])])
            check(prefix+'identical words from distinct utterances stay separate',len(live())==2)
            apply([one,one])
            check(prefix+'duplicate record from repeated delivery is shown once',len(live())==1)
    # Long lines use separate scroll clocks. Reordering or changing the other
    # utterance cannot rebuild a surviving delegate or restart its scroll.
    long1=cue('long-one','officer','各单位请注意，嫌犯沿滨海道路向北行驶，附近车辆注意避让，继续保持观察。'*2,'All units, the suspect is heading north along the coast. Keep clear of traffic and maintain observation. '*2)
    long2=cue('long-two','officer','收到，我在路口等候支援，请空中单位继续报告车辆方向。'*2,'Copy, waiting at the junction for support. Air unit, keep reporting the direction of travel. '*2)
    for corner in ['topLeft','bottomRight']:
        apply([],policePosition=corner,policeDisplayMode=1,policeStatus=report,reducedMotion=True)
        apply([long1,long2]);apply(reducedMotion=False,wait=1800)
        p1,p2=plate('long-one'),plate('long-two');t1,t2=ticks[id(p1)],ticks[id(p2)];old=(val(t1,'offset'),val(t2,'offset'))
        check(corner+' both long captions scroll independently',old[0]>0 and old[1]>0 and p1.width()==p2.width()==620)
        apply([long2,long1],wait=160)
        check(corner+' reordered records preserve instances and both scroll positions',plate('long-one')==p1 and plate('long-two')==p2 and val(t1,'offset')>old[0] and val(t2,'offset')>old[1])
        before=val(t2,'offset');apply([dict(long1,translation='请保持车距。'),long2],wait=260)
        check(corner+' updating one message preserves the other ticker',plate('long-two')==p2 and val(t2,'offset')>before)
        apply([long2],wait=70)
        check(corner+' ending one caption preserves its words through exit',len(live())==1 and val(p1,'shown') and bool(val(p1,'presented')['text']))
        check(corner+' surviving caption keeps scrolling during its neighbour exit',val(t2,'offset')>before and val(h,'hasContent'))
        apply(wait=650)
        check(corner+' retired first slot closes its gap and survivor keeps safety edge',len(shown())==1 and
            (abs(rect(p2).top()-rect(card).bottom()-8)<.1 if corner=='topLeft' else abs(rect(p2).bottom()-rect(card).top()+8)<.1))
        apply([],wait=80,policeStatus=None)
        check(corner+' last caption retains host until its own reverse reveal finishes',val(h,'hasContent') and bool(val(p2,'presented')['text']))
        apply(wait=650)
        check(corner+' all content is released after the final exit',not val(h,'hasContent') and not shown())
    # Filtering and support holds apply to each input rather than just input 0.
    apply([cue('duplicate-visual',text='恢复目视'),two],reducedMotion=True,policeStatus=report)
    check('only redundant visual caption is filtered; concurrent tactical speech remains',len(live())==1 and val(live()[0],'presented')['text']==two['translation'])
    apply([cue('translated-visual',text='هدف دوباره دیده شد',en='Visual regained'),two])
    check('known original visual phrase is filtered across subtitle locales',
          len(live())==1 and val(live()[0],'presented')['text']==two['translation'])
    support=dict(deployments=[dict(unit='空中单位',stage='on_scene',assetId='dispatcher-two',updatedAt=99)])
    apply([one,two],policeStatus=support,timeSeconds=118)
    check('matching second caption extends its own support fact',val(police,'deploymentHoldUntil').get('air_unit:99',0)>=123)
    check('only the matching confirmed support line is replaced by the authored board row',
          len(live())==1 and plate('officer-one') in live())
    third=cue('third','officer');fourth=cue('fourth','dispatcher')
    def order():
        return [json.loads(val(x,'presented')['identity'])[0] for x in sorted(live(),key=lambda x:rect(x).y())]
    apply([dict(one,updatedAt=100),dict(third,updatedAt=102),dict(two,updatedAt=101)],policeStatus=None)
    check('bottom-right mirrors the chronological order toward the lower screen edge',
          order()==['officer-one','dispatcher-two','third'])
    apply([third,two,one])
    survivors={key:plate(key) for key in ['third','dispatcher-two']}
    apply(reducedMotion=False,wait=80)
    apply([fourth,third,two],wait=45)
    check('fourth immediately replaces oldest while reusing both surviving plates',len(shown())==3 and
          all(plate(key)==item for key,item in survivors.items()) and
          all(json.loads(val(x,'presented')['identity'])[0]!='officer-one' for x in shown()))
    apply(wait=420)
    check('bottom-right newest remains nearest the lower anchor',order()==['dispatcher-two','third','fourth'])
    bottom_badge=plate('fourth').findChild(QQuickItem,'policeCaptionIdentityLayer')
    bottom_text=plate('fourth').findChild(QQuickItem,'policeCaptionBodyLayer')
    check('bottom-right keeps the speaker before the caption',rect(bottom_badge).right()<rect(bottom_text).left())
    apply(reducedMotion=True)
    apply([one,two,dict(visible=True,source='radio',translation='电台节目。',original='Radio programme.')],position='top',policePosition='topLeft')
    check('top entertainment relocation retains both police captions',val(police,'captionOutsideStack') and len(live())==2)
    check('fallback stack stays entirely above native dialogue band',max(rect(x).bottom() for x in live())<=round(1080*.745)+.1)
    # Moving the same stack must not duplicate the two outgoing captions.
    apply(wait=80,reducedMotion=False,position='belowOfficial')
    check('relocation reuses the same two instances without duplicate outgoing frames',len(shown())==2)
    apply([one],wait=800)
    existing=plate('officer-one');old_rect=rect(existing)
    apply([two,one],wait=60)
    newcomer=plate('dispatcher-two')
    check('new arrival starts from a narrow frame on the left',frames[id(newcomer)].width()<newcomer.width()
          and abs(rect(frames[id(newcomer)]).left()-rect(newcomer).left())<.1)
    apply(wait=145)
    check('the new bottom row expands without displacing or overlapping the older row',
          abs(rect(existing).y()-old_rect.y())<.1
          and rect(frames[id(newcomer)]).top()>=rect(existing).bottom())
    apply(wait=275)
    width=frames[id(newcomer)].width()
    apply([one],wait=140)
    check('expiration retracts to the left without clearing the survivor',
          val(existing,'active') and bool(val(existing,'presented')['text'])
          and val(newcomer,'shown') and 0<frames[id(newcomer)].width()<width
          and abs(rect(frames[id(newcomer)]).left()-rect(newcomer).left())<.1)
    apply(wait=450,reducedMotion=True)
    for corner in ['topLeft','bottomRight']:
        for video in [QRectF(0,0,960,540),QRectF(320,0,1920,1080),QRectF(0,60,1920,1080)]:
            w.setWidth(max(1920,round(video.right())));w.setHeight(max(1080,round(video.bottom())))
            apply([one,two],policePosition=corner,policeStatus=None,layout=dict(videoRect=video))
            scale=min(video.width()/1920,video.height()/1080)
            check(corner+' dual stack scales with the video content '+str(video.getRect()),all(
                abs(rect(x).left()-video.left()-32*scale)<.1 if corner=='topLeft' else
                abs(video.right()-rect(x).right()-32*scale)<.1 for x in live()))
            bounds=sorted([rect(x) for x in live()],key=lambda r:r.y())
            check(corner+' dual stack retains scaled gap '+str(video.getRect()),abs(bounds[1].top()-bounds[0].bottom()-8*scale)<.1)
    w.setWidth(1920);w.setHeight(1080)
    apply(layout=None)
    layer=w.findChild(QObject,'videoOverlayLayer')
    if val(layer,'policeEnabled') is not None:
        apply([one,two],policeEnabled=False,policeStatus=report)
        check('version source switch hides both records and status together',not live() and not val(h,'hasContent'))
        apply(policeEnabled=True)
        check('version source switch restores both records without merging officer roles',len(live())==2)
    card=w.findChild(QQuickItem,'policeStatusCard')
    headline=card.findChild(QQuickItem,'policeVisualHeadline')
    for corner in ('topLeft','bottomRight'):
        apply([one,two,dict(third,updatedAt=99)],timeSeconds=100,policeStatus=report,policeDisplayMode=1,
              policeLanguageMode=2,policePosition=corner,position='belowOfficial',policeRadioSize=0,uiLocale='zh-CN')
        line=plate('officer-one')
        badge=line.findChild(QQuickItem,'policeCaptionBadgeLabel')
        sizes=[]
        for preset,main,source in ((0,18,14),(1,24,19),(2,28,22),(1,24,19)):
            apply(policeRadioSize=preset)
            check(f'{corner} preset {preset} scales both languages and the speaker label',
                  plate('officer-one')==line and len(live())==3
                  and val(ticks[id(line)],'font').pixelSize()==main
                  and english[id(line)].isVisible() and val(english[id(line)],'font').pixelSize()==source
                  and val(badge,'font').pixelSize()==main)
            # Effective em sizes include the fractional correction before video scaling.
            for name, px in [('policeCaptionPrimaryLine', main), ('policeCaptionSourceLine', source),
                             ('policeCaptionBadgeLabel', main)]:
                item = line.findChild(QQuickItem, name)
                check(f'{corner} preset {preset} {name} is 2 px smaller at 1440p',
                      abs(val(item,'font').pixelSize()*item.scale()*4/3 - (px*4/3-2)) < .01)
            for language in (0,1,2):
                apply(policeLanguageMode=language)
                def language_ready():
                    return len(live()) == 3 and all(
                        english[id(row)].isVisible() == (language == 2)
                        and (val(row,'presented')['text'] == val(row,'presented')['sourceText']) == (language == 1)
                        and abs(row.height()-val(row,'frameHeightTarget')) < .01 for row in live())
                for _ in range(20):
                    if language_ready():
                        break
                    QTest.qWait(10)
                check(f'{corner} size {main} switches to language mode {language}', language_ready())
                for row in live():
                    label=row.findChild(QQuickItem,'policeCaptionBadgeLabel')
                    glyph=row.findChild(QQuickItem,'policeCaptionSpeakerIcon')
                    primary=row.findChild(QQuickItem,'policeCaptionPrimaryLine')
                    body=row.findChild(QQuickItem,'policeCaptionBodyLayer')
                    label_error = (ink_center(label)-rect(body).center().y() if language == 2
                                   else baseline(label)-baseline(primary))
                    check(f'{corner} size {main} mode {language} aligns the name and icon to the displayed lines',
                          abs(label_error) < (.75 if language == 2 else .01)
                          and abs(rect(glyph).center().y()-rect(body).center().y()) < .51)
            boxes=sorted([rect(p) for p in live()],key=lambda r:r.top())
            check(f'{corner} preset {preset} keeps all three radio lines clear of each other and the board',
                  all(a.bottom()+7.9<=b.top() for a,b in zip(boxes,boxes[1:]))
                  and all(not box.intersects(rect(card)) for box in boxes)
                  and val(headline,'font').pixelSize()==20)
            sizes.append((line.width(),line.height()))
            if corner=='topLeft':
                w.grabWindow().save(str(a.out_dir/f'police-radio-size-{preset}.png'))
        check(corner+' the fitted bilingual plate grows in both dimensions and returns to medium',
              all(a<b<c and b==d for a,b,c,d in zip(*sizes)))
    # A missing or identical source leaves one actual line even in bilingual mode.
    for source_text in ('',one['translation']):
        apply([dict(one,original=source_text)],policeLanguageMode=2,wait=140)
        row=plate('officer-one')
        label=row.findChild(QQuickItem,'policeCaptionBadgeLabel')
        primary=row.findChild(QQuickItem,'policeCaptionPrimaryLine')
        check('bilingual fallback shares the single visible baseline',
              not english[id(row)].isVisible() and abs(baseline(label)-baseline(primary)) < .01)
    apply([one,two,dict(third,updatedAt=99)])
    custom=dict(version=1,modules=dict(policeRadio=dict(x=.2,y=.2,scale=1.5)))
    apply(customLayout=custom,policeRadioSize=2)
    check('custom placement still scales the original 18/14 px baseline',
          val(police,'pxCaption')==18 and val(police,'pxSource')==14
          and abs(rect(plate('officer-one')).height()/plate('officer-one').height()-1.5)<.01)
    apply(customLayout=None)
    check('returning to presets restores the saved large font',val(police,'pxCaption')==28 and val(police,'pxSource')==22)
    apply([],position='belowOfficial',policeStatus=None)
    check('reduced motion clears both captions immediately',not shown() and not val(h,'hasContent'))
    check('card uses the PR plate while radio retains the i18UI scrim',
          abs(val(police,'cPlateBg').alphaF()-.60)<.003 and abs(val(police,'cCaptionBg').alphaF()-.55)<.003)
    check('no QML warnings',not warnings)
    result=dict(success=True,checks=checks,warnings=warnings)
    (a.out_dir/'result.json').write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf-8')
    print(json.dumps(dict(success=True,checks=len(checks),warnings=warnings)))
if __name__=='__main__':main()
