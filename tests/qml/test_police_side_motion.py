"""Exercise actual host visibility and retained police content throughout anchored reveals."""
import argparse,copy,json,os
from pathlib import Path
os.environ.setdefault('QT_QPA_PLATFORM','offscreen')
os.environ.setdefault('QT_QUICK_BACKEND','software')
from PySide6.QtCore import QObject,QPointF,QRectF,QUrl
from PySide6.QtGui import QGuiApplication
from PySide6.QtQml import QQmlApplicationEngine,QJSValue
from PySide6.QtQuick import QQuickItem,QQuickWindow
from PySide6.QtTest import QTest
ROOT=Path(__file__).resolve().parents[2]
def val(o,k):
    v=o.property(k);return v.toVariant() if isinstance(v,QJSValue) else v

def children(o):
    for c in o.childItems():yield c;yield from children(c)

def main():
    p=argparse.ArgumentParser();p.add_argument('--out-dir',required=True,type=Path);a=p.parse_args();a.out_dir.mkdir(parents=True,exist_ok=True)
    app=QGuiApplication([]);e=QQmlApplicationEngine();warnings=[];checks=[];traces=[]
    e.warnings.connect(lambda ws:warnings.extend(str(x) for x in ws))
    e.loadData(b'''import QtQuick
import "overlay" as Display
Window { width:1920; height:1080; visible:hud.hasContent; color:"transparent"
Display.Hud { id:hud; objectName:"hud"; width:1920; height:1080 }
}''',QUrl.fromLocalFile(str(ROOT/'qml/Veyra/PoliceSideMotionTest.qml')))
    assert e.rootObjects(),warnings
    w=e.rootObjects()[0];h=w.findChild(QObject,'hud');police=w.findChild(QObject,'policeOverlay');card=w.findChild(QQuickItem,'policeStatusCard');surface=w.findChild(QQuickItem,'policeStatusPanel')
    state=dict(active=True,timeSeconds=100,reducedMotion=True,policeDisplayMode=1,policePosition='topLeft')
    caption=dict(visible=True,source='police',speakerRole='dispatcher',translation='注意前方路口。',original='Watch the junction.',audioId='side-motion')
    full=dict(visual=dict(state='regained',updatedAt=99),wantedStyle=dict(state='heat_known',updatedAt=99),
              mobility=dict(mode='car',description='冒险家女妖',colorKey='red',updatedAt=99),
              location=dict(place='繁缕街',updatedAt=99),clothing=[dict(subjectId='suspect_a',parts=dict(top=dict(type='夹克',description='夹克',colorKey='blue',updatedAt=99)))],
              deployments=[dict(unit='空中单位',stage='on_scene',updatedAt=99)])
    def apply(**kw):state.update(kw);h.setProperty('hudState',copy.deepcopy(state))
    plate_item=next(x for x in children(police) if x.objectName()=='policeCaptionPlate')
    radio_surface=plate_item.findChild(QQuickItem,'policeCaptionSurface')
    def plate():return plate_item
    def rect(x):return x.mapRectToScene(QRectF(0,0,x.width(),x.height()))
    def check(name,result):
        if not result:
            (a.out_dir/'failure.json').write_text(json.dumps(dict(check=name,warnings=warnings,traces=traces),ensure_ascii=False,indent=2),encoding='utf-8')
        assert result,name
        checks.append(name)
    # Smallest regression: the last radio must keep the real host and its words alive.
    apply(policeStatus=None,caption=caption);QTest.qWait(80)
    apply(reducedMotion=False);QTest.qWait(20);apply(caption=None);QTest.qWait(60)
    check('last radio keeps the native host visible until its side exit finishes',val(h,'hasContent') and w.isVisible())
    check('last radio retains its text during exit',val(plate(),'presented')['text']=='注意前方路口。')
    QTest.qWait(380);check('host is released after the last side exit',not val(h,'hasContent') and not w.isVisible())
    apply(policeStatus=full,caption=caption);QTest.qWait(80)
    for corner in ['topLeft','bottomRight']:
        apply(policePosition=corner,reducedMotion=True,policeStatus=None,caption=None);QTest.qWait(25)
        apply(reducedMotion=False);QTest.qWait(25)
        apply(policeStatus=full,caption=caption)
        # A previously hidden native window first polishes its layout. Measure
        # the reveal from the first visible seed, not the invisible preparation.
        for _ in range(30):
            QTest.qWait(5)
            if card.opacity()>0 and card.isVisible(): break
        samples=[]
        for i in range(21):
            QTest.qWait(20)
            samples.append(dict(card=list(rect(card).getRect()),radio=list(rect(plate()).getRect()),frame=list(rect(surface).getRect()),radio_frame=list(rect(radio_surface).getRect())))
            if i == 3:
                width = card.width()
                wide = copy.deepcopy(full)
                wide['location']['place'] = '繁缕街上的鲍威尔建材仓库以北，沿滨海道路前往高速公路出口'
                apply(policeStatus=wide)
                check(corner+' preserves width continuity when new details arrive during anchored entry', card.width() == width)
                apply(policeStatus=full)
        traces.append(dict(corner=corner,phase='entry',samples=samples))
        widths=[x['frame'][2] for x in samples]
        heights=[x['frame'][3] for x in samples]
        radio_widths=[x['radio_frame'][2] for x in samples]
        check(corner+' begins with a visible seed point',widths[0]<=2.1 and heights[0]<=2.1)
        # The mid-entry retarget also changes card height; compare the line
        # against its current layout footprint, not a later settled height.
        check(corner+' draws a vertical line before widening',any(x['frame'][2]<=2.1 and x['frame'][3]>x['card'][3]*.8 for x in samples))
        check(corner+' widens the panel after the line',widths[2]<widths[-1]-20 and len(set(widths))>5)
        check(corner+' radio unfolds with the same sequence',radio_widths[2]<radio_widths[-1]-20)
        check(corner+' anchors the card and radio reveal to the selected side',
              all((abs(x['frame'][0]-32)<.02 if corner=='topLeft' else abs(x['frame'][0]+x['frame'][2]-1888)<.02)
                  and (abs(x['radio_frame'][0]-x['radio'][0])<.02 if corner=='topLeft'
                       else abs(x['radio_frame'][0]+x['radio_frame'][2]-1888)<.02) for x in samples))
        check(corner+' keeps layout allocation stable while the frame unfolds',len({x['card'][3] for x in samples})==1)
        check(corner+' entry takes longer than the previous 150ms fade',widths[6]<widths[-1]-10)
        check(corner+' settles at the existing safe edges',abs(rect(surface).left()-32)<.02 if corner=='topLeft' else abs(rect(surface).right()-1888)<.02 and abs(rect(surface).bottom()-948)<.02)
        old_card=rect(card);old_radio=rect(plate());old_text=val(plate(),'presented')['text'];old_wanted=val(police,'wantedDisplayState')
        # Advancing the clock exercises natural expiry. A null status is
        # an explicit reset and must clear the panel without a side exit.
        apply(timeSeconds=135,caption=None);samples=[]
        for _ in range(4):
            QTest.qWait(55);samples.append(dict(card=list(rect(card).getRect()),radio=list(rect(plate()).getRect()),frame=list(rect(surface).getRect())))
            check(corner+' retains host during exit '+str(len(samples)),val(h,'hasContent') and w.isVisible())
            check(corner+' retains words and wanted color '+str(len(samples)),val(plate(),'presented')['text']==old_text and val(police,'wantedDisplayState')==old_wanted)
            check(corner+' exit preserves full card and radio height '+str(len(samples)),rect(card).height()==old_card.height() and rect(plate()).height()==old_radio.height())
            check(corner+' exit holds the lower safe baseline '+str(len(samples)),abs(rect(card).y()-old_card.y())<.02 and abs(rect(plate()).y()-old_radio.y())<.02)
        traces.append(dict(corner=corner,phase='exit',samples=samples))
        check(corner+' retracts horizontally to its own safety edge',samples[-1]['frame'][2]<old_card.width()/2
              and (abs(samples[-1]['frame'][0]-32)<.02 if corner=='topLeft' else abs(samples[-1]['frame'][0]+samples[-1]['frame'][2]-1888)<.02))
        QTest.qWait(140);check(corner+' clears content only after collapse completes',not val(h,'hasContent') and not val(plate(),'presented')['text'] and not card.isVisible())
        # Disabling details must animate the full retained card, leaving radio alive.
        apply(reducedMotion=True,timeSeconds=100,policeStatus=full,caption=caption);QTest.qWait(40)
        apply(reducedMotion=False,policeDisplayMode=0);QTest.qWait(100)
        check(corner+' compact switch retains the exiting details',card.isVisible() and val(plate(),'presented')['text']==old_text)
        QTest.qWait(270);check(corner+' compact switch leaves only the radio',not card.isVisible() and val(h,'hasContent'))
        apply(policeDisplayMode=1);QTest.qWait(430)
        mobility_motion=next(x for x in police.findChildren(QObject,'policeFactMotion') if val(x,'factKey')=='mobility')
        check(corner+' restoring details does not mark unchanged facts as newly updated',val(mobility_motion,'highlight')==0)
        # Mid-exit reactivation must continue from its current position.
        apply(timeSeconds=135);QTest.qWait(100);before=surface.width()
        apply(timeSeconds=100);after=surface.width()
        check(corner+' reactivation preserves the current unfolded width',abs(before-after)<1)
        # Offscreen frame callbacks can be delivered after a long qWait. Keep
        # processing short frame steps until the resumed animation settles.
        for _ in range(80):
            QTest.qWait(10)
            if abs(surface.width()-old_card.width())<.02: break
        check(corner+' reactivation returns to settled placement',abs(surface.width()-old_card.width())<.02)
        apply(policeStatus=None,caption=None);QTest.qWait(60);apply(reducedMotion=True);QTest.qWait(30)
        check(corner+' reduced motion immediately completes any ongoing exit',not val(h,'hasContent'))
    long_caption=dict(caption,audioId='retained-scroll',translation='各单位请注意，嫌犯正驶向高速公路方向。空中单位继续观察，地面单位前往附近路口协助搜索。')
    apply(reducedMotion=True,policeStatus=full,caption=long_caption,timeSeconds=100)
    QTest.qWait(40);apply(reducedMotion=False);QTest.qWait(1500)
    tick=next(x for x in children(plate()) if x.objectName()=='policeCaptionPrimaryTicker')
    offset=val(tick,'offset')
    check('long caption is visibly scrolling before it closes',offset>0)
    apply(caption=None);QTest.qWait(60)
    check('closing caption retains its last scroll position instead of jumping to the start',abs(val(tick,'offset')-offset)<.01)
    apply(reducedMotion=True);QTest.qWait(30)
    # A support-only card expires in time; its last display must survive its exit.
    apply(policePosition='bottomRight',reducedMotion=True,policeStatus=dict(deployments=[dict(unit='空中单位',stage='en_route',updatedAt=80)]),caption=None,timeSeconds=99)
    QTest.qWait(50);apply(reducedMotion=False,timeSeconds=101);QTest.qWait(70)
    check('expired support retains the last visible card until exit completes',card.isVisible() and len(val(police,'deploymentItems'))==1 and val(h,'hasContent'))
    QTest.qWait(340);check('expired support releases its host afterwards',not val(h,'hasContent'))
    # Temporary alert can be the only content, and must retain its own text.
    apply(reducedMotion=True,timeSeconds=100,policeStatus=dict(deploymentPlans=[dict(unit='路障',stage='requested',updatedAt=100)]))
    QTest.qWait(40);apply(reducedMotion=False,timeSeconds=121);QTest.qWait(70)
    alert=w.findChild(QQuickItem,'policeMajorEvent')
    check('expired alert retains the host during side exit',alert.isVisible() and val(h,'hasContent'))
    QTest.qWait(340);check('expired last alert releases the host',not val(h,'hasContent'))
    for preset, edge, vertical in [('aboveMinimap', 32, 868), ('belowWanted', 1888, 204)]:
        apply(policeStatus=None,caption=None,policeRadioPosition=preset,reducedMotion=True)
        QTest.qWait(30)
        apply(reducedMotion=False,caption=caption)
        during=[]
        for _ in range(16):
            QTest.qWait(16)
            r=rect(radio_surface)
            if radio_surface.isVisible() and r.width()>0:
                during.append(r)
        check(preset+' reveals several intermediate frame sizes',len({r.width() for r in during})>=4)
        if preset=='aboveMinimap':
            check(preset+' reveal fixes the left and bottom edges',all(abs(r.left()-edge)<.02
                and abs(r.bottom()-vertical)<.02 for r in during))
        else:
            check(preset+' reveal fixes the right and top edges',all(abs(r.right()-edge)<.02
                and abs(r.top()-vertical)<.02 for r in during))
        QTest.qWait(170)
        apply(caption=None)
        QTest.qWait(120)
        frame=rect(radio_surface)
        check(preset+' exit contracts to the same edges',radio_surface.isVisible()
              and (abs(frame.left()-edge)<.02 and abs(frame.bottom()-vertical)<.02 if preset=='aboveMinimap'
                   else abs(frame.right()-edge)<.02 and abs(frame.top()-vertical)<.02))
        QTest.qWait(220)
        check(preset+' clears the host after exit',not val(h,'hasContent'))
    check('no QML warnings',not warnings)
    result=dict(success=True,checks=checks,warnings=warnings,traces=traces)
    (a.out_dir/'result.json').write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf-8');print(json.dumps(dict(success=True,checks=len(checks),warnings=warnings)))
    w.close()
if __name__=='__main__':main()
