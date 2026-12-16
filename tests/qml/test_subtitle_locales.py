"""Render a deployed HUD with one live locale at a time, including mixed RTL."""
import argparse
import os
from pathlib import Path

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
os.environ.setdefault("QT_QUICK_BACKEND", "software")
from PySide6.QtCore import QObject, QUrl
from PySide6.QtGui import QGuiApplication
from PySide6.QtQml import QQmlApplicationEngine, QQmlExpression
from PySide6.QtQuick import QQuickWindow
from PySide6.QtTest import QTest

ROOT = Path(__file__).resolve().parents[2]
CASES = {
    "zh-Hans": ("我们正在收听罪恶都市电台。副歌刚刚开始。", "电台", "目视追捕", "路障已设置"),
    "ko": ("방송이 시작되었습니다. 이 긴 자막은 한국어 줄바꿈을 확인하기 위해 사용합니다.",
           "라디오", "용의자 추적 중", "도로 차단 완료"),
    "ja": ("こちらはバイスシティ放送局です。街の最新情報と長い原稿の改行を確認してください。",
           "ラジオ", "容疑者を追跡中", "道路封鎖完了"),
    "fa": ("این یک پیام رادیویی از Vice City 103.5 است و جملهٔ طولانی برای بررسی نمایش راست به چپ ادامه دارد.",
           "رادیو", "تعقیب با دید مستقیم", "جاده مسدود شد"),
    "ar": ("هنا محطة Vice City 103.5 وهذه جملة عربية طويلة للتأكد من ترتيب النص والأرقام على الشاشة.",
           "الراديو", "مطاردة مرئية", "Roadblock set"),
    "es-419": ("Radio Vice City emite un mensaje largo para poner a prueba el salto de línea automático.",
               "Radio", "Visual pursuit", "Roadblock set"),
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out-dir", type=Path, required=True)
    args = parser.parse_args()
    args.out_dir.mkdir(parents=True, exist_ok=True)
    app = QGuiApplication([])
    engine = QQmlApplicationEngine()
    warnings = []
    engine.warnings.connect(lambda report: warnings.extend(map(str, report)))
    engine.loadData(b'''import QtQuick
import "overlay" as Display
Window { width:960; height:540; visible:true; color:"#293645"
    Display.Hud { objectName:"testHud"; anchors.fill: parent }
}''', QUrl.fromLocalFile(str(ROOT / "qml/Veyra/SubtitleLocaleTest.qml")))
    window, = engine.rootObjects()
    assert isinstance(window, QQuickWindow)
    hud = window.findChild(QObject, "testHud")
    police = hud.findChild(QObject, "policeOverlay")
    caption = hud.findChild(QObject, "gameSubCaption")
    for locale, (text, prefix, pursuit, stage) in CASES.items():
        hud.setProperty("hudState", {"active": False, "reducedMotion": True})
        QTest.qWait(24)
        assert not hud.property("hasContent")
        hud.setProperty("hudState", dict(active=True, reducedMotion=True, displayMode=2, position="aboveOfficial",
            customLayout=dict(version=1, modules=dict(dialogue=dict(x=0.3,y=0.6,scale=1,width=.55))),
            timeSeconds=10, caption=dict(visible=True, locale=locale, source="radio",
                original="Vice City 103.5", translation=text+" "+text),
            policeStatus=dict(visual=dict(state="visual", source="officer", updatedAt=9),
                deployments=[dict(unit="路障", unitId="roadblock", stage="on_scene", updatedAt=9)])))
        QTest.qWait(80)
        assert police.property("locale") == locale
        assert caption.property("prefix").startswith(prefix), (locale, caption.property("prefix"))
        assert police.property("visualStateLabel") == pursuit
        expression = QQmlExpression(engine.contextForObject(police), police,
                                    'stageLabel({unit:"路障",unitId:"roadblock",stage:"on_scene"})')
        result, undefined = expression.evaluate()
        assert not undefined and result == stage, (locale, result, expression.error().toString())
        primary = caption.findChild(QObject, "gameSubPrimaryLine")
        original = caption.findChild(QObject, "gameSubOriginalLine")
        assert primary.property("visible") and original.property("visible")
        assert original.property("text") == "Vice City 103.5"
        assert 1 <= primary.property("lineCount") <= 2
        if locale in ("ko", "ja", "fa", "ar", "es-419"):
            assert primary.property("lineCount") == 2, locale
        if locale in ("fa", "ar"):
            assert "\u2068" in primary.property("text") and "Vice City 103.5" in primary.property("text")
        if locale in ("fa", "ar"):
            band = caption.findChild(QObject, "gameSubBand")
            last_baseline = primary.mapToItem(band, 0, primary.property("baselineOffset")).y()
            last_baseline += (primary.property("lineCount") - 1) * primary.property("lineHeight")
            original_baseline = original.mapToItem(band, 0, original.property("baselineOffset")).y()
            assert original_baseline - last_baseline >= 12, (locale, last_baseline, original_baseline)
            assert original.mapToItem(band, 0, original.height()).y() <= band.height()
        assert primary.property("contentWidth") <= primary.property("width")
        assert window.grabWindow().save(str(args.out_dir / f"{locale}.png"))
    # The player explicitly supplies a UI locale. A Persian pack must change
    # text layout while the host's Chinese status and badge labels stay Chinese.
    hud.setProperty("hudState", dict(active=True, uiLocale="zh-CN", reducedMotion=True, timeSeconds=10,
        caption=dict(visible=True, locale="fa", source="radio", original="Vice City", translation=CASES["fa"][0]),
        policeStatus=dict(visual=dict(state="visual", source="officer", updatedAt=9))))
    QTest.qWait(80)
    assert caption.property("rtl") and caption.property("prefix") == "电台："
    assert police.property("visualStateLabel") == "目视追捕"
    assert not warnings, warnings
    print(f"Rendered and checked {len(CASES)} locales, including RTL, wrapping, switching and police labels.")


if __name__ == "__main__":
    main()
