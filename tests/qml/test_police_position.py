"""Check lower-right police anchoring, independent widths and live resize motion."""
import argparse
import copy
import json
import os
from pathlib import Path

os.environ.setdefault('QT_QPA_PLATFORM', 'offscreen')
os.environ.setdefault('QT_QUICK_BACKEND', 'software')
from PySide6.QtCore import QObject, QPointF, QRectF, QUrl
from PySide6.QtGui import QGuiApplication
from PySide6.QtQml import QQmlApplicationEngine, QJSValue
from PySide6.QtQuick import QQuickItem, QQuickWindow
from PySide6.QtTest import QTest

ROOT = Path(__file__).resolve().parents[2]


def val(obj, key):
    value = obj.property(key)
    return value.toVariant() if isinstance(value, QJSValue) else value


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
    warnings, checks = [], []
    engine.warnings.connect(lambda ws: warnings.extend(str(w) for w in ws))
    engine.loadData(b'''import QtQuick
import "overlay" as Display
Window { width:1920; height:1080; visible:true; color:"transparent"
    Display.Hud { objectName:"hud"; anchors.fill:parent }
}''', QUrl.fromLocalFile(str(ROOT/'qml/Veyra/PolicePositionTest.qml')))
    assert engine.rootObjects(), warnings
    win = engine.rootObjects()[0]
    hud = win.findChild(QObject, 'hud')
    police = win.findChild(QObject, 'policeOverlay')
    card = win.findChild(QObject, 'policeStatusCard')
    event = win.findChild(QObject, 'policeMajorEvent')

    def check(name, result):
        assert result, name
        checks.append(name)

    def rect(item):
        return item.mapRectToScene(QRectF(0, 0, item.width(), item.height()))

    def plate():
        return next(x for x in descendants(police)
                    if x.objectName() == 'policeCaptionPlate' and val(x, 'active'))

    minimal = dict(visual=dict(state='regained', updatedAt=99))
    full = dict(minimal,
                mobility=dict(mode='car', description='冒险家女妖', colorKey='red', updatedAt=98),
                location=dict(place='繁缕街上的鲍威尔建材仓库以北，沿滨海道路前往高速公路出口', updatedAt=98),
                threat=dict(label='确认持械', certainty='confirmed', updatedAt=98),
                deployments=[dict(unit='空中单位', stage='on_scene', updatedAt=98),
                             dict(unit='战术单位', stage='en_route', updatedAt=98)],
                clothing=[dict(subjectId='suspect_a', parts=dict(
                    headgear=dict(type='棒球帽', description='棒球帽', colorKey='black', updatedAt=98),
                    top=dict(type='战术背心', description='战术背心', colorKey='blue', updatedAt=98),
                    bottom=dict(type='紧身裤', description='紧身裤', colorKey='black', updatedAt=98))),
                    dict(subjectId='suspect_b', parts=dict(top=dict(type='夹克', description='夹克', colorKey='red', updatedAt=98)))])
    short = dict(visible=True, source='police', speakerRole='dispatcher',
                 translation='各单位注意路口。', original='All units, watch the junction.', audioId='position-test')
    long = dict(short, translation='各单位请注意，嫌犯驾驶一辆红色跑车向高速公路方向逃离。保持警戒，注意沿途车辆；空中单位继续观察，地面单位前往附近路口协助搜索。',
                original='All units, suspect driving a red sports car toward the highway. Air support, maintain observation. Ground units, assist with the search.', audioId='long-test')
    state = dict(active=True, reducedMotion=True, timeSeconds=100, policePosition='bottomRight',
                 policeDisplayMode=1, displayMode=2, policeStatus=full, caption=short)

    def apply(**changes):
        state.update(changes)
        hud.setProperty('hudState', copy.deepcopy(state))
        QTest.qWait(100)

    def edges(name, right=1888, bottom=972):
        a, b = rect(card), rect(plate())
        check(name+' has shared right edge and stable bottom anchor',
              abs(a.right()-right) < .02 and abs(b.right()-right) < .02 and abs(a.bottom()-bottom) < .02)
        check(name+' places the entire radio above the card with an 8px gap',
              abs(a.top()-b.bottom()-8*val(police,'hudScale')) < .02)
        check(name+' publishes the actual moved status obstruction', val(police,'statusBounds') == a)

    apply()
    edges('detailed bilingual')
    initial_card_width = card.width()
    native_prompts = QRectF(1320,980,600,100)
    check('detailed card and radio leave the native lower-right prompt band clear',
          not rect(card).intersects(native_prompts) and not rect(plate()).intersects(native_prompts))
    check('short radio keeps its independent 300px minimum', plate().width() == 300)
    win.grabWindow().save(str(args.out_dir/'detailed.png'))
    apply(caption=long)
    edges('long bilingual')
    check('long radio reaches 500px without widening the status card', plate().width() == 500 and card.width() == initial_card_width)
    win.grabWindow().save(str(args.out_dir/'long-bilingual.png'))
    tick = next(x for x in descendants(plate()) if x.objectName() == 'policeCaptionPrimaryTicker')
    phase = val(tick, 'resetKey')
    apply(policeStatus=minimal)
    edges('collapsed card')
    check('card contraction leaves the existing radio presentation intact',
          card.width() == 260 and plate().width() == 500 and bool(phase) and val(tick,'resetKey') == phase)

    event_state = dict(full, deployments=full['deployments']+[dict(unit='路障',stage='deploying',updatedAt=100)])
    apply(policeStatus=event_state)
    a,b,e = rect(card),rect(plate()),rect(event)
    check('temporary alert sits between radio and card without overlap',
          b.bottom() <= e.top() and e.bottom() <= a.top()
          and abs(a.bottom()-972) < .02 and abs(e.right()-1888) < .02)
    apply(policeDisplayMode=0)
    check('simple mode hides both status and alert while anchoring only radio',
          not card.isVisible() and not event.isVisible() and abs(rect(plate()).bottom()-972) < .02
          and abs(rect(plate()).right()-1888) < .02)
    check('simple radio leaves the same native lower-right prompt band clear',
          not rect(plate()).intersects(native_prompts))
    win.grabWindow().save(str(args.out_dir/'simple.png'))
    apply(caption=None)
    check('silent simple mode has no leftover corner content', not val(hud,'hasContent'))

    # Exercise the same production value snapshot used by preview and recording.
    for width,height,video in [(960,540,QRectF(0,0,960,540)),
                               (480,270,QRectF(0,0,480,270)),
                               (3840,2160,QRectF(0,0,3840,2160)),
                               (1920,1440,QRectF(0,0,1920,1440)),
                               (2560,1080,QRectF(0,0,2560,1080)),
                               (1920,1200,QRectF(0,60,1920,1080)),
                               (2560,1080,QRectF(320,0,1920,1080))]:
        win.setWidth(width); win.setHeight(height)
        apply(policeDisplayMode=1, policeStatus=full, caption=short, layout=dict(videoRect=video))
        scale = min(video.width()/1920, video.height()/1080)
        edges(str((width,height)), video.right()-32*scale, video.bottom()-108*scale)
        outline = win.findChild(QQuickItem, 'policeStatusOutline')
        raster = outline.findChild(QQuickItem, 'policeHudRaster')
        density = max(1, scale)
        check(str((width,height))+' draws the outline at display density',
              abs(raster.width()-outline.width()*density) < 1.01
              and abs(raster.height()-outline.height()*density) < 1.01)
        apply(policeDisplayMode=0)
        simple_bounds = rect(plate())
        check(str((width,height))+' simple radio clears the scaled native prompt band',
              abs(simple_bounds.bottom()-(video.bottom()-108*scale)) < .02
              and abs(simple_bounds.right()-(video.right()-32*scale)) < .02)
    win.setWidth(1920); win.setHeight(1080)
    apply(layout=None, policeDisplayMode=1, bottomInset=50)
    edges('native clearance already contains shallow player controls', 1888, 972)
    apply(bottomInset=100)
    edges('player controls inset', 1888, 948)
    apply(bottomInset=240)
    edges('tall player controls require additional clearance', 1888, 808)
    apply(bottomInset=0, policeStatus=minimal, caption=long, reducedMotion=False)
    QTest.qWait(700)
    apply(policeStatus=full)
    samples=[]
    for _ in range(35):
        samples.append((rect(card).right(),rect(card).bottom(),rect(plate()).right(),rect(plate()).bottom(),rect(card).top()))
        QTest.qWait(16)
    check('live card expansion stays attached to the right and bottom safe edges',
          all(abs(r-1888)<.02 and abs(b-972)<.02 and abs(cr-1888)<.02 for r,b,cr,cb,ct in samples))
    check('radio tracks the animated card without overlap or changing its width',
          all(abs(ct-cb-8)<.02 for r,b,cr,cb,ct in samples) and plate().width()==500)
    QTest.qWait(900)
    before = val(tick, 'offset')
    apply(policePosition='topLeft')
    check('switching corners preserves the running radio scroll position',
          before > 0 and val(tick, 'offset') >= before)
    apply(reducedMotion=True)
    check('corner switching preserves original top-left geometry', rect(card).topLeft()==QPointF(32,140))
    apply(policePosition='bottomRight', policeStatus=None, caption=short)
    check('caption-only detailed mode still uses the bottom safe edge',
          not card.isVisible() and abs(rect(plate()).bottom()-972)<.02)
    # Top-center entertainment speech must not pull a right-corner police caption away.
    entertainment=dict(visible=True, source='npc', original='Hello.', translation='你好。')
    apply(policeStatus=full, caption=dict(visible=True,channels=[short,entertainment]), position='top')
    check('top-center subtitles retain the selected lower-right police stack',
          not val(police,'captionOutsideStack') and rect(plate()).bottom() < rect(card).top())
    # The status card follows only its own setting; radio reuses the same
    # plates as its own position changes, and a detached card keeps control clearance.
    win.resize(1920,1080)
    radio_stack = win.findChild(QQuickItem, 'policeCaptionStack')
    more = dict(long,audioId='long-second',speakerRole='officer',updatedAt=99)
    latest = dict(short,audioId='short-newest',speakerRole='officer',updatedAt=100)
    inputs = dict(visible=True, channels=[long,more,latest])
    apply(caption=inputs,position='belowOfficial',bottomInset=0,policeStatus=full,
          layout=dict(videoRect=QRectF(0,0,1920,1080)),policeStatusPosition='bottomRight')
    for preset,edge,direction,anchor in (
            ('topLeft','left','down',140), ('belowWanted','right','down',204),
            ('aboveMinimap','left','up',868), ('bottomRight','right','up',None)):
        apply(policeRadioPosition=preset)
        r = rect(radio_stack)
        check(preset+' anchors the three captions to its own side',abs((r.left() if edge=='left' else r.right())
              -(32 if edge=='left' else 1888))<.02)
        check(preset+' expands vertically away from its selected edge',
              val(police,'radioAnchoredBelow')==(direction=='up'))
        if anchor is not None:
            check(preset+' uses the native-UI clearance',abs((r.top() if direction=='down' else r.bottom())-anchor)<.02)
        check(preset+' keeps the card at the configured right edge',abs(rect(card).right()-1888)<.02)
        check(preset+' gives an independent right-bottom card the lower safe edge',
              abs(rect(card).bottom()-(972 if preset=='bottomRight' else 1004))<.02)
        if preset=='bottomRight':
            check('only the two matching lower-right presets form a stack',abs(rect(card).top()-r.bottom()-8)<.02)
        win.grabWindow().save(str(args.out_dir/f'presets-{preset}.png'))
    apply(policeRadioPosition='belowWanted', bottomInset=160)
    check('player controls still constrain the lowered card',abs(rect(card).bottom()-(1080-160-32))<.02)
    apply(policeRadioPosition='bottomRight', policeStatusPosition='topLeft', bottomInset=0)
    check('changing just the card leaves bottom-right radio at its own baseline',
          rect(card).topLeft()==QPointF(32,140) and abs(rect(radio_stack).bottom()-972)<.02)
    # The same content reads outward from the screen anchor in either corner.
    headline = win.findChild(QQuickItem, 'policeVisualHeadline')
    age = win.findChild(QQuickItem, 'policeVisualAge')
    support_rows = win.findChild(QQuickItem, 'policeSupportSection')
    apply(policeRadioPosition='topLeft',policeStatusPosition='topLeft')
    check('left-top places the headline before support and its age on the right',
          headline.isVisible() and support_rows.isVisible() and rect(headline).bottom()<rect(support_rows).top()
          and rect(age).left()>rect(headline).center().x())
    left_card = rect(card)
    left_blocks = [rect(headline),rect(support_rows)]
    win.grabWindow().save(str(args.out_dir/'mirror-topLeft.png'))
    apply(policeRadioPosition='bottomRight',policeStatusPosition='bottomRight')
    check('right-bottom mirrors the headline, support and timestamp without rotating them',
          rect(support_rows).bottom()<rect(headline).top() and rect(age).right()<rect(headline).center().x())
    right_card = rect(card)
    for left, right in zip(left_blocks,[rect(headline),rect(support_rows)]):
        check('right-bottom section is the vertical reflection of its top-left position',
              abs(right.top()-right_card.top()-(left_card.bottom()-left.bottom()))<=1)
    win.grabWindow().save(str(args.out_dir/'mirror-bottomRight.png'))

    apply(policeRadioPosition='aboveMinimap', policeStatusPosition='bottomRight')
    win.resize(960,540)
    apply(layout=dict(videoRect=QRectF(0,0,960,540)))
    check('split presets retain half-size native safe margins',
          abs(rect(radio_stack).left()-16)<.02 and abs(rect(radio_stack).bottom()-434)<.02
          and abs(rect(card).right()-944)<.02 and abs(rect(card).bottom()-502)<.02)
    apply(active=False)
    check('disabled HUD releases all corner content', not val(hud,'hasContent'))
    check('no QML warnings', not warnings)
    result=dict(success=True,checks=checks,warnings=warnings,windows_player_built=False)
    (args.out_dir/'result.json').write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    print(json.dumps(result,ensure_ascii=False))
    win.close();engine.deleteLater();QTest.qWait(30)


if __name__ == '__main__':
    main()
