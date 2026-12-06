"""Exercise the production NPC mode control with actual Qt pointer events."""
import argparse
import json
import os
from pathlib import Path
import sys

os.environ.setdefault('QT_QPA_PLATFORM', 'offscreen')
os.environ.setdefault('QT_QUICK_BACKEND', 'software')
from PySide6.QtCore import QObject, Property, Signal, QUrl, QPoint, QPointF, Qt, qVersion
from PySide6.QtGui import QGuiApplication
from PySide6.QtQml import QQmlApplicationEngine
from PySide6.QtQuick import QQuickItem, QQuickWindow
from PySide6.QtTest import QTest

ROOT=Path(__file__).resolve().parents[2]


class Bridge(QObject):
    preferencesChanged=Signal()
    def __init__(self):
        super().__init__()
        self.mode=1
        self.selected=[]
    @Property(int, notify=preferencesChanged)
    def gameSubNpcMode(self): return self.mode
    @gameSubNpcMode.setter
    def gameSubNpcMode(self, value):
        self.mode=value
        self.selected.append(value)
        self.preferencesChanged.emit()
    @Property('QVariantMap', constant=True)
    def shortcuts(self): return {'toggleNpcMode':'Shift+F8'}


def main():
    p=argparse.ArgumentParser()
    p.add_argument('--out-dir',type=Path,required=True)
    args=p.parse_args()
    args.out_dir.mkdir(parents=True,exist_ok=True)
    app=QGuiApplication(sys.argv)
    bridge=Bridge()
    engine=QQmlApplicationEngine()
    engine.rootContext().setContextProperty('testBridge',bridge)
    warnings=[]
    engine.warnings.connect(lambda ws:warnings.extend(str(w) for w in ws))
    engine.loadData(b'''import QtQuick
import QtQuick.Layouts
Window {
    width: 760; height: 170; visible: true; color: "#171A20"
    ColumnLayout {
        anchors.fill: parent; anchors.margins: 20
        NpcSubtitleModeRow { bridge: testBridge }
        Item { Layout.fillHeight: true }
    }
}''',QUrl.fromLocalFile(str(ROOT/'qml/Veyra/NpcModeTest.qml')))
    if not engine.rootObjects(): raise AssertionError(warnings)
    win=engine.rootObjects()[0]
    QTest.qWait(100)
    row=win.findChild(QObject,'npc-subtitle-mode-row')
    seg=win.findChild(QQuickItem,'set-gamesub-npc-mode')
    assert seg is not None and row is not None
    checks=[]
    def check(name,value):
        if not value: raise AssertionError(name)
        checks.append(name)
    def click(which):
        # Locate the production option label and send a pointer event to it.
        def items(parent):
            for child in parent.childItems():
                yield child
                yield from items(child)
        labels=[o for o in items(seg) if o.property('text')==which]
        assert len(labels)==1,(which,labels)
        label=labels[0]
        pos=label.mapToScene(QPointF(label.width()/2,label.height()/2))
        QTest.mouseClick(win,Qt.LeftButton,Qt.NoModifier,QPoint(round(pos.x()),round(pos.y())))
        QTest.qWait(80)
    check('default_standard',bridge.mode==1 and seg.property('current')=='1')
    check('standard_explanation','简短回应' in row.property('hint'))
    win.grabWindow().save(str(args.out_dir/'standard.png'))
    click('低误报')
    check('pointer_selects_precision',bridge.mode==0 and seg.property('current')=='0')
    check('precision_explanation','更谨慎' in row.property('hint'))
    click('标准')
    check('pointer_selects_standard',bridge.mode==1 and seg.property('current')=='1')
    bridge.gameSubNpcMode=0
    QTest.qWait(80)
    bridge.gameSubNpcMode=1
    QTest.qWait(80)
    check('external_change_updates_selection',seg.property('current')=='1')
    win.setWidth(380)
    QTest.qWait(80)
    check('narrow_layout_keeps_control_inside',seg.mapToScene(QPointF(0,0)).x()>=0
          and seg.mapToScene(QPointF(seg.width(),0)).x()<=win.width())
    win.grabWindow().save(str(args.out_dir/'standard-narrow.png'))
    bridge.gameSubNpcMode=0
    win.setWidth(760)
    QTest.qWait(80)
    win.grabWindow().save(str(args.out_dir/'precision.png'))
    check('shortcut_hint',row.property('value')=='Shift+F8')
    check('no_qml_warnings',not warnings)
    result=dict(complete=True,qt=qVersion(),checks=checks,selected=bridge.selected,warnings=warnings,
                windows_engine_tested=False)
    (args.out_dir/'result.json').write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n')
    print(json.dumps(result,ensure_ascii=False))
    win.close()
    engine.deleteLater()
    QTest.qWait(30)


if __name__=='__main__': main()
