#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Render the offline editor samples using the packaged production Hud.qml.

Run: uv run --with PySide6-Essentials --with Pillow python3 scripts/gamesub/render_hud_editor_previews.py
"""
import argparse
import json
import os
from pathlib import Path

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
os.environ.setdefault("QT_QUICK_BACKEND", "software")
os.environ.setdefault("QT_SCALE_FACTOR", "2")
from PySide6.QtCore import QEventLoop, QTimer, QUrl
from PIL import Image
from PySide6.QtGui import QGuiApplication, QImage
from PySide6.QtQml import QQmlApplicationEngine, QJSValue
from PySide6.QtQuick import QQuickItem
from PySide6.QtTest import QTest

QML = Path(__file__).resolve().parents[2] / "qml/Veyra/overlay"
WIDTH, HEIGHT = 1920, 1080
X, Y = 96, 54  # relative to the 1080p source, clear of the canvas edges


def line(key, source, zh, en, **extra):
    return dict(visible=True, audioId=key, source=source, translation=zh, original=en, **extra)


def samples():
    dialogue = line("dialogue", "radio",
                    "这周末沿海公路的车流可能比平时更多，想去海边的听众可以早点出发，路上记得给其他车辆留出空间。",
                    "Traffic on the coast road will be heavier this weekend. Leave early and give other drivers room.")
    npc = line("npc", "npc",
               "我说的就是前面那个路口旁的便利店。你顺着街往前走，在红绿灯那里左转，走过停车场就能看见。",
               "I mean the store by the next junction. Turn left at the lights and walk past the parking lot.")
    verses = [
        ("Streetlights coming on", "路灯逐盏亮起"),
        ("We keep moving along the coast", "我们沿着海岸一直向前，直到远处的灯光映过海面"),
        ("Somebody waits at the next turn", "下一个路口还有人在等"),
    ]
    music = dict(visible=True, audioId="lyrics", title="Along the Coast", artist="示例歌曲",
                 currentIndex=1, positionSeconds=5,
                 cues=[dict(index=i, original=en, translation=zh, startSeconds=i*4, endSeconds=(i+1)*4)
                       for i, (en, zh) in enumerate(verses)])
    status = dict(visual=dict(state="lost", updatedAt=99),
                  search=dict(state="active", updatedAt=99),
                  action=dict(state="visual_lost", label="失去目视 · 搜寻中", updatedAt=99),
                  wantedStyle=dict(state="visual_lost", updatedAt=99),
                  mobility=dict(mode="car", description="青绿色四门轿车", colorKey="green", updatedAt=98),
                  location=dict(place="滨海大道北段，沿海公路入口附近", updatedAt=98),
                  threat=dict(label="确认持械", certainty="confirmed", updatedAt=98),
                  suspects=dict(state="multiple", label="多名嫌犯", updatedAt=98),
                  appearances=[dict(subjectId="suspect_a", description="年轻男性", updatedAt=98),
                               dict(subjectId="suspect_b", description="30多岁女性", updatedAt=98)],
                  deployments=[dict(unit="空中单位", stage="on_scene", updatedAt=98),
                               dict(unit="战术单位", stage="en_route", updatedAt=98),
                               dict(unit="路障", stage="deploying", updatedAt=100)],
                  clothing=[dict(subjectId="suspect_a", parts={
                      part: dict(type=value, description=value, colorKey=color, updatedAt=98)
                      for part, value, color in [("headgear", "棒球帽", "black"), ("top", "夹克", "blue"),
                                                 ("bottom", "工装裤", "black"), ("shoes", "运动鞋", "white")]
                  }), dict(subjectId="suspect_b", parts=dict(
                      top=dict(type="衬衫", description="黄色衬衫", colorKey="yellow", updatedAt=98)))])
    calls = [
        line("radio-1", "police", "各单位注意，最后一次报告在滨海大道北段。",
             "All units, last report was on Coast Drive.",
             speakerRole="dispatcher", updatedAt=99.9),
        line("radio-2", "police", "基地各单位注意，暂停通行。",
             "All base units, hold traffic.",
             speakerRole="military", updatedAt=99.7),
        line("radio-3", "police", "已从北侧接近，正在监视前方车辆。",
             "Approaching from the north. We have the vehicle in sight.",
             speakerRole="air_unit", updatedAt=99.6),
    ]
    return {
        "dialogue": dict(caption=dialogue),
        "npc": dict(caption=npc),
        "lyrics": dict(music=music),
        "policeStatus": dict(policeStatus=status),
        "policeRadio": dict(caption=dict(visible=True, channels=calls)),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output-dir", type=Path, default=QML / "hud-preview")
    args = parser.parse_args()
    args.output_dir.mkdir(parents=True, exist_ok=True)
    app = QGuiApplication([])
    engine = QQmlApplicationEngine()
    warnings = []
    engine.warnings.connect(lambda messages: warnings.extend(m.toString() for m in messages))
    engine.loadData(b"""import QtQuick
import "." as Display
Window {
    width: 1920; height: 1080; visible: true; color: "transparent"
    Display.Hud { objectName: "sampleHud"; anchors.fill: parent }
}""", QUrl.fromLocalFile(str(QML / "HudEditorPreviewRender.qml")))
    if not engine.rootObjects():
        raise RuntimeError(warnings)
    win = engine.rootObjects()[0]
    hud = win.findChild(QQuickItem, "sampleHud")
    layer = hud.findChild(QQuickItem, "videoOverlayLayer")
    sizes = layer.property("hudFootprints")
    if isinstance(sizes, QJSValue):
        sizes = sizes.toVariant()
    manifest = {}
    for key, sample in samples().items():
        variants = manifest[key] = {}
        if key == "lyrics":
            cases = [("left", 100, X, Y), ("right", 100, 1344, Y), ("bottom", 100, 480, 720)]
        elif key == "policeRadio":
            right = WIDTH - sizes[key][0] - 32
            cases = [("left", 100, X, Y), ("right", 100, right, Y), ("rightBottom", 100, right, 532)]
        elif key == "policeStatus":
            cases = [("left", 100, X, Y), ("rightBottom", 100, 1344, 400)]
        else:
            widths = range(50, 151, 5) if key in ("dialogue", "npc") else (100,)
            cases = [(pct, pct, X, Y) for pct in widths]
        for variant, pct, x, y in cases:
            placement = dict(x=x/WIDTH, y=y/HEIGHT, scale=1, width=pct/100)
            config = dict(version=1, modules={key: placement})
            hud.setProperty("hudState", dict(active=True, displayMode=2, reducedMotion=True, timeSeconds=100,
                                             pixelRatio=win.devicePixelRatio(), customLayout=config, **sample))
            QTest.qWait(300 if not variants else 55)
            if not hud.property("hasContent"):
                raise RuntimeError(f"Production HUD has no content for {key} at {pct}%: {warnings}")
            # The native offscreen window can flatten alpha; grab the HUD item itself.
            result = hud.grabToImage()
            if result is None:
                raise RuntimeError(f"Could not capture {key} ({variant})")
            if result.image().isNull():
                loop = QEventLoop()
                result.ready.connect(loop.quit)
                QTimer.singleShot(3000, loop.quit)
                loop.exec()
            image = result.image()
            def transparent(frame):
                return not frame.isNull() and frame.hasAlphaChannel() and frame.pixelColor(0, 0).alpha() == 0

            # Some software renderers return an opaque item grab when the HUD
            # contains a Canvas, while the transparent window keeps its alpha.
            if not transparent(image):
                image = win.grabWindow()
            if not transparent(image):
                raise RuntimeError(f"Qt preview did not render on a transparent canvas: {key} ({variant})")
            dpr = image.width()/WIDTH
            w, h = layer.property("bottomLyricsFootprint").toVariant() if variant == "bottom" else sizes[key]
            sprite = image.copy(*(round(n*dpr) for n in (x, y, w*pct/100, h)))
            sprite = sprite.convertToFormat(QImage.Format.Format_RGBA8888)
            rgba = Image.frombytes("RGBA", (sprite.width(), sprite.height()), bytes(sprite.constBits()))
            ink = rgba.getchannel("A").getbbox()
            if not ink:
                raise RuntimeError(f"Empty preview for {key} at {pct}%")
            x0,y0,x1,y1 = ink
            name = f"{key}.png" if variant in (100, "left") else f"{key}-{variant}.png"
            rgba.crop(ink).save(args.output_dir / name)
            variants[variant] = dict(src=name, x=x0/dpr, y=y0/dpr, w=(x1-x0)/dpr, h=(y1-y0)/dpr)
        print(f"{key}: {len(variants)} production QML preview{'s' if len(variants) != 1 else ''}")
    if warnings:
        raise RuntimeError(warnings)
    (args.output_dir / "bounds.js").write_text(
        "window.HUD_PREVIEW = " + json.dumps(manifest, separators=(",", ":")) + ";\n",
        encoding="utf-8")


if __name__ == "__main__":
    main()
