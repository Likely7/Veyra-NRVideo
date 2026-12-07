"""Check the entire police detail card's idle deadline through production Hud."""
import argparse
import copy
import json
import os
from pathlib import Path

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
os.environ.setdefault("QT_QUICK_BACKEND", "software")
from PySide6.QtCore import QObject, QUrl
from PySide6.QtGui import QGuiApplication
from PySide6.QtQml import QQmlApplicationEngine, QJSValue
from PySide6.QtQuick import QQuickItem
from PySide6.QtTest import QTest

ROOT = Path(__file__).resolve().parents[2]


def val(item, key):
    result = item.property(key)
    return result.toVariant() if isinstance(result, QJSValue) else result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out-dir", type=Path, required=True)
    args = parser.parse_args()
    args.out_dir.mkdir(parents=True, exist_ok=True)
    app = QGuiApplication([])
    engine = QQmlApplicationEngine()
    warnings, checks = [], []
    engine.warnings.connect(lambda rows: warnings.extend(str(row) for row in rows))
    engine.loadData(b'''import QtQuick
import "overlay" as Display
Window { width:1920; height:1080; visible:true
Display.Hud { objectName:"hud"; width:1920; height:1080 }
}''', QUrl.fromLocalFile(str(ROOT/"qml/Veyra/PoliceIdleTest.qml")))
    assert engine.rootObjects(), warnings
    window = engine.rootObjects()[0]
    host = window.findChild(QObject, "hud")
    police = window.findChild(QQuickItem, "policeOverlay")
    panel = window.findChild(QQuickItem, "policeStatusPanel")
    radio = dict(visible=True, source="mixed", channels=[dict(visible=True, source="police",
        presentationId=str(i), audioId=str(i), speakerRole="officer", translation="收到，继续跟进。"+str(i))
        for i in range(3)])

    def check(name, condition):
        if not condition:
            print(name, "panel",panel.isVisible(),panel.width(),panel.height(),"hasAnyStatus",val(police,"hasAnyStatus"),"status",val(police,"status"),"displayedStatus",val(police,"displayedStatus"), flush=True)
        assert condition, name
        checks.append(name)

    for corner in ("topLeft", "bottomRight"):
        prefix = corner+": "
        report = dict(visual=dict(state="lost", updatedAt=100),
            mobility=dict(mode="car", model="警车", description="警车", updatedAt=80,
                          modelUpdatedAt=100, colorKeyUpdatedAt=80),
            clothing=[dict(subjectId="suspect_a", parts=dict(top=dict(description="夹克", updatedAt=95)))])
        state = dict(active=True, policeDisplayMode=1, policePosition=corner,
                     reducedMotion=False, caption=radio)

        def apply(now, wait=70, **options):
            state.update(options)
            state.update(timeSeconds=now, policeStatus=copy.deepcopy(report))
            host.setProperty("hudState", copy.deepcopy(state))
            QTest.qWait(wait)

        apply(100, wait=900)
        check(prefix+"detail card starts fully open", panel.isVisible() and panel.width() >= 260)
        apply(129.99)
        check(prefix+"still visible before 30 seconds", val(police,"hasAnyStatus") and panel.width() >= 260)
        report["lastReport"] = dict(confirmed=True, updatedAt=129.99, normalized_effects=[])
        apply(130, wait=35)
        check(prefix+"caption-only report does not renew the deadline", not val(police,"hasAnyStatus"))
        check(prefix+"30-second deadline starts the existing exit animation", panel.isVisible() and panel.width() > 0)
        QTest.qWait(340)
        check(prefix+"detail card is gone after its exit", not panel.isVisible())
        check(prefix+"backend facts are retained", val(police,"status")["visual"]["updatedAt"] == 100)
        check(prefix+"all three radios remain independent", len([p for p in window.findChildren(QQuickItem,
            "policeCaptionPlate") if val(p,"active")]) == 3)

        report["visual"]["updatedAt"] = 135
        apply(135, wait=900)
        check(prefix+"new valid intelligence reopens the card", panel.isVisible() and panel.width() >= 260)
        report["mobility"]["modelUpdatedAt"] = 164
        apply(164)
        check(prefix+"component update renews the card despite an older combined vehicle clock", val(police,"hasAnyStatus"))
        check(prefix+"whole-card timeout does not expire individual clothing rows", bool(val(police,"appearanceColumns")))
        report["lastReport"]["updatedAt"] = 193.99
        apply(193.99)
        check(prefix+"renewed deadline allows the full next 30 seconds", val(police,"hasAnyStatus"))
        apply(194, wait=380)
        check(prefix+"renewed card expires exactly at its deadline", not panel.isVisible())

        report["clothing"][0]["parts"]["top"]["updatedAt"] = 200
        apply(200, wait=900)
        check(prefix+"clothing updates independently renew the entire card", panel.isVisible())
        report["threat"] = dict(label="确认持械", updatedAt=240)
        apply(230, wait=380, caption=None)
        check(prefix+"future-dated facts cannot extend the idle period", not val(police,"hasAnyStatus"))
        check(prefix+"last card exits fully before releasing its host", not val(host,"hasContent"))

    check("no QML warnings", not warnings)
    (args.out_dir/"result.json").write_text(json.dumps(dict(checks=checks, warnings=warnings),
                                                     ensure_ascii=False, indent=2))
    print("POLICE_IDLE_PASS", len(checks))


if __name__ == "__main__":
    main()
