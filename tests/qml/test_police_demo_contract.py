"""Replay the approved dual-corner demo states in the production police HUD."""
import argparse
import json
import os
import time
from pathlib import Path

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
os.environ.setdefault("QT_QUICK_BACKEND", "software")
from PySide6.QtCore import QObject, QUrl
from PySide6.QtGui import QGuiApplication
from PySide6.QtQml import QQmlApplicationEngine, QJSValue
from PySide6.QtQuick import QQuickItem, QQuickWindow
from PySide6.QtTest import QTest


def value(obj, key):
    result = obj.property(key)
    return result.toVariant() if isinstance(result, QJSValue) else result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qml-root", type=Path, default=Path(__file__).resolve().parents[2]/"qml/Veyra")
    parser.add_argument("--out-dir", required=True, type=Path)
    parser.add_argument("--measure-only", action="store_true")
    args = parser.parse_args()
    args.out_dir.mkdir(parents=True, exist_ok=True)
    app = QGuiApplication([])
    engine = QQmlApplicationEngine()
    warnings, checks, failures = [], [], []
    engine.warnings.connect(lambda rows: warnings.extend(str(row) for row in rows))
    engine.loadData(b'''import QtQuick
import "overlay" as Display
Window { width:1920; height:1080; visible:true; color:"transparent"
    Display.PoliceChannelOverlay { anchors.fill:parent; currentTimeSec:100; reducedMotion:true }
}''', QUrl.fromLocalFile(str(args.qml_root/"PoliceDemoContract.qml")))
    assert engine.rootObjects(), warnings
    win = engine.rootObjects()[0]
    hud = win.findChild(QObject, "policeOverlay")
    card = win.findChild(QQuickItem, "policeStatusCard")
    panel = win.findChild(QQuickItem, "policeStatusPanel")

    def check(name, result):
        (checks if result else failures).append(name)

    def apply(state):
        hud.setProperty("status", state)
        QTest.qWait(35)

    visual_labels = dict(visual="报告目视", regained="恢复目视", lost="失去目视", reported="接到报案", suspected="疑似发现")
    palette = dict(reported=("#ffffff", True), responding=("#999999", False),
                   pursuit=("#ffffff", False), visual_lost=("#999999", False),
                   heat_known=("#ed2939", False), heat_unknown=("#ed2939", True),
                   inactive=("#3b3b3b", False))
    support = dict(requested="空中单位在途", ordered="空中单位在途", authorized="空中单位在途",
                   dispatched="空中单位在途", expected="空中单位在途", en_route="空中单位在途",
                   arriving="空中单位在途", on_scene="空中单位已到场", withdrawing="空中单位撤离中",
                   returning="空中单位撤离中", withdrawn="空中单位已撤离", refueling="空中单位不可用",
                   unavailable="空中单位不可用", reported="")
    for corner in ("topLeft", "bottomRight"):
        hud.setProperty("position", corner)
        for state, label in visual_labels.items():
            apply(dict(visual=dict(state=state, updatedAt=99)))
            check(corner+" "+state+" label", value(hud,"headerLabel")==label)
            divider = win.findChild(QQuickItem,"policeStatusDivider")
            check(corner+" "+state+" single-row has no divider", not divider.isVisible())
        apply(dict(visual=dict(state="lost",updatedAt=99),search=dict(state="active",updatedAt=99)))
        check(corner+" lost and search share approved headline", value(hud,"headerLabel")=="失去目视 · 继续搜索")
        for state, label in dict(ordered="已下达搜索指令", standdown="已下达撤回指令").items():
            apply(dict(search=dict(state=state,updatedAt=99)))
            check(corner+" search "+state+" remains visible", value(hud,"hasAnyStatus") and value(hud,"searchLabel")==label)
        for state,(tone,dashed) in palette.items():
            apply(dict(wantedStyle=dict(state=state,updatedAt=99)))
            check(corner+" wanted "+state, value(hud,"wantedDisplayState")==state
                  and value(hud,"wantedTone").name()==tone and value(hud,"wantedOutline")==dashed)
        for stage, label in support.items():
            check(corner+" support "+stage, hud.stageLabel(dict(unit="空中单位",stage=stage))==label)
        for stage,label in dict(ordered="路障待部署",deploying="路障已设置",on_scene="路障已设置").items():
            check(corner+" roadblock "+stage,hud.stageLabel(dict(unit="路障",stage=stage))==label)
        # Fresh search activity keeps the card active while individual old
        # facts retain their original age and dimming.
        old = dict(visual=dict(state="lost",updatedAt=10),search=dict(state="active",updatedAt=99),
                   mobility=dict(mode="car",description="红色跑车",updatedAt=10))
        apply(old)
        check(corner+" old information dims without deleting the state",value(hud,"hasAnyStatus") and value(hud,"visualStale"))

    # Measure the real Qt frame path, rather than sampling with a test timer.
    hud.setProperty("position","topLeft")
    apply(dict(visual=dict(state="regained",updatedAt=99)))
    hud.setProperty("reducedMotion",False)
    QTest.qWait(50)
    samples=[]
    start=time.monotonic()
    def frame():
        samples.append(dict(ms=(time.monotonic()-start)*1000,width=card.width(),height=card.height(),panel=panel.width()))
    win.frameSwapped.connect(frame)
    full=dict(visual=dict(state="regained",updatedAt=99),
              mobility=dict(mode="car",description="红色跑车",updatedAt=99),
              location=dict(place="滨海大道北段，鲍威尔建材仓库以北",updatedAt=99),
              clothing=[dict(subjectId="suspect_a",parts={k:dict(type=v,description=v,updatedAt=99) for k,v in
                        dict(headgear="棒球帽",top="短袖上衣",bottom="长裤").items()})],
              deployments=[dict(unit="空中单位",stage="en_route",updatedAt=99),dict(unit="战术单位",stage="on_scene",updatedAt=99)])
    hud.setProperty("status",full)
    for _ in range(180):
        QTest.qWait(5)
    win.frameSwapped.disconnect(frame)
    moving=[row for row in samples if row["ms"]<400]
    fractional=[row for row in moving if abs(row["height"]-round(row["height"]))>.001]
    if not args.measure_only:
        check("animated geometry preserves subpixel intermediate positions",len(fractional)>=5)
    intervals=[b["ms"]-a["ms"] for a,b in zip(moving,moving[1:])]
    measurement=dict(frames=len(moving),fractional_height_frames=len(fractional),
                     median_frame_ms=sorted(intervals)[len(intervals)//2] if intervals else None)
    check("no QML warnings",not warnings)
    result=dict(checks=checks,failures=failures,warnings=warnings,motion=measurement,samples=samples)
    (args.out_dir/"result.json").write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding="utf-8")
    print(json.dumps(dict(checks=len(checks),failures=failures,motion=measurement),ensure_ascii=False))
    engine.deleteLater()
    QTest.qWait(20)
    assert not failures, failures


if __name__=="__main__":
    main()
