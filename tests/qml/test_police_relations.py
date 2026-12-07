"""Real metadata relations rendered by production QML with three radios."""
import argparse
from copy import deepcopy
import json
import os
from pathlib import Path
import sys

os.environ.setdefault('QT_QPA_PLATFORM','offscreen')
os.environ.setdefault('QT_QUICK_BACKEND','software')
from PySide6.QtCore import QObject, QRectF, QUrl
from PySide6.QtGui import QGuiApplication
from PySide6.QtQml import QQmlApplicationEngine, QQmlExpression, QJSValue
from PySide6.QtQuick import QQuickItem
from PySide6.QtTest import QTest

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'scripts/gamesub/python'))
from gamesub.police_metadata import PoliceState, project


def value(item,name):
    result=item.property(name)
    return result.toVariant() if isinstance(result,QJSValue) else result


def descendants(item):
    for child in item.childItems():
        yield child
        yield from descendants(child)


def effect(target,values,**q):
    return dict(target=target,operation='set',values=values,
                qualifiers=dict(time_scope='current',certainty='asserted',evidence_source='officer',**q))


def main():
    parser=argparse.ArgumentParser();parser.add_argument('--out-dir',type=Path,required=True)
    args=parser.parse_args();args.out_dir.mkdir(parents=True,exist_ok=True)
    app=QGuiApplication([]);engine=QQmlApplicationEngine();warnings=[];checks=[]
    engine.warnings.connect(lambda rows:warnings.extend(str(row) for row in rows))
    engine.loadData(b'''import QtQuick
import "overlay" as Display
Window { width:1920; height:1080; visible:true; color:"#18202a"
 Display.PoliceChannelOverlay { anchors.fill:parent; reducedMotion:true; currentTimeSec:100 }
}''',QUrl.fromLocalFile(str(ROOT/'qml/Veyra/PoliceRelationsTest.qml')))
    assert engine.rootObjects(),warnings
    window=engine.rootObjects()[0];hud=window.findChild(QQuickItem,'policeOverlay')
    plates=hud.findChildren(QQuickItem,'policeCaptionPlate')
    fixture=json.loads((ROOT/'scripts/gamesub/tests/fixtures/police_relations_metadata.json').read_text(encoding='utf-8'))
    captions=[dict(visible=True,identity=str(i),speakerRole='dispatcher' if i==0 else 'officer',
                  text='各单位继续跟进，注意前方车辆。'+str(i),sourceText='Continue following. '+str(i),showEnglish=True)
              for i in range(3)]
    hud.setProperty('captions',captions)
    def render(status,now=100,wait=70):
        hud.setProperty('currentTimeSec',float(now));hud.setProperty('status',deepcopy(status))
        QTest.qWait(wait);window.grabWindow()
    def texts(name):
        return [str(value(item,'text')) for item in descendants(hud)
                if item.objectName()==name and item.isVisible()]
    def check(name,condition):
        assert condition,name
        checks.append(name)
    def evaluate(expression):
        result,error=QQmlExpression(engine.rootContext(),hud,expression).evaluate()
        assert not error,expression
        return result.toVariant() if isinstance(result,QJSValue) else result
    serial=0
    def apply(state,*effects,stamp=100):
        nonlocal serial
        serial+=1
        state.apply(dict(confirmed=True,channel='test',occurrence=serial,updatedAt=stamp,
                         asset_id='qml-'+str(serial),updates={'_ui_effects':list(effects)}))
        return state.snapshot()
    for corner in ('topLeft','bottomRight'):
        hud.setProperty('position',corner)
        prefix=corner+': '
        state=PoliceState()
        apply(state,effect('visual',{'state':'lost'}),effect('location',{'place':'旧街道','role':'last_seen'}),stamp=99)
        snap=apply(state,*project(fixture['audio_3116ed000_0bd38fe8'])['_ui_effects'])
        render(snap)
        check(prefix+'following a person recovers visual and the perimeter',
              value(hud,'visualState')=='regained' and value(hud,'wantedDisplayState')=='pursuit')
        check(prefix+'generic appearance occupies the original centered description',
              '已知外貌' in texts('policeAppearanceDescription') and len(value(hud,'appearanceColumns'))==1)
        check(prefix+'generic knowledge does not fabricate actual descriptions',
              not snap.get('appearance',{}).get('description'))
        check(prefix+'direct contact hides known-position history',value(hud,'locationObj') is None)
        check(prefix+'all three independent radios remain active',sum(bool(value(p,'active')) for p in plates)==3)
        generic=snap
        window.grabWindow().save(str(args.out_dir/(corner+'-known.png')))

        render(dict(appearance=dict(subjectId='unattributed',known=True,updatedAt=100)))
        check(prefix+'knowledge-only status opens the detail card',value(hud,'hasAnyStatus'))
        render(dict(appearance=dict(subjectId='suspect_a',identityConfirmed=True,updatedAt=100)))
        check(prefix+'confirmed target without a name uses the existing identity badge',
              '身份已确认' in texts('policeIdentityLabel') and '嫌犯 A' in texts('policeAppearanceSubject'))
        render(dict(appearance=dict(subjectId='suspect_a',marking='染料包墨迹',updatedAt=100)))
        check(prefix+'marking-only facts have readable content',
              any('染料包墨迹' in text for text in texts('policeAppearanceDescription')))
        named=[dict(subjectId='lucia_caminos',name='露西娅',identityConfirmed=True,updatedAt=100),
               dict(subjectId='jason_duval',name='杰森',identityConfirmed=True,updatedAt=100)]
        render(dict(appearances=named))
        check(prefix+'named columns keep stable positions despite report order',
              [p['subjectId'] for p in value(hud,'appearanceColumns')]==['jason_duval','lucia_caminos'])
        render(dict(appearances=list(reversed(named))))
        check(prefix+'updating the other named person does not swap columns',
              [p['subjectId'] for p in value(hud,'appearanceColumns')]==['jason_duval','lucia_caminos'])

        # The same row falls back to a deployment point while visual is held.
        state=PoliceState()
        snap=apply(state,effect('location',{'place':'警力路口','role':'unit_destination'}),
                   effect('location',{'place':'目标街道','role':'observed'}),effect('visual',{'state':'visual'}))
        render(snap)
        check(prefix+'a hidden known position does not hide a valid deployment point',
              value(hud,'locationObj')['place']=='警力路口' and value(hud,'locationObj')['kind']=='deployment')
        render(dict(displayLocation=dict(kind='known',place='历史位置',updatedAt=10),
                    location=dict(place='历史位置',updatedAt=10),
                    deploymentLocation=dict(kind='deployment',place='部署点',updatedAt=20)),40)
        check(prefix+'shared-row switching keeps the latest valid whole-card clock',value(hud,'hasAnyStatus'))

        item=apply(PoliceState(),*project(fixture['audio_3dd50000_1e76bc93'])['_ui_effects'])['deployments'][0]
        label=evaluate('stageLabel('+json.dumps(item,ensure_ascii=False)+')')
        glyph=evaluate('stageGlyph('+json.dumps(item['stage'])+','+json.dumps(item['unit'])+','+json.dumps(item['direction'])+')')
        check(prefix+'return orders do not mean inbound support',label=='空中一号奉命返航' and glyph=='↶')
        label=evaluate('stageLabel({unit:"警力",stage:"authorized",direction:"outbound",action:"stand_down"})')
        check(prefix+'permission to disengage is a plan without claimed departure',label=='警力获准撤回')

        state=PoliceState();snap=apply(state,effect('deployment',{'unit':'特警','stage':'on_scene'}),stamp=97)
        render(snap)
        snap=apply(state,effect('deployment',{'unit':'特警','stage':'requested','additional':True}))
        render(snap)
        notice=value(hud,'supportNotice')
        check(prefix+'an additional request gets the existing temporary support notice',bool(notice and notice.get('noticeOnly')))
        check(prefix+'already arrived units keep their permanent chip',
              any(item['stage']=='on_scene' for item in value(hud,'deploymentItems')))
        QTest.qWait(2150)
        check(prefix+'a plan notice never replaces the arrived chip during its transfer',
              value(hud,'supportNotice') is None and all(item['stage']=='on_scene' for item in value(hud,'deploymentItems')))

        render(generic,129.9)
        check(prefix+'generic appearance remains through its existing 30 second deadline',value(hud,'hasAnyStatus'))
        render(generic,130)
        check(prefix+'generic appearance has no special perpetual lifetime',not value(hud,'hasAnyStatus'))
        check(prefix+'idle detail exit keeps all three radios',sum(bool(value(p,'active')) for p in plates)==3)
    check('no QML warnings',not warnings)
    result=dict(success=True,count=len(checks),checks=checks,warnings=warnings)
    (args.out_dir/'result.json').write_text(json.dumps(result,ensure_ascii=False,indent=2))
    print(json.dumps(dict(success=True,count=len(checks),warnings=warnings)))


if __name__=='__main__':
    main()
