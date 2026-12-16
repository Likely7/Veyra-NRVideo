"""Render production police mobility modes and verify a hard status clear."""
import argparse
import os
from pathlib import Path

os.environ.setdefault('QT_QPA_PLATFORM', 'offscreen')
os.environ.setdefault('QT_QUICK_BACKEND', 'software')
from PySide6.QtCore import QPointF, QRect, QUrl
from PySide6.QtGui import QGuiApplication, QImage, QPainter
from PySide6.QtQml import QQmlApplicationEngine, QJSValue
from PySide6.QtQuick import QQuickItem
from PySide6.QtTest import QTest

ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--out-dir', type=Path, required=True)
    args = parser.parse_args()
    args.out_dir.mkdir(parents=True, exist_ok=True)
    app = QGuiApplication([])
    engine = QQmlApplicationEngine()
    warnings = []
    engine.warnings.connect(lambda rows: warnings.extend(str(row) for row in rows))
    engine.loadData(b'''import QtQuick
import "overlay" as Display
Window { width:1920; height:1080; visible:true; color:"#18202a"
 Display.PoliceChannelOverlay { anchors.fill:parent; reducedMotion:true; currentTimeSec:100 }
}''', QUrl.fromLocalFile(str(ROOT/'qml/Veyra/PoliceMobilityTest.qml')))
    assert engine.rootObjects(), warnings
    window = engine.rootObjects()[0]
    hud = window.findChild(QQuickItem, 'policeOverlay')

    def item(name):
        return next(x for x in hud.findChildren(QQuickItem, name) if x.isVisible())

    def show(mode, label, description, glyph_mode, **extra):
        hud.setProperty('status', {'mobility': dict(mode=mode, description=description, updatedAt=100, **extra)})
        QTest.qWait(100)
        image = window.grabWindow()
        glyph = item('policeMobilityGlyph')
        value = item('policeMobilityValue')
        title = item('policeMobilityLabel')
        assert title.property('text') == label, (mode, title.property('text'))
        assert value.property('text') == description, (mode, value.property('text'))
        assert glyph.property('modeKey') == glyph_mode, (mode, glyph.property('modeKey'))
        ratio = image.devicePixelRatio()
        points = [part.mapToScene(QPointF()) for part in (glyph, title, value)]
        x, y = round(points[0].x()*ratio), round(points[0].y()*ratio)
        glyph_pixels = image.copy(QRect(x, y, round(glyph.width()*ratio), round(glyph.height()*ratio)))
        x = round(min(p.x() for p in points)*ratio)
        return image.copy(QRect(x-7, y-5, round(310*ratio), round(25*ratio))), glyph_pixels

    for corner in ('topLeft','bottomRight'):
        hud.setProperty('position', corner)
        airborne, air_pixels = show('foot', '移动', '空中移动', 'aircraft', reportedMode='airborne')
        assert show('airborne', '移动', '空中移动', 'aircraft')[1] == air_pixels
        aircraft, craft_pixels = show('aircraft', '载具', '直升机', 'aircraft')
        foot, foot_pixels = show('foot', '移动', '徒步', 'foot')
        assert air_pixels == craft_pixels
        assert air_pixels != foot_pixels
        assert air_pixels != show('car', '载具', '轿车', 'car')[1]
        assert air_pixels != show('boat', '载具', '快艇', 'boat')[1]
        assert show('foot', '移动', '游泳', 'foot', reportedMode='swimming')[1] == foot_pixels
        width, height = airborne.width(), airborne.height()
        comparison = QImage(width*3, 3*height*3, QImage.Format.Format_RGB32)
        painter = QPainter(comparison)
        for row, image in enumerate((airborne, aircraft, foot)):
            painter.drawImage(QRect(0, row*height*3, width*3, height*3), image)
        painter.end()
        assert comparison.save(str(args.out_dir/(corner+'-airborne-aircraft-foot.png')))

    for empty in (None, {}):
        hud.setProperty('reducedMotion', False)
        hud.setProperty('status', dict(mobility=dict(mode='car', description='旧车', updatedAt=100),
            deploymentNotice=dict(unit='空中单位',stage='authorized',updatedAt=100)))
        QTest.qWait(450)
        assert item('policeStatusCard').isVisible()
        assert hud.property('hasContent')
        hud.setProperty('status', empty)
        QTest.qWait(16)
        displayed = hud.property('displayedStatus')
        assert displayed.isNull() if isinstance(displayed, QJSValue) else displayed is None, displayed
        assert not [x for x in hud.findChildren(QQuickItem,'policeStatusCard') if x.isVisible()]
        assert not hud.property('hasContent')
        assert not hud.property('supportTransitionActive')
    hud.setProperty('reducedMotion', True)
    show('foot', '移动', '徒步', 'foot')
    assert not warnings, warnings
    print('Both HUD positions: mobility labels, rendered glyphs, instant reset and next report; 0 QML warnings')


if __name__ == '__main__':
    main()
