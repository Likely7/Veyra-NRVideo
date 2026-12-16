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
from gamesub.police_semantics import normalize_player_effects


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
              '身份已确认' in texts('policeIdentityLabel') and '嫌犯 A' in texts('policeAppearanceSubject')
              and '已知外貌' in texts('policeAppearanceDescription'))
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
        vehicle=apply(PoliceState(),*project(fixture['audio_100417000_00b9d653'])['_ui_effects'])
        render(vehicle)
        check(prefix+'new vehicle sight does not invent known appearance',
              value(hud,'visualState')=='visual' and not value(hud,'appearanceColumns'))
        for name in ('commentary: suspect driving recklessly','commentary: suspect driving against traffic'):
            state=PoliceState()
            apply(state,effect('mobility',{'mode':'car','model':'已知车'}),stamp=99)
            filtered=normalize_player_effects({'confirmed':{'events':[{'native_rule_name':name}]}},
                [effect('mobility',{'description':'驾驶点评'})])
            render(apply(state,*filtered))
            check(prefix+'driving commentary preserves the identified car '+name,
                  value(hud,'mobilityObj')['model']=='已知车')
        direction=normalize_player_effects({},[effect('location',{'role':'suspect_travel_direction','direction':'north'})])
        check(prefix+'direction-only metadata has no fabricated empty place','place' not in direction[0]['values'])
        state=PoliceState()
        apply(state,effect('visual',{'state':'lost'}),stamp=99)
        render(apply(state,effect('appearance',{'description':'短发'},action_phase='observed')))
        check(prefix+'observed person after loss retains regained headline',value(hud,'headerLabel')=='重新目视')
        state=PoliceState()
        apply(state,effect('wantedPhase',{'state':'inactive'}),effect('search',{'state':'standdown'}),stamp=99)
        snap=apply(state,effect('wantedPhase',{'state':'reported'}),effect('mobility',{'mode':'car','model':'新车'}),
                   effect('location',{'place':'新街道','role':'observed'}))
        render(snap)
        check(prefix+'new case after standdown shows new vehicle and location',
              not value(hud,'isStandDown') and value(hud,'mobilityObj')['model']=='新车'
              and value(hud,'locationObj')['place']=='新街道')
        check(prefix+'reported phase without visual uses the report icon',value(hud,'visualIconState')=='reported')
        check(prefix+'legacy full names render as short names',
              evaluate('appearanceSubjectLabel({identityConfirmed:true,name:"杰森·杜瓦尔"})')=='杰森'
              and evaluate('appearanceSubjectLabel({identityConfirmed:true,name:"露西娅·卡米诺斯"})')=='露西娅')
        window.grabWindow().save(str(args.out_dir/(corner+'-new-case.png')))
        for named_first in (True,False):
            state=PoliceState()
            identity=effect('appearance',{'subjectId':'jason_duval','name':'杰森','identityConfirmed':True})
            details=[effect('appearance',{'marking':'染料包墨迹'}),effect('clothing',{'subjectId':'unattributed',
                       'parts':{'top':{'type':'夹克','description':'夹克','colorKey':'blue'}}})]
            apply(state,*([identity] if named_first else details),stamp=99)
            render(apply(state,*(details if named_first else [identity])))
            columns=value(hud,'appearanceColumns')
            check(prefix+'single Jason dye and clothes merge in either arrival order '+str(named_first),
                  len(columns)==1 and columns[0]['dyeMarked'] and columns[0]['rows']
                  and columns[0]['subjectId']=='jason_duval')
            title=next(i for i in descendants(hud) if i.objectName()=='policeAppearanceSubject' and i.isVisible())
            check(prefix+'named Jason title remains magenta '+str(named_first),value(title,'color').redF()>.98)
        window.grabWindow().save(str(args.out_dir/(corner+'-jason-dye-clothes.png')))
        render(dict(appearances=[dict(subjectId='suspect_a',description='嫌犯甲',updatedAt=100)],
                    appearance=dict(subjectId='unattributed',description='独立描述',updatedAt=100)))
        check(prefix+'independent singular appearance is retained alongside one list entry',
              len(value(hud,'appearanceColumns'))==2)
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
        check(prefix+'return orders do not mean inbound support',label=='空中单位返航中' and glyph=='↶')
        label=evaluate('stageLabel({unit:"警力",stage:"authorized",direction:"outbound",action:"stand_down"})')
        check(prefix+'outbound permission uses the concise withdrawal label',label=='警力撤离中')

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

        state=PoliceState()
        snap=apply(state,effect('visual',{'state':'lost'}),effect('search',{'state':'active'}),
            effect('appearance',{'subjectId':'unattributed','description':'拉丁裔女性','marking':'染料包墨迹'}),
            effect('clothing',{'subjectId':'unattributed','parts':{
                'headgear':{'description':'黑色帽子','type':'帽子','colorKey':'black'},
                'top':{'description':'白色衬衫','type':'衬衫','colorKey':'white'},
                'bottom':{'description':'蓝色牛仔裤','type':'牛仔裤','colorKey':'blue'}}}))
        render(snap)
        check(prefix+'anonymous clothes and description use one column',len(value(hud,'appearanceColumns'))==1)
        check(prefix+'three garment rows coexist with dye title',value(hud,'clothingRowCount')==3)
        titles=[i for i in descendants(hud) if i.objectName()=='policeAppearanceSubject' and i.isVisible()]
        check(prefix+'dye title is vivid magenta',bool(titles) and value(titles[0],'color').name()=='#ff4fd8')
        check(prefix+'single backend action headline',value(hud,'headerLabel')=='失去目视 · 搜寻中')
        check(prefix+'no secondary search row',not texts('policeSearchDetail'))
        window.grabWindow().save(str(args.out_dir/(corner+'-dye-clothes-search.png')))
        named[0]['name']='露西娅';named[1]['name']='杰森'
        snap=apply(PoliceState(),effect('appearance',named[0]),effect('appearance',named[1]),
                   effect('threat',{'certainty':'confirmed','label':'重武器'}))
        render(snap)
        check(prefix+'true names omit redundant identity badge',not value(hud,'identityInAppearanceHeader'))
        window.grabWindow().save(str(args.out_dir/(corner+'-protagonists-heavy.png')))
        state=PoliceState()
        snap=apply(state,*[effect('deployment',{'unit':unit,'stage':'on_scene'}) for unit in ('特警','空中一号','路障')])
        render(snap,wait=7200)
        window.grabWindow().save(str(args.out_dir/(corner+'-support-roadblock.png')))
        snap=apply(state,effect('wantedPhase',{'state':'inactive'}),effect('search',{'state':'standdown'}))
        render(snap)
        check(prefix+'standdown clears support and notice',not value(hud,'supportNotice') and not value(hud,'availableDeploymentItems'))
        check(prefix+'inactive phase retains standdown dash icon',value(hud,'visualIconState')=='')
        window.grabWindow().save(str(args.out_dir/(corner+'-standdown.png')))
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
