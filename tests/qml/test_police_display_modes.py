"""Exercise the production police display and corner settings through pointer input."""
import argparse
import json
import os
from pathlib import Path

os.environ.setdefault('QT_QPA_PLATFORM', 'offscreen')
os.environ.setdefault('QT_QUICK_BACKEND', 'software')
from PySide6.QtCore import QObject, Property, Signal, Slot, QUrl, QPoint, QPointF, QRect, Qt
from PySide6.QtGui import QGuiApplication
from PySide6.QtQml import QQmlApplicationEngine, QJSValue
from PySide6.QtQuick import QQuickItem, QQuickWindow
from PySide6.QtTest import QTest

ROOT = Path(__file__).resolve().parents[2]


class Bridge(QObject):
    preferencesChanged = Signal()

    def __init__(self):
        super().__init__()
        self.prefs = {}
        self.selected = []
        self.positions = []

    @Property('QVariantMap', notify=preferencesChanged)
    def preferences(self):
        return self.prefs

    @Slot(str, 'QVariant', result=bool)
    def setPreference(self, key, value):
        self.prefs = {**self.prefs, key: int(value)}
        (self.positions if key == 'gameSubPolicePosition' else self.selected).append(int(value))
        self.preferencesChanged.emit()
        return True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out-dir', type=Path, required=True)
    args = parser.parse_args()
    args.out_dir.mkdir(parents=True, exist_ok=True)
    app = QGuiApplication([])
    bridge = Bridge()
    engine = QQmlApplicationEngine()
    engine.rootContext().setContextProperty('veyra', bridge)
    warnings = []
    engine.warnings.connect(lambda ws: warnings.extend(str(w) for w in ws))
    # Load the production row verbatim, without needing the Windows player bridge.
    settings = (ROOT/'qml/Veyra/SettingsPage.qml').read_text(encoding='utf-8')
    rows = []
    for name in ('gamesub-police-display-row', 'gamesub-police-position-row'):
        start = settings.index('                        VRow {\n                            objectName: "'+name+'"')
        depth, end = 0, start
        for idx in range(settings.index('{', start), len(settings)):
            if settings[idx] == '{':
                depth += 1
            elif settings[idx] == '}':
                depth -= 1
                if depth == 0:
                    end = idx + 1
                    break
        rows.append(settings[start:end])
    row = '\n'.join(rows)
    status = dict(visual=dict(state='lost', updatedAt=99),
                  location=dict(place='繁缕街上的鲍威尔建材', source='officer', updatedAt=95),
                  mobility=dict(mode='vehicle', description='冒险家女妖', model='冒险家女妖', colorKey='red', updatedAt=97),
                  deployments=[dict(unit='air', stage='en_route', label='空中单位在途', updatedAt=100)],
                  majorEvent=dict(kind='officer_down', label='警员倒地', updatedAt=100))
    caption = dict(visible=True, source='police', speakerRole='officer',
                   translation='调度中心，嫌犯驾驶红色冒险家女妖，最后出现在繁缕街上的鲍威尔建材。',
                   original='Dispatch, suspect last seen near Powell’s.', audioId='mode-demo', presentationId='mode-demo')
    engine.rootContext().setContextProperty('fixtureStatus', status)
    engine.rootContext().setContextProperty('fixtureCaption', caption)
    qml = '''import QtQuick
import QtQuick.Layouts
import "overlay" as Display
Window {
    id:testWindow
    width:1920; height:1240; visible:true; color:"#101010"
    property var currentCaption: fixtureCaption
    ColumnLayout { x:24; y:20; width:1040; %s }
    Display.Hud {
        objectName:"hud"; x:0; y:160; width:1920; height:1080
        hudState: ({active:true, caption:testWindow.currentCaption, policeStatus:fixtureStatus,
            policeDisplayMode:Number(veyra.preferences.gameSubPoliceDisplayMode ?? 1),
            policePosition:Number(veyra.preferences.gameSubPolicePosition ?? 0) === 1 ? "bottomRight" : "topLeft",
            timeSeconds:101, reducedMotion:true})
    }
}''' % row
    engine.loadData(qml.encode(), QUrl.fromLocalFile(str(ROOT/'qml/Veyra/PoliceDisplayModeTest.qml')))
    if not engine.rootObjects():
        raise AssertionError(warnings)
    win = engine.rootObjects()[0]
    hud = win.findChild(QObject, 'hud')
    seg = win.findChild(QQuickItem, 'set-gamesub-police-display-mode')
    position_seg = win.findChild(QQuickItem, 'set-gamesub-police-position')
    police = win.findChild(QObject, 'policeOverlay')
    checks = []

    def val(obj, key):
        value = obj.property(key)
        return value.toVariant() if isinstance(value, QJSValue) else value

    def check(name, result):
        if not result:
            diagnostic = dict(check=name, selected=bridge.selected, current=seg.property('current'),
                              showStatus=val(police, 'showStatus'), caption=val(police, 'captionVisible'),
                              status=val(police, 'hasAnyStatus'), major=val(police, 'majorEventObj'),
                              statusVisible=win.findChild(QQuickItem, 'policeStatusCard').isVisible(),
                              alertVisible=win.findChild(QQuickItem, 'policeMajorEvent').isVisible())
            (args.out_dir/'failure.json').write_text(json.dumps(diagnostic, ensure_ascii=False, indent=2)+'\n')
            print(json.dumps(diagnostic, ensure_ascii=False))
            raise AssertionError(name)
        checks.append(name)

    def items(parent):
        for child in parent.childItems():
            yield child
            yield from items(child)

    def click(label, control=seg):
        text = next(x for x in items(control) if x.property('text') == label)
        pos = text.mapToScene(QPointF(text.width()/2, text.height()/2))
        QTest.mouseClick(win, Qt.LeftButton, Qt.NoModifier, QPoint(round(pos.x()), round(pos.y())))
        QTest.qWait(220)

    crop = QRect(20, 12, 1080, 650)
    QTest.qWait(150)
    check('missing preference defaults to detailed information', seg.property('current') == '1' and val(police, 'hasAnyStatus'))
    win.grabWindow().copy(crop).save(str(args.out_dir/'detailed.png'))
    click('简洁播报')
    check('settings pointer selects caption only and hides all status/alerts',
          bridge.selected == [0] and seg.property('current') == '0'
          and val(police, 'captionVisible') and not val(police, 'hasAnyStatus')
          and val(police, 'majorEventObj') is None and val(police, 'statusBounds').width() == 0
          and not win.findChild(QQuickItem, 'policeStatusCard').isVisible()
          and not win.findChild(QQuickItem, 'policeMajorEvent').isVisible())
    win.grabWindow().copy(crop).save(str(args.out_dir/'simple.png'))
    click('详细信息')
    check('detailed restores original information without refreshing timestamps',
          bridge.selected == [0, 1] and val(police, 'hasAnyStatus')
          and val(police, 'majorEventObj')['updatedAt'] == 100
          and val(police, 'status') == status and val(police, 'captionVisible'))
    win.setProperty('currentCaption', None)
    click('简洁播报')
    check('simple without a caption leaves no overlay or stale alert', not hud.property('hasContent'))
    check('missing corner preference keeps the existing upper-left layout',
          position_seg.property('current') == '0' and val(police, 'position') == 'topLeft')
    click('右下角', position_seg)
    win.setProperty('currentCaption', caption)
    QTest.qWait(100)
    check('corner setting also moves the simple caption without restoring status',
          bridge.positions == [1] and val(police, 'bottomRight')
          and val(police, 'captionVisible') and not val(police, 'hasAnyStatus'))
    click('详细信息')
    bounds = val(police, 'statusBounds')
    check('detailed mode restores facts at the lower-right safe edge',
          abs(bounds.right()-1888) < .01 and abs(bounds.bottom()-948) < .01
          and val(police, 'status') == status and val(police, 'majorEventObj')['updatedAt'] == 100)
    win.grabWindow().save(str(args.out_dir/'bottom-right.png'))
    click('左上角', position_seg)
    bounds = val(police, 'statusBounds')
    check('switching back restores upper-left geometry and keeps the display mode',
          bridge.positions == [1, 0] and val(police, 'hasAnyStatus')
          and bounds.topLeft() == QPointF(32,140) and seg.property('current') == '1')
    check('no QML warnings', not warnings)
    result = dict(success=True, checks=checks, selected=bridge.selected, warnings=warnings,
                  windows_player_built=False, persistence='production generic preference save path; not executed by this Qt-only bridge')
    (args.out_dir/'result.json').write_text(json.dumps(result, ensure_ascii=False, indent=2)+'\n')
    print(json.dumps(result, ensure_ascii=False))
    win.close()
    engine.deleteLater()
    QTest.qWait(30)


if __name__ == '__main__':
    main()
