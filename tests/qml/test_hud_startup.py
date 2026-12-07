#!/usr/bin/env python3
"""Exercise the production in-swapchain HUD controller on startup and state transitions."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_video_overlay import (Bridge, QGuiApplication, QObject, QQmlApplicationEngine,
                                QQuickItem, QQuickWindow, QRectF, QUrl, ROOT, value, wait)


app = QGuiApplication([])
engine = QQmlApplicationEngine()
bridge = Bridge()
bridge.caption = {}
engine.rootContext().setContextProperty('veyra', bridge)
warnings = []
engine.warnings.connect(lambda rows: warnings.extend(str(row) for row in rows))
source = (ROOT / 'qml/Veyra/Main.qml').read_text(encoding='utf-8')
start = source.index('    readonly property var gameSubHudState:')
end = source.index('    // Where the picture sits', start)
harness = '''import QtQuick
Window {
    id:root; width:960; height:640; visible:true
    property string page:"min"
    property string shownPage:"min"
    property bool onboardingActive:false
    property string loadNotice:""
    QtObject { id:toast; function show(message, persistent) { root.loadNotice=message } }
    Item { id:videoHost; objectName:"videoHost"; width:920; height:540 }
''' + source[start:end] + '\n}'
engine.loadData(harness.encode(), QUrl.fromLocalFile(str(ROOT / 'qml/Veyra/StartupTest.qml')))
assert engine.rootObjects(), warnings
owner = engine.rootObjects()[0]
video_host = owner.findChild(QQuickItem, 'videoHost')
controller = owner.findChild(QObject, 'videoOverlayController')
wait(100)
assert owner.findChild(QQuickWindow, 'videoOverlayWindow') is None, 'No external videoOverlayWindow HWND may be created'
assert not any(w.objectName() == 'videoOverlayWindow' for w in QGuiApplication.allWindows())
assert controller is not None, 'In-swapchain videoOverlayController must exist'
assert bridge.display_states, 'Initial display HUD state must be pushed once ready'
initial = bridge.display_states[-1]
assert initial.get('active') is True
assert initial.get('viewportWidth') == 920 and initial.get('viewportHeight') == 540
assert initial.get('layout', {}).get('videoRect') == QRectF(0, 0, 920, 540)
assert initial.get('bottomInset') == 0 and initial.get('pixelRatio', 0) > 0
assert bridge.calls == 1, f'Expected 1 layout call on startup, got {bridge.calls}'

for _ in range(10):
    bridge.snapshotChanged.emit()
wait()
assert bridge.calls == 1, 'Repeated snapshotChanged with unchanged geometry must not call videoOverlayLayout'

bridge.caption = dict(visible=True, source='radio', original='First startup caption', translation='首次启动字幕')
bridge.captionChanged.emit()
wait(100)
assert bridge.display_states[-1].get('active') is True
assert bridge.display_states[-1].get('caption', {}).get('translation') == '首次启动字幕'
assert bridge.calls == 1, 'Caption update alone must not recompute layout'

bridge.gameSubEnabled = False
wait()
assert bridge.display_states[-1].get('active') is False
bridge.gameSubEnabled = True
wait()
assert bridge.display_states[-1].get('active') is True
assert bridge.display_states[-1].get('caption', {}).get('translation') == '首次启动字幕'

video_host.setProperty('width', 1280)
video_host.setProperty('height', 720)
wait()
assert bridge.calls == 2
assert bridge.display_states[-1].get('viewportWidth') == 1280 and bridge.display_states[-1].get('viewportHeight') == 720
assert bridge.display_states[-1].get('layout', {}).get('videoRect') == QRectF(0, 0, 1280, 720)

owner.setProperty('page', 'set')
owner.setProperty('shownPage', 'set')
wait()
assert bridge.display_states[-1].get('active') is False
owner.setProperty('page', 'pro')
owner.setProperty('shownPage', 'pro')
wait()
assert bridge.display_states[-1].get('active') is True

owner.setVisibility(QQuickWindow.Minimized)
wait()
assert bridge.display_states[-1].get('active') is False
owner.setVisibility(QQuickWindow.Windowed)
wait()
assert bridge.display_states[-1].get('active') is True

owner.setProperty('onboardingActive', True)
wait()
assert bridge.display_states[-1].get('active') is False
owner.setProperty('onboardingActive', False)
wait()
assert bridge.display_states[-1].get('active') is True

bridge.gameSubHudLoadFailed.emit('HUD load failed')
wait()
assert not bridge.enabled
assert value(owner, 'loadNotice') == 'HUD load failed'
assert bridge.display_states[-1].get('active') is False

assert not warnings, warnings
engine.deleteLater()
wait()
print('PRODUCTION_HUD_STARTUP_GEOMETRY_AND_FIRST_CAPTION_PASS')
