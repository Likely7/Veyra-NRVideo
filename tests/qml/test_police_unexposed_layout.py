"""Measure real police detail layout before the native HUD receives its first frame."""
import argparse
import copy
import json
import os
from pathlib import Path

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
os.environ.setdefault("QT_QUICK_BACKEND", "software")
from PySide6.QtCore import QObject, QPointF, QRectF, QUrl
from PySide6.QtGui import QGuiApplication
from PySide6.QtQml import QQmlApplicationEngine, QJSValue
from PySide6.QtQuick import QQuickItem, QQuickWindow
from PySide6.QtTest import QTest

ROOT = Path(__file__).resolve().parents[2]


def val(item, key):
    value = item.property(key)
    return value.toVariant() if isinstance(value, QJSValue) else value


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out-dir", type=Path, required=True)
    args = parser.parse_args()
    args.out_dir.mkdir(parents=True, exist_ok=True)
    app = QGuiApplication([])
    engine = QQmlApplicationEngine()
    warnings, checks = [], []
    engine.warnings.connect(lambda rows: warnings.extend(str(row) for row in rows))
    engine.loadData(b"""import QtQuick
import "overlay" as Display
Window { width:1920; height:1080; visible:false
    Display.PoliceChannelOverlay { width:1920; height:1080; currentTimeSec:100 }
}""", QUrl.fromLocalFile(str(ROOT / "qml/Veyra/PoliceUnexposedTest.qml")))
    assert engine.rootObjects(), warnings
    window = engine.rootObjects()[0]
    police = window.findChild(QQuickItem, "policeOverlay")
    card = window.findChild(QQuickItem, "policeStatusCard")
    mobility = window.findChild(QQuickItem, "policeMobilityValue")
    heading = window.findChild(QQuickItem, "policeAppearanceHeading")

    def rect(item):
        return item.mapRectToItem(police, QRectF(0, 0, item.width(), item.height()))

    def check(name, passed):
        assert passed, name
        checks.append(name)

    sparse = dict(mobility=dict(mode="car", description="警用车辆", updatedAt=99),
                  appearance=dict(description="白人男性 · 健壮", updatedAt=99))
    police.setProperty("status", sparse)
    # No grabWindow(), exposure, ensurePolished(), or test-only forceLayout().
    # This is the player's real precondition while its native HUD is hidden.
    for _ in range(40):
        QTest.qWait(16)
    check("the unexposed HUD measures separate vehicle and appearance rows",
          rect(heading).top() >= rect(mobility).bottom() + 3)
    check("the first card measurement contains its detail sections", card.height() > 70)

    # Changing information while hidden must also update its natural positions.
    full = dict(sparse, visual=dict(state="regained", updatedAt=99),
                location=dict(place="海德岛", updatedAt=99))
    reference = None
    for corner in ("topLeft", "bottomRight"):
        for width, height, video in (
                (1280, 720, QRectF(0, 0, 1280, 720)),
                (1366, 768, QRectF(0, 0, 1366, 768)),
                (1920, 1080, QRectF(0, 0, 1920, 1080)),
                (2560, 1440, QRectF(0, 0, 2560, 1440)),
                (3840, 2160, QRectF(0, 0, 3840, 2160)),
                (1024, 768, QRectF(0, 0, 1024, 768)),
                (3440, 1440, QRectF(0, 0, 3440, 1440)),
                (1920, 1200, QRectF(0, 60, 1920, 1080)),
                (3440, 1440, QRectF(440, 0, 2560, 1440))):
            police.setProperty("position", corner)
            police.setWidth(width)
            police.setHeight(height)
            police.setProperty("videoRect", video)
            police.setProperty("status", copy.deepcopy(full))
            for _ in range(45):
                QTest.qWait(16)
            scale = min(video.width()/1920, video.height()/1080)
            location = window.findChild(QQuickItem, "policeLocationLabel")
            name = str((corner, width, height))
            check(name+" hidden vehicle and location rows stay separate",
                  rect(location).top() >= rect(mobility).bottom()+2*scale)
            check(name+" hidden appearance stays below the location",
                  rect(heading).top() >= rect(location).bottom()+3*scale)
            check(name+" preserves the single video scale", abs(val(police, "hudScale")-scale) < .00001)
            check(name+" preserves card width in video coordinates",
                  abs(rect(card).width()/scale-card.width()) < .0001)
            normalized = [(rect(item).top()-rect(card).top())/scale
                          for item in (mobility, location, heading)]
            if reference is None:
                reference = normalized
            check(name+" preserves every row's normalized position",
                  all(abs(a-b) < .02 for a, b in zip(normalized, reference)))
    check("the test never exposed or rendered the HUD", not window.isVisible())
    before = rect(heading).top()-rect(mobility).top()
    window.setVisible(True)
    QTest.qWait(160)
    check("first exposure does not rearrange the measured detail rows",
          abs(rect(heading).top()-rect(mobility).top()-before) < .02)
    check("no QML warnings", not warnings)
    (args.out_dir/"result.json").write_text(json.dumps(
        dict(checks=checks, warnings=warnings), ensure_ascii=False, indent=2), encoding="utf-8")
    engine.deleteLater()
    QTest.qWait(20)
    print(f"POLICE_UNEXPOSED_LAYOUT_PASS {len(checks)}")


if __name__ == "__main__":
    main()
