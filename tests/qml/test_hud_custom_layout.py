"""Project one saved real HUD layout across resize, fullscreen and high DPI."""
import argparse
import json
import math
import os
from pathlib import Path

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
os.environ.setdefault("QT_QUICK_BACKEND", "software")
from PySide6.QtCore import QRectF, Qt, QUrl
from PySide6.QtGui import QGuiApplication
from PySide6.QtQml import QQmlApplicationEngine
from PySide6.QtQuick import QQuickItem
from PySide6.QtTest import QTest

ROOT = Path(__file__).resolve().parents[2]
DEFAULT = {
    "version": 1,
    "modules": {
        "dialogue": {"x": .25, "y": .68, "scale": .5},
        "npc": {"x": .30, "y": .15, "scale": 1.5},
        "lyrics": {"x": .71, "y": .06, "scale": 1.2},
        "policeStatus": {"x": .05, "y": 0, "scale": 2},
        "policeRadio": {"x": .05, "y": 0, "scale": 2},
    }
}
SAMPLES = (
    (1920, 1080, (0, 0, 1920, 1080)),
    (960, 540, (0, 0, 960, 540)),
    (480, 270, (0, 0, 480, 270)),
    (1920, 1200, (0, 60, 1920, 1080)),
    (2520, 1080, (300, 0, 1920, 1080)),
    (2520, 1080, (0, 0, 2520, 1080)),
    (1920, 1080, (0, 0, 1920, 1080)),
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--config", type=Path)
    parser.add_argument("--hud-dir", type=Path, default=ROOT / "qml/Veyra/overlay")
    args = parser.parse_args()
    config = json.loads(args.config.read_text()) if args.config else DEFAULT
    app = QGuiApplication([])
    engine = QQmlApplicationEngine()
    warnings = []
    engine.warnings.connect(lambda messages: warnings.extend(m.toString() for m in messages))
    engine.loadData(b"""import QtQuick
import "." as Display
Window { width: 960; height: 540; visible: true; color: "transparent"
    Display.Hud { objectName: "testHud"; anchors.fill: parent }
}""", QUrl.fromLocalFile(str(args.hud_dir / "HudCustomLayoutTest.qml")))
    assert engine.rootObjects(), warnings
    win = engine.rootObjects()[0]
    hud = win.findChild(QQuickItem, "testHud")
    band = win.findChild(QQuickItem, "gameSubBand")
    lyrics = win.findChild(QQuickItem, "lyricsViewport")
    metadata = win.findChild(QQuickItem, "songMetadata")
    lyrics_overlay = win.findChild(QQuickItem, "radioLyricsOverlay")
    display = win.findChild(QQuickItem, "videoOverlayLayer")
    police_status = win.findChild(QQuickItem, "policeStatusPlacement")
    police_card = win.findChild(QQuickItem, "policeStatusCard")
    radio_leaves = win.findChildren(QQuickItem, "policeCaptionPlate")

    music = dict(visible=True, audioId="track", title="示例歌曲", artist="示例歌手", currentIndex=1,
                 cues=[dict(index=i, original="The verse continues", translation="夜色沿着海岸铺开",
                            startSeconds=i, endSeconds=i+1) for i in range(3)])
    radio_channels = [dict(visible=True, source="police", audioId=f"radio-{i}", updatedAt=99+i/10,
                           speakerRole="dispatcher" if i == 0 else "officer",
                           original=f"Dispatch {i}, continue monitoring.", translation=f"通报 {i}，继续留意。")
                      for i in range(3)]
    speech = dict(visible=True, source="radio", audioId="talk", original="Long bilingual example "*10,
                  translation="电台对白的第一行，和很长的第二行。"*8)
    npc = dict(speech, source="npc", audioId="npc")
    pxratio = win.devicePixelRatio()
    state = dict(active=True, displayMode=2, reducedMotion=True, timeSeconds=100, pixelRatio=pxratio,
                 policeEnabled=True, policePosition="bottomRight",
                 policeStatus=dict(visual=dict(state="regained", updatedAt=99)),
                 customLayout=config, music=music, position="top", musicPosition="top")

    def set_state(video, cue, track):
        state.update(layout=dict(videoRect=video, captionRect=QRectF(), fontPx=0),
                     caption=dict(cue, channels=[cue, *radio_channels]), music=track)
        hud.setProperty("hudState", state)
        QTest.qWait(110)

    def rect(item):
        return item.mapRectToScene(QRectF(0, 0, item.width(), item.height()))

    def eq(actual, expected, label):
        assert math.isclose(actual, expected, abs_tol=.05), (label, actual, expected)

    def bounds(item, key, video, origin_x=0, origin_y=0, design_width=None, design_height=None):
        placement = config["modules"][key]
        factor = min(video.width()/1920, video.height()/1080) * placement["scale"]
        r = rect(item)
        assert item.isVisible(), key
        eq(r.x(), video.x() + placement["x"]*video.width() + origin_x*factor, (key, "x"))
        eq(r.y(), video.y() + placement["y"]*video.height() + origin_y*factor, (key, "y"))
        if design_width:
            eq(r.width(), design_width*placement.get("width", 1)*factor, (key, "width"))
        if design_height:
            eq(r.height(), design_height*factor, (key, "height"))
        assert video.adjusted(-.05, -.05, .05, .05).contains(r), (key, r, video)
        return factor

    for w, h, r in SAMPLES:
        win.resize(w, h)
        video = QRectF(*r)
        set_state(video, speech, music)
        bounds(band, "dialogue", video, design_width=840, design_height=128)
        bounds(lyrics, "lyrics", video, origin_x=18, origin_y=96, design_width=360, design_height=306)
        bounds(metadata, "lyrics", video, origin_x=18, origin_y=12, design_width=360)
        factor = bounds(police_card, "policeStatus", video)
        eq(rect(police_card).width(), police_card.width()*factor, "police card scale")
        assert police_status.isVisible()
        plates = sorted((p for p in radio_leaves if p.isVisible()), key=lambda p: rect(p).y())
        assert len(plates) == 3
        plate_scale = bounds(plates[0], "policeRadio", video)
        eq(rect(plates[0]).width(), plates[0].width()*plate_scale, "police radio scale")
        if not args.config:
            assert rect(police_card).intersects(rect(plates[0])), "player overlap must be allowed"
        set_state(video, npc, None)
        bounds(band, "npc", video, design_width=840, design_height=128)
    primary = win.findChild(QQuickItem, "gameSubPrimaryLine")
    win.resize(1920, 1080)
    state["layout"] = dict(videoRect=QRectF(0, 0, 1920, 1080), captionRect=QRectF(), fontPx=0)
    message = "各位听众，沿海公路现在交通缓慢。请提前选择路线，开车时注意给前车留出安全距离。"
    for key, cue in (("dialogue", speech), ("npc", npc)):
        state["music"] = None
        state["caption"] = dict(cue, translation=message)
        for width, expected_lines in ((.50, 2), (1.50, 1)):
            state["customLayout"] = {"version": 1, "modules": {key: dict(x=.10, y=.40, scale=1, width=width)}}
            hud.setProperty("hudState", state)
            QTest.qWait(110)
            eq(rect(band).width(), 840*width, (key, "custom width"))
            eq(rect(band).x(), 192, (key, "width keeps left anchor"))
            eq(primary.property("font").pixelSize(), 27, (key, "width preserves glyph size"))
            assert primary.property("lineCount") == expected_lines, (key, width, primary.property("lineCount"))
        state["customLayout"] = {"version": 1, "modules": {key: dict(x=.9, y=.4, scale=2, width=1.50)}}
        hud.setProperty("hudState", state)
        QTest.qWait(110)
        eq(rect(band).right(), 1920, (key, "wide plus large scale fits in video"))
        eq(rect(band).width(), 840*1.10*2, (key, "scale limits width to the last full increment"))
        eq(primary.property("font").pixelSize(), 54, (key, "overall scale changes glyph size"))
    def visual_child(item, name):
        if item.objectName() == name and item.isVisible():
            return item
        for child in item.childItems():
            matched = visual_child(child, name)
            if matched is not None:
                return matched
        return None

    def align(item):
        return engine.newQObject(item).property("horizontalAlignment").toInt()

    def music_with_dialogue(x, y, caption, song, speech_y=.68):
        state["customLayout"] = {"version": 1, "modules": {
            "lyrics": dict(x=x, y=y, scale=1),
            "dialogue": dict(x=.26, y=speech_y, scale=1)}}
        state.update(caption=caption, music=song)
        hud.setProperty("hudState", state)
        QTest.qWait(110)

    for x, side, alignment in ((.14, "left", Qt.AlignLeft), (.70, "right", Qt.AlignRight)):
        music_with_dialogue(x, .23, speech, music, .35)
        assert lyrics_overlay.property("position") == side
        assert metadata.isVisible() and lyrics_overlay.isVisible()
        assert not display.property("radioSharesLyricsPosition")
        for name in ("songTitle", "songArtist", "currentVerticalLyric", "lyricOriginal1"):
            item = visual_child(lyrics_overlay, name)
            assert item is not None, (side, name)
            assert align(item) == alignment.value, (side, name)
    music_with_dialogue(.26, .70, None, music)
    assert lyrics_overlay.property("position") == "bottom" and lyrics_overlay.isVisible()
    assert not metadata.isVisible()
    assert align(visual_child(lyrics_overlay, "currentHorizontalLyric")) == Qt.AlignHCenter.value
    eq(rect(lyrics).width(), 840, "custom bottom lyrics viewport")
    for cue in (speech, dict(speech, source="podcast")):
        music_with_dialogue(.26, .70, cue, music, .24)
        assert lyrics_overlay.isVisible() and not display.property("radioSharesLyricsPosition")
        music_with_dialogue(.26, .70, cue, music)
        assert band.isVisible() and display.property("radioSharesLyricsPosition")
        assert not lyrics_overlay.isVisible()
        advanced_song = dict(music, currentIndex=2)
        music_with_dialogue(.26, .70, cue, advanced_song)
        assert lyrics_overlay.property("loadedScrollIndex") == 2 and not lyrics_overlay.isVisible()
        music_with_dialogue(.26, .70, None, advanced_song)
        assert lyrics_overlay.isVisible() and not display.property("radioSharesLyricsPosition")
        assert lyrics_overlay.property("currentCueIndex") == 2
        assert visual_child(lyrics_overlay, "currentHorizontalLyric").property("text") == advanced_song["cues"][2]["translation"]

    music_with_dialogue(.70, .23, speech, music, .35)
    custom_font = lyrics_overlay.property("mainFontPx")
    for size in (0, 2):
        state.update(musicSize=size, musicPosition="left")
        hud.setProperty("hudState", state)
        QTest.qWait(110)
        eq(lyrics_overlay.property("mainFontPx"), custom_font, "custom layout ignores the stored lyrics font preset")
        assert lyrics_overlay.property("position") == "right"
    state["customLayout"] = None
    hud.setProperty("hudState", state)
    QTest.qWait(110)
    assert lyrics_overlay.property("position") == "left" and lyrics_overlay.property("mainFontPx") > custom_font

    state["caption"] = npc
    state["music"] = None
    state["customLayout"] = {"version": 2, "modules": config["modules"]}
    state["layout"] = dict(videoRect=QRectF(0, 0, 1920, 1080), captionRect=QRectF(192, 88, 1536, 220), fontPx=27)
    hud.setProperty("hudState", state)
    QTest.qWait(110)
    eq(rect(band).y(), 88, "invalid config preserves preset")
    state.update(displayMode=2, radioDisplayMode=0, npcDisplayMode=1, musicDisplayMode=0,
                 policeLanguageMode=1, caption=dict(npc, channels=[npc, *radio_channels]), music=None)
    hud.setProperty("hudState", state)
    QTest.qWait(110)
    caption_layer = band.parentItem()
    assert caption_layer.property("displayMode") == 1 and caption_layer.property("primary") == npc["original"]
    assert lyrics_overlay.property("displayMode") == 0
    assert display.property("policeLanguageMode") == 1
    state["caption"] = dict(speech, channels=[speech, *radio_channels])
    state["music"] = music
    hud.setProperty("hudState", state)
    QTest.qWait(110)
    assert caption_layer.property("displayMode") == 0 and caption_layer.property("primary") == speech["translation"]
    assert not hud.isEnabled()
    assert not warnings, warnings
    print(f"HUD projected 5 modules across {len(SAMPLES)} viewport states at DPR {pxratio:g}")


if __name__ == "__main__":
    main()
