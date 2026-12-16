"""Switch the interface locale while the packaged HUD renders the same live facts."""
import argparse
import json
import os
from pathlib import Path
import sys
from tempfile import TemporaryDirectory

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
os.environ.setdefault("QT_QUICK_BACKEND", "software")

from PySide6.QtCore import QPointF, QRectF, QTranslator, QUrl
from PySide6.QtGui import QFont, QFontMetricsF, QGuiApplication, QTextLayout
from PySide6.QtQml import QQmlApplicationEngine, QJSValue
from PySide6.QtQuick import QQuickItem
from PySide6.QtTest import QTest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/gamesub"))
from package_hud import stage_hud


class CatalogTranslator(QTranslator):
    """Use the shipping catalog with the host's source/disambiguation lookup."""

    def __init__(self, entries, locale):
        super().__init__()
        self.entries = entries
        self.locale = locale

    def isEmpty(self):
        return False

    def translate(self, context, source, disambiguation=None, n=-1):
        row = self.entries.get((source, disambiguation or "")) or self.entries.get((source, ""))
        return row.get(self.locale) if row else None


def descendants(item):
    for child in item.childItems():
        yield child
        yield from descendants(child)


def properties(item, name):
    return [child.property("text") for child in descendants(item)
            if child.objectName() == name and child.isVisible()]


def bounds(item):
    return item.mapRectToScene(QRectF(0, 0, item.width(), item.height()))


def as_dict(item, prop):
    value = item.property(prop)
    return value.toVariant() if isinstance(value, QJSValue) else value


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out-dir", type=Path, required=True)
    out = parser.parse_args().out_dir
    out.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix="hud-i18n-", dir=out) as staged:
        exercise(out, Path(staged))


def exercise(out, staged):
    stage_hud(staged / "GameSub" / "ui")
    entries = {(row["zh"], row.get("ctx", "")): row for row in json.loads(
        (ROOT / "i18n/catalog.json").read_text(encoding="utf-8"))["entries"]}
    app = QGuiApplication([])
    warnings, scenes = [], []
    for corner in ("topLeft", "bottomRight"):
        engine = QQmlApplicationEngine()
        engine.warnings.connect(lambda ws: warnings.extend(w.toString() for w in ws))
        engine.loadData(b"""import QtQuick
import "GameSub/ui" as Display
Window {
    width: 1920; height: 1080; color: "#344552"; visible: true
    Display.Hud { objectName: "hud"; anchors.fill: parent }
}""", QUrl.fromLocalFile(str((staged / "Preview.qml").resolve())))
        assert engine.rootObjects(), warnings
        win = engine.rootObjects()[0]
        hud = win.findChild(QQuickItem, "hud")
        police = win.findChild(QQuickItem, "policeOverlay")
        common = {"visible": True}
        voices = [
            dict(common, source="police", audioId="test-dispatch", speakerRole="dispatcher",
                 translation="앞쪽을 확인하세요.", original="Watch the road ahead."),
            dict(common, source="police", audioId="test-military", speakerRole="military",
                 translation="快到路口了。", original="Approaching the junction."),
            dict(common, source="police", audioId="test-air-unit", speakerRole="air_unit",
                 translation="目标仍在视野内。", original="Target is still in sight."),
            dict(common, source="npc", audioId="test-npc",
                 translation="오늘 정말 덥네.", original="It’s really hot today."),
        ]
        status = {
            "visual": {"state": "regained", "updatedAt": 97},
            "action": {"state": "pursuit", "label": "重新目视", "updatedAt": 97},
            "mobility": {"mode": "car", "description": "轿车", "vehicleClass": "轿车",
                         "vehicleClassKey": "sedan", "vehicleClassEn": "Sedan",
                         "colorLabel": "蓝色", "colorLabelEn": "Blue", "colorKey": "blue", "updatedAt": 96},
            "location": {"place": "海洋海滩", "placeLabelEn": "Ocean Beach", "source": "cctv",
                         "kind": "known", "role": "police_destination", "updatedAt": 95},
            "threat": {"label": "可能持械", "certainty": "possible", "updatedAt": 96},
            "appearances": [{"subjectId": "lucia_caminos", "identityConfirmed": True,
                             "name": "露西娅·卡米诺斯", "description": "Light jacket", "updatedAt": 96},
                            {"subjectId": "suspect_b", "description": "Blue trousers", "updatedAt": 98}],
            "clothing": [{"subjectId": "suspect_b", "parts": {
                "top": {"type": "夹克", "typeKey": "jacket", "typeEn": "Jacket",
                        "colorLabel": "蓝色", "colorKey": "blue", "colorEn": "Blue",
                        "description": "蓝色 · 夹克", "updatedAt": 98}}}],
            "deployments": [{"unit": "空中单位", "stage": "en_route", "updatedAt": 96}],
        }
        assert hud.setProperty("hudState", dict(
            active=True, reducedMotion=True, timeSeconds=100, policePosition=corner,
            displayMode=0, policeStatus=status, caption=dict(common, channels=voices)))
        QTest.qWait(250)
        scenes.append((engine, win, police, corner, police.property("displayedStatusSignature")))

    for locale, (headline, age, badges, prefix, deployment) in {
        "zh-CN": ("重新目视", "3秒前", {"调度中心", "军方", "空中单位"}, "路人：", "空中单位在途"),
        "en": ("Visual regained", "3 s ago", {"Dispatch", "Military", "Air unit"}, "NPC: ", "Air unit en route"),
        "ko": ("용의자 재발견", "3초 전", {"상황실", "군", "공중 부대"}, "NPC: ", "공중 부대 이동 중"),
        "de": ("Wieder in Sicht", "Vor 3 Sek.", {"Leitstelle", "Militär", "Lufteinheit"},
               "NPC: ", "Lufteinheit unterwegs"),
        "zh-TW": ("重新目視", "3秒前", {"調度中心", "軍方", "空中單位"}, "路人：", "空中單位在途中"),
        "ja": ("目視回復", "3秒前", {"指令室", "軍", "航空部隊"}, "通行人：", "航空部隊が移動中"),
    }.items():
        translator = CatalogTranslator(entries, locale)
        if locale != "zh-CN":
            assert app.installTranslator(translator)
        for engine, _, _, _, _ in scenes:
            engine.setUiLanguage(locale)
            engine.retranslate()
        QTest.qWait(180)

        for _, win, police, corner, signature in scenes:
            case = (locale, corner)
            assert police.property("displayedStatusSignature") == signature, case
            assert properties(police, "policeVisualHeadline") == [headline], case
            assert properties(police, "policeVisualAge") == [age], case
            assert set(properties(police, "policeCaptionBadgeLabel")) == {x + ":" for x in badges}, case
            assert properties(police, "policeDeploymentLabel") == [deployment], case
            car, top, paint = {
                "zh-CN": ("轿车", "夹克", "蓝色"),
                "zh-TW": ("轎車", "夾克", "藍色"),
                "ko": ("세단", "재킷", "파란색"),
                "ja": ("セダン", "ジャケット", "青"),
            }.get(locale, ("Sedan", "Jacket", "Blue"))
            assert police.property("mobilityLabel") == car, case
            top_row, = as_dict(police, "clothingRows")
            assert (top_row["description"], top_row["colorLabel"], top_row["colorKey"]) == (top, paint, "blue"), case
            assert properties(police, "policeClothingDescription") == [top], case
            beach = "海洋海滩" if locale == "zh-CN" else "Ocean Beach"
            assert properties(police, "policeLocationValue") == [beach], case

            for name in ("policeVisualHeadline", "policeStatusBadgeLabel", "policeAppearanceSubject", "policeDeploymentLabel"):
                item = next(x for x in descendants(police) if x.objectName() == name and x.isVisible())
                assert not item.property("truncated"), (case, name, item.property("text"),
                                                       item.width(), item.implicitWidth())
            npc = properties(win.contentItem(), "gameSubPrimaryLine")
            assert len(npc) == 1 and prefix in npc[0] and "오늘 정말 덥네." in npc[0], (case, npc)
            plates = [x for x in descendants(police) if x.objectName() == "policeCaptionPlate" and x.property("active")]
            assert {as_dict(x, "presented")["text"] for x in plates} == {
                "앞쪽을 확인하세요.", "快到路口了。", "目标仍在视野内。"}, case
            play_area = QRectF(0, 0, 1920, 1080)
            card = win.findChild(QQuickItem, "policeStatusCard")
            badge = card.findChild(QQuickItem, "policeStatusBadge")
            headline_item = card.findChild(QQuickItem, "policeVisualHeadline")
            badge_bounds, headline_bounds = bounds(badge), bounds(headline_item)
            assert ((badge_bounds.right() <= headline_bounds.left()) if corner == "topLeft"
                    else (headline_bounds.right() <= badge_bounds.left())), case
            assert abs(badge_bounds.center().y() - headline_bounds.center().y()) < 1, case
            def ink_center(item):
                rectangle = QFontMetricsF(item.property("font")).tightBoundingRect(item.property("text"))
                y = item.property("baselineOffset") + rectangle.center().y()
                return item.mapToScene(QPointF(0, y)).y()

            for key in ("Mobility", "Location"):
                icon = card.findChild(QQuickItem, f"police{key}Glyph")
                label = card.findChild(QQuickItem, f"police{key}Label")
                value = card.findChild(QQuickItem, f"police{key}Value")
                centers = [bounds(icon).center().y(), ink_center(label), ink_center(value)]
                assert abs(centers[0] - centers[1]) <= .75, (case, key, centers)
                # The separately rounded ticker line may sit a fraction of
                # a device pixel to either side of the common centre.
                assert max(centers) - min(centers) <= 1, (case, key, centers)
            panel = win.findChild(QQuickItem, "policeStatusPanel")
            assert 260 <= bounds(card).width() <= 300 and play_area.contains(bounds(card)), case
            assert panel.property("radius") == 0 and abs(panel.property("color").alphaF() - .60) < .003, case
            headline_font = headline_item.property("font")
            card_families = {"zh-CN": "Source Han Sans SC VF", "zh-TW": "Source Han Sans TC VF",
                             "ja": "Source Han Sans VF", "ko": "SUIT", "en": "Noto Sans", "de": "Noto Sans"}
            assert headline_font.family() == card_families[locale], (case, headline_font.family())
            chinese_card = locale in ("zh-CN", "zh-TW")
            labels = (
                # Item, Chinese weight and size, other locales' weight and size.
                (headline_item, QFont.DemiBold, 20, QFont.Bold, 13),
                (badge.findChild(QQuickItem, "policeStatusBadgeLabel"), QFont.DemiBold, 15, QFont.DemiBold, 11),
                (card.findChild(QQuickItem, "policeVisualAge"), QFont.Medium, 15, QFont.Normal, 11),
                (card.findChild(QQuickItem, "policeLocationLabel"), QFont.Medium, 15, QFont.Normal, 11),
                (card.findChild(QQuickItem, "policeAppearanceHeading"), QFont.DemiBold, 17, QFont.Normal, 12),
                (card.findChild(QQuickItem, "policeMobilityValue"), QFont.Medium, 18, QFont.Medium, 12),
                (next(x for x in descendants(card)
                      if x.objectName() == "policeClothingDescription" and x.isVisible()), QFont.Medium, 18, QFont.Medium, 12),
            )
            for item, zh_weight, zh_size, other_weight, other_size in labels:
                font = item.property("font")
                weight = zh_weight if chinese_card else other_weight
                assert font.pixelSize() == (zh_size if chinese_card else other_size), (case, item.objectName(), font.pixelSize())
                assert font.weight() == weight, (case, item.objectName(), font.weight())
                scaled_item = item.findChild(QQuickItem, item.objectName() + "Line") or item
                shrink = font.pixelSize() * (1 - scaled_item.scale()) * 4/3
                assert abs(shrink - (1 if chinese_card else 0)) < .01, (case, item.objectName(), shrink)
                if font.family() not in ("SUIT", "Source Han Sans SC"):
                    assert font.variableAxisValue(QFont.Tag("wght")) == weight, (case, item.objectName())
            layout = QTextLayout(headline_item.property("text"), headline_font)
            layout.beginLayout()
            layout.createLine().setLineWidth(1000)
            layout.endLayout()
            actual_faces = {run.rawFont().familyName() for run in layout.glyphRuns()}
            assert actual_faces == {card_families[locale]}, (case, actual_faces)
            assert "spoqa" in police.property("uiFont").lower(), case
            assert all(0 < p.width() <= 620 and play_area.contains(bounds(p)) for p in plates), case
            assert min(p.width() for p in plates) < 300, case
            people = sorted((bounds(x) for x in descendants(police)
                             if x.objectName()=="policeAppearanceRow" and x.isVisible()), key=lambda r: r.left())
            assert len(people) == 2 and people[0].right() < people[1].left(), case
            assert abs(people[0].top() - people[1].top()) < 1, case
            assert all(bounds(card).contains(p) for p in people), case
            korean = next(p for p in plates if as_dict(p, "presented")["text"] == "앞쪽을 확인하세요.")
            chinese = next(p for p in plates if as_dict(p, "presented")["text"] == "快到路口了。")
            ticker = lambda p: p.findChild(QQuickItem, "policeCaptionPrimaryTicker")
            assert ticker(korean).property("font").family().lower().startswith("suit"), case
            chinese_ticker = ticker(chinese)
            assert chinese_ticker.property("font").family() == "Source Han Sans SC", case
            assert chinese_ticker.property("font").weight() == QFont.Medium, case
            if locale == "zh-CN":
                badge_font = chinese.findChild(QQuickItem, "policeCaptionBadgeLabel").property("font")
                assert badge_font.family() == chinese_ticker.property("font").family(), case
                assert badge_font.weight() == QFont.Medium, case
            assert chinese_ticker.property("color").name() == "#fafafa", case
            assert chinese_ticker.property("xStretch") == 1, case
            icons = [p.findChild(QQuickItem, "policeCaptionSpeakerIcon") for p in plates]
            assert {i.property("name") for i in icons} == {"speaker-dispatcher", "speaker-military", "speaker-air-unit"}, case
            assert all(i.property("assetReady") for i in icons), case
            stack = sorted(plates, key=lambda x: bounds(x).top())
            assert all(not bounds(a).intersects(bounds(b)) for a, b in zip(stack, stack[1:])), case
            assert [p.opacity() for p in stack] == [.5, .5, 1], case
            assert win.grabWindow().save(str(out / f"{locale}-{corner}.png")), case
        if locale != "zh-CN":
            app.removeTranslator(translator)

    assert not warnings, warnings
    for _, win, _, _, _ in scenes:
        win.close()
    print("HUD i18n: 6 interface languages, both corners, region-specific card fonts and medium Chinese radio type")


if __name__ == "__main__":
    main()
