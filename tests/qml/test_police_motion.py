"""Exercise interrupted police HUD motion in the production Qt Quick component."""
import argparse
import copy
import json
import os
from pathlib import Path

os.environ.setdefault('QT_QPA_PLATFORM', 'offscreen')
os.environ.setdefault('QT_QUICK_BACKEND', 'software')
from PySide6.QtCore import QObject, QPointF, QUrl
from PySide6.QtGui import QGuiApplication
from PySide6.QtQml import QQmlApplicationEngine, QJSValue
from PySide6.QtQuick import QQuickWindow
from PySide6.QtTest import QTest

ROOT = Path(__file__).resolve().parents[2]


def value(obj, key):
    v = obj.property(key)
    return v.toVariant() if isinstance(v, QJSValue) else v


def descendants(item):
    for child in item.childItems():
        yield child
        yield from descendants(child)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out-dir', type=Path, required=True)
    args = parser.parse_args()
    args.out_dir.mkdir(parents=True, exist_ok=True)
    app = QGuiApplication([])
    engine = QQmlApplicationEngine()
    warnings, checks, traces = [], [], {}
    engine.warnings.connect(lambda ws: warnings.extend(str(w) for w in ws))
    engine.loadData(b'''import QtQuick
import "overlay" as Display
Window { width:1920; height:1080; visible:true; color:"transparent"
    Display.PoliceChannelOverlay { anchors.fill:parent; reducedMotion:true }
}''', QUrl.fromLocalFile(str(ROOT/'qml/Veyra/PoliceMotionTest.qml')))
    assert engine.rootObjects(), warnings
    win = engine.rootObjects()[0]
    hud = win.findChild(QObject, 'policeOverlay')
    panel = win.findChild(QObject, 'policeStatusPanel')
    card = win.findChild(QObject, 'policeStatusCard')
    card_w = win.findChild(QObject, 'policeCardWidthMotion')
    content = win.findChild(QObject, 'policeStatusContent')

    def items(name):
        return [x for x in descendants(hud) if x.objectName() == name]

    def person(key):
        return next(x for x in items('policeAppearanceRow') if value(x, 'subjectId') == key)

    def garment(p, key):
        return next(x for x in descendants(p) if x.objectName() == 'policeClothingRow' and value(x, 'partKey') == key)

    def unit(key):
        return next(x for x in items('policeDeploymentChip') if value(x, 'fact')['unit'] == key)

    def plate():
        return next(x for x in items('policeCaptionPlate') if value(x, 'active'))

    def check(name, yes):
        assert yes, name
        checks.append(name)

    def apply(state, immediate=False):
        hud.setProperty('reducedMotion', immediate)
        hud.setProperty('status', copy.deepcopy(state))
        if immediate:
            QTest.qWait(40)
            win.grabWindow()

    def sample(name, milliseconds=650):
        out = []
        for t in range(0, milliseconds, 10):
            QTest.qWait(10)
            if name == 'expansion':
                for block in descendants(hud):
                    if value(block, 'bottomInCard') is not None and value(block, 'active') and block.opacity() > .01:
                        assert value(block, 'bottomInCard') <= panel.height()+.5, 'new section clipped by expanding frame'
            out.append(dict(t=t+10, width=card.width(), height=card.height(),
                inner=content.width(), caption_y=plate().mapToScene(QPointF()).y(),
                caption_w=plate().width(), velocity=value(card_w, 'velocity'),
                units=[(value(x, 'fact')['unit'], x.x(), x.y(), x.width(), x.opacity(), x.scale()) for x in items('policeDeploymentChip')]))
        traces[name] = out
        return out

    def part(kind, color='black'):
        return dict(type=kind, description=kind, colorKey=color, updatedAt=99)

    minimal = dict(visual=dict(state='regained', updatedAt=99))
    full = dict(minimal, visual=dict(state='lost',updatedAt=99),
        mobility=dict(mode='car', description='冒险家女妖', colorKey='red', updatedAt=98),
        location=dict(place='繁缕街上的鲍威尔建材', source='officer', updatedAt=98),
        threat=dict(label='确认持械', certainty='confirmed', updatedAt=98),
        clothing=[dict(subjectId='suspect_a', parts=dict(headgear=part('棒球帽'),top=part('战术背心','blue'),bottom=part('紧身裤'))),
                  dict(subjectId='suspect_b', parts=dict(top=part('夹克','red')))],
        deployments=[dict(unit='空中单位',stage='on_scene',updatedAt=98),dict(unit='战术单位',stage='en_route',updatedAt=98)])
    wide = copy.deepcopy(full)
    wide['location']['place'] = '繁缕街上的鲍威尔建材仓库以北、沿滨海道路前往高速公路出口附近'
    wide['deployments'].append(dict(unit='急救单位',stage='en_route',updatedAt=98))
    caption = dict(visible=True,identity='motion-fixed',speakerRole='officer',text='注意前方路口。',updatedAt=99)
    hud.setProperty('currentTimeSec', 100.)
    hud.setProperty('caption', caption)

    # TC-01: accepted terminal layouts plus a single shared geometric clock.
    terminal = []
    for i, state in enumerate((minimal, full, wide)):
        apply(state, True)
        terminal.append((card.width(), card.height()))
        check('terminal geometry contains the measured font and content '+str(i),
              260 <= card.width() <= 300 and card.height() == content.height()+18)
    check('terminal widths remain bounded and heights follow added facts',
          terminal[0][0] == 260 and terminal[2][0] == 300
          and terminal[0][1] < terminal[1][1] < terminal[2][1])
    apply(minimal, True)
    apply(full)
    expansion = sample('expansion')
    check('expansion is monotonic', all(a['height'] <= b['height'] for a,b in zip(expansion, expansion[1:])))
    check('internal layout uses the final width throughout expansion', len({x['inner'] for x in expansion}) == 1)
    check('radio follows card height with exactly eight pixels of space',
          all(abs(x['caption_y']-140-x['height']-8) < .01 for x in expansion))
    check('short radio stays independent of the upper width animation',all(x['caption_w'] == 300 for x in expansion))
    check('new content waits for the expanding plate to contain its glyphs',True)
    check('shared frame clock stops after settling',not value(hud,'layoutAnimating'))

    # TC-02: A and A's top garment survive B's arrival/removal unchanged.
    one = dict(minimal, clothing=[dict(subjectId='suspect_a',parts=dict(top=part('战术背心','blue'),bottom=part('紧身裤')))])
    two = copy.deepcopy(one)
    two['clothing'].append(dict(subjectId='suspect_b',parts=dict(headgear=part('棒球帽'),top=part('夹克','red'))))
    apply(one, True)
    a, top = person('suspect_a'), garment(person('suspect_a'), 'top')
    old_top_y = top.y()
    apply(two)
    QTest.qWait(25)
    check('existing suspect delegate survives one to two people',person('suspect_a') == a and garment(a,'top') == top)
    check('existing clothes do not replay their entry highlight',
          all(value(x,'highlight') == 0 for x in a.findChildren(QObject,'policeFactMotion') if value(x,'factKey') == 'clothing:suspect_a:top'))
    QTest.qWait(650)
    check('each two-garment outfit keeps its own evenly spaced slots',
          top.y() == old_top_y and top.y() < garment(person('suspect_a'),'bottom').y()
          and garment(person('suspect_b'),'headgear').y() == top.y()
          and garment(person('suspect_b'),'top').y() == garment(person('suspect_a'),'bottom').y())
    b = person('suspect_b')
    apply(one)
    QTest.qWait(40)
    check('outgoing suspect remains as a fading view',b in items('policeAppearanceRow') and 0 < b.opacity() < 1)
    apply(two)
    QTest.qWait(650)
    check('reactivation during exit reuses the same suspect',person('suspect_b') == b and b.opacity() == 1)
    unknown = copy.deepcopy(two)
    unknown['clothing'][1]['subjectId'] = 'unattributed'
    apply(unknown,True)
    apply(two)
    QTest.qWait(25)
    check('replacing an unattributed report never creates a third visible suspect',
          len([x for x in items('policeAppearanceRow') if x.isVisible()]) <= 2)
    QTest.qWait(650)

    # TC-03: deterministic terminal packing, no Flow during interpolation.
    apply(full, True)
    air, tactical = unit('空中单位'),unit('战术单位')
    apply(wide)
    packing = sample('three_units_wide')
    check('two units stay on the first row and a third wraps inside the minimap width',len(items('policeDeploymentChip')) == 3 and air.y() == tactical.y() and unit('急救单位').y() > air.y())
    check('retained support delegates survive layout change',unit('空中单位') == air and unit('战术单位') == tactical)
    check('arrival never scales text',all(u[-1] == 1 for x in packing for u in x['units']))
    narrow_three = copy.deepcopy(full)
    narrow_three['deployments'] = wide['deployments']
    apply(narrow_three)
    wrapping = sample('three_units_narrow')
    third_y = [next(u[2] for u in x['units'] if u[0] == '急救单位') for x in wrapping]
    check('third unit keeps one stable wrapped slot during width changes',third_y[-1] > 0 and len(set(third_y)) == 1)
    x,y = tactical.x(),tactical.y()
    no_tactical = copy.deepcopy(narrow_three)
    no_tactical['deployments'] = [d for d in narrow_three['deployments'] if d['unit'] != '战术单位']
    apply(no_tactical)
    QTest.qWait(50)
    check('retiring support freezes its slot during fade',tactical.x() == x and tactical.y() == y and 0 < tactical.opacity() < 1)
    QTest.qWait(650)
    check('retired support is removed after its fade',not any(value(x,'fact')['unit'] == '战术单位' for x in items('policeDeploymentChip')))

    # TC-04/05: old targets are never queued; retarget preserves velocity.
    apply(minimal, True)
    apply(wide)
    QTest.qWait(90)
    position,velocity = value(card_w,'value'),value(card_w,'velocity')
    hud.setProperty('statusMaxWidth',280.)
    check('mid-flight retarget preserves current position and velocity',value(card_w,'value') == position and value(card_w,'velocity') == velocity and velocity > 0)
    QTest.qWait(60)
    hud.setProperty('statusMaxWidth',295.)
    retarget = sample('interrupted')
    check('latest width wins without replaying the intermediate target',card.width() == 295)
    check('ticker remains reset while layout is moving',all(value(x,'offset') == 0 for x in items('policeLocationValue')))
    hud.setProperty('statusMaxWidth',300.)
    QTest.qWait(650)

    # TC-06: event insertion/expiry keeps caption position rigidly attached.
    apply(full,True)
    event = dict(full,deployments=full['deployments']+[dict(unit='路障',stage='deploying',updatedAt=100)])
    apply(event)
    event_in = sample('event_in')
    check('support notice height grows over multiple frames',len({x['caption_y'] for x in event_in}) > 5)
    apply(full)
    event_out = sample('event_out')
    check('event removal returns caption to its original gap',abs(plate().mapToScene(QPointF()).y()-140-card.height()-8) < .01)
    apply(wide)
    QTest.qWait(70)
    hud.setProperty('reducedMotion',True)
    QTest.qWait(30)
    check('reduced motion immediately reaches terminal dimensions',(card.width(),card.height()) == terminal[-1])
    check('reduced motion immediately clears velocities',all(value(x,'velocity') == 0 for x in hud.findChildren(QObject,'policeCardWidthMotion')))
    check('no QML warnings',not warnings)
    result=dict(success=True,count=len(checks),checks=checks,warnings=warnings,traces=traces)
    (args.out_dir/'result.json').write_text(json.dumps(result,ensure_ascii=False,indent=2))
    print(json.dumps(dict(success=True,count=len(checks),warnings=warnings)))
    win.close()


if __name__ == '__main__':
    main()
