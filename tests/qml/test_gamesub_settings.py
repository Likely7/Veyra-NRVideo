#!/usr/bin/env python3
"""Verify the top-level GameSub settings section and 4 independent channel switches."""
import argparse
import json
import os
from pathlib import Path
import sys

os.environ.setdefault('QT_QPA_PLATFORM', 'offscreen')
os.environ.setdefault('QT_QUICK_BACKEND', 'software')
os.environ.setdefault('QML_DISABLE_DISK_CACHE', '1')
from PySide6.QtCore import QObject, Property, Signal, Slot, QUrl, QPoint, QPointF, QRectF, QEventLoop, QTimer, Qt, qVersion
from PySide6.QtGui import QGuiApplication
from PySide6.QtQml import QQmlApplicationEngine, QJSValue
from PySide6.QtQuick import QQuickItem
from PySide6.QtTest import QTest

ROOT = Path(__file__).resolve().parents[2]


def val(obj, key):
    value = obj.property(key)
    return value.toVariant() if isinstance(value, QJSValue) else value


def descendants(item):
    for child in item.childItems():
        yield child
        yield from descendants(child)


def settle(ms=90):
    loop = QEventLoop()
    QTimer.singleShot(ms, loop.quit)
    loop.exec()


class MockUpdates(QObject):
    changed = Signal()
    @Property('QVariantMap', notify=changed)
    def portable(self): return dict(available=False, downloading=False, installing=False, ready=False, restarting=False, targetVersion='', sizeText='')
    @Property(bool, notify=changed)
    def checking(self): return False
    @Property(str, notify=changed)
    def latestVersion(self): return ''


class SettingsBridge(QObject):
    preferencesChanged = Signal()
    gameSubChanged = Signal()
    settingsChanged = Signal()
    audioChanged = Signal()
    stateChanged = Signal()

    def __init__(self):
        super().__init__()
        self._prefs = {}
        self._enabled = True
        self._status = '字幕加载完毕，监听中'
        self._offset = 0
        self._display_mode = 0
        self._npc_mode = 0
        self._updates = MockUpdates(self)
        self.opened_directories = 0

    @Property('QVariantMap', notify=preferencesChanged)
    def preferences(self): return self._prefs

    @Slot(str, 'QVariant', result=bool)
    def setPreference(self, key, value):
        self._prefs = {**self._prefs, key: value}
        self.preferencesChanged.emit()
        return True

    @Property(bool, notify=gameSubChanged)
    def gameSubEnabled(self): return self._enabled
    @gameSubEnabled.setter
    def gameSubEnabled(self, v):
        self._enabled = bool(v)
        self._status = '字幕加载完毕，监听中' if self._enabled else ''
        self.gameSubChanged.emit()

    @Property(str, notify=gameSubChanged)
    def gameSubStatus(self): return self._status

    @Property(int, notify=preferencesChanged)
    def gameSubOffsetMs(self): return self._offset
    @gameSubOffsetMs.setter
    def gameSubOffsetMs(self, v):
        self._offset = int(v)
        self.preferencesChanged.emit()

    @Property(int, notify=preferencesChanged)
    def gameSubDisplayMode(self): return self._display_mode
    @gameSubDisplayMode.setter
    def gameSubDisplayMode(self, v):
        self._display_mode = int(v)
        self.preferencesChanged.emit()

    @Property(int, notify=preferencesChanged)
    def gameSubNpcMode(self): return self._npc_mode
    @gameSubNpcMode.setter
    def gameSubNpcMode(self, v):
        self._npc_mode = int(v)
        self.preferencesChanged.emit()

    @Property(str, notify=gameSubChanged)
    def gameSubDatabaseName(self): return 'resources.json'

    @Property(str, notify=gameSubChanged)
    def gameSubDirectory(self): return 'C:/Veyra/GameSub'

    @Slot(result=bool)
    def openGameSubDirectory(self):
        self.opened_directories += 1
        return True

    # Minimal properties read by other sections of SettingsPage.qml during creation.
    @Property(QObject, constant=True)
    def updates(self): return self._updates
    @Property(QObject, constant=True)
    def xbox(self): return None
    @Property(QObject, constant=True)
    def liveTranslation(self): return None
    @Property(QObject, constant=True)
    def perfDiagnostics(self): return None
    @Property(bool, constant=True)
    def reducedMotion(self): return True
    @Property(int, constant=True)
    def uiScaleActive(self): return 0
    @Property(str, constant=True)
    def defaultPage(self): return 'home'
    @Property(bool, constant=True)
    def launchAtLogin(self): return False
    @Property(int, constant=True)
    def hdrOutputMode(self): return 0
    @Property(bool, constant=True)
    def deinterlaceAvailable(self): return True
    @Property(str, constant=True)
    def hdrScreenshotMode(self): return "sdr"
    @Property(str, constant=True)
    def screenshotDirectory(self): return 'C:/Screenshots'
    @Property(bool, constant=True)
    def localCaptureControlAvailable(self): return False
    @Property(bool, constant=True)
    def localCaptureControlEnabled(self): return False
    @Property(str, constant=True)
    def recordingDirectory(self): return 'C:/Videos'
    @Property(int, constant=True)
    def recordingBitrateMbps(self): return 0
    @Property(int, constant=True)
    def recordingFpsLimit(self): return 0
    @Property(bool, constant=True)
    def recordingHevc(self): return False
    @Property(bool, constant=True)
    def recordingAudio(self): return True
    @Property(bool, constant=True)
    def recordingMicrophone(self): return False
    @Property(bool, constant=True)
    def recordingMicrophoneTrack(self): return False
    @Property(str, constant=True)
    def recordingMicrophoneId(self): return ''
    @Property('QVariantList', constant=True)
    def microphoneDevices(self): return []
    @Property('QVariantMap', constant=True)
    def virtualCameraState(self): return {}
    @Property(bool, constant=True)
    def virtualCameraEnabled(self): return False
    @Property(int, constant=True)
    def virtualCameraFps(self): return 0
    @Property(bool, constant=True)
    def replayEnabled(self): return False
    @Property(int, constant=True)
    def replaySeconds(self): return 60
    @Property('QVariantMap', constant=True)
    def replayState(self): return {}
    @Property(int, constant=True)
    def audioSyncMode(self): return 0
    @Property(bool, constant=True)
    def audioSyncLive(self): return False
    @Property(float, constant=True)
    def audioCompensationMs(self): return 0.0
    @Property(int, constant=True)
    def audioOffsetMs(self): return 0
    @Property(float, constant=True)
    def volume(self): return 1.0
    @Property(float, constant=True)
    def maximumVolume(self): return 1.5
    @Property(str, constant=True)
    def audioOutputStatus(self): return '默认输出'
    @Property(str, constant=True)
    def gpuPriorityStatus(self): return '高'
    @Property(bool, constant=True)
    def enhancementPrewarmAvailable(self): return False
    @Property(str, constant=True)
    def gpuMonitorName(self): return ''
    @Property('QVariantList', constant=True)
    def gpuMonitorChoices(self): return []
    @Property(str, constant=True)
    def computeGpuHint(self): return ''
    @Property(bool, constant=True)
    def hdrCurve(self): return False
    @Property(int, constant=True)
    def hdrCurveStrength(self): return 100
    @Property(str, constant=True)
    def hdrTuningPreset(self): return 'standard'
    @Property('QVariantMap', constant=True)
    def hdrDisplayInfo(self): return dict(valid=False, peakNits=1000, fullFrameNits=400, minNits=0.0)
    @Property(int, constant=True)
    def hdrDisplayPeakNits(self): return 0
    @Property('QVariantMap', constant=True)
    def hdrCurveParams(self): return {}
    @Property(bool, constant=True)
    def hdrMetadataEnabled(self): return False
    @Property('QVariantMap', constant=True)
    def hdrMetadataParams(self): return {}
    @Property(str, constant=True)
    def uiRendererActive(self): return 'gpu'
    @Property(bool, constant=True)
    def hdrFgCompatActive(self): return False
    @Property('QVariantMap', constant=True)
    def ps5(self): return dict(resolution=0, fps=0, bitrate=0)
    @Property('QVariantMap', constant=True)
    def shortcuts(self): return dict(toggleGameSub='F8', toggleNpcMode='Shift+F8', replay='F9', fullscreenStats='F10')
    @Property('QVariantList', constant=True)
    def componentList(self): return []
    @Property('QVariantMap', constant=True)
    def anrDownload(self): return {}
    @Property('QVariantMap', constant=True)
    def rifeDownload(self): return {}
    @Property('QVariantMap', constant=True)
    def effectCapabilities(self): return {}
    @Property(bool, constant=True)
    def softwareUiActive(self): return False
    @Property(bool, constant=True)
    def obsCompatActive(self): return False
    @Property(bool, constant=True)
    def obsGameCaptureActive(self): return False
    @Property(str, constant=True)
    def version(self): return '2.2.3'
    @Property(str, constant=True)
    def logFile(self): return ''
    @Property(str, constant=True)
    def dataDirectory(self): return ''
    @Slot(result=str)
    def diagnosticsReport(self): return ''
    @Slot()
    def ps5Load(self): pass
    @Slot()
    def refreshComponentList(self): pass
    @Slot()
    def refreshMicrophones(self): pass


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out-dir', type=Path, required=True)
    args = parser.parse_args()
    args.out_dir.mkdir(parents=True, exist_ok=True)
    app = QGuiApplication(sys.argv)
    bridge = SettingsBridge()
    engine = QQmlApplicationEngine()
    engine.rootContext().setContextProperty('veyra', bridge)
    warnings = []
    engine.warnings.connect(lambda ws: warnings.extend(str(w) for w in ws))
    checks = []

    def check(name, ok):
        if not ok:
            raise AssertionError(name)
        checks.append(name)

    engine.loadData(b'''import QtQuick
import "overlay" as Display
Window {
    id: win
    width: 1120; height: 920; visible: true; color: "#0C0C10"
    property string shownPage: "set"
    property string leavingPage: ""
    property real leaveT: 0
    property bool fullscreen: false
    property bool maximized: false
    Component.onCompleted: Theme.reduced = true
    Item { id: pageHost; anchors.fill: parent }
    SettingsPage { id: page; objectName: "settingsPage"; pageId: "set"; home: pageHost }
    Display.Hud {
        id: hud; objectName: "hud"; width: 1920; height: 1080; visible: false
    }
}''', QUrl.fromLocalFile(str(ROOT/'qml/Veyra/GameSubSettingsTest.qml')))
    if not engine.rootObjects():
        raise AssertionError(warnings)
    win = engine.rootObjects()[0]
    page = win.findChild(QQuickItem, 'settingsPage')
    hud = win.findChild(QObject, 'hud')
    settle(120)

    def click_item(item):
        pos = item.mapToScene(QPointF(item.width()/2, item.height()/2))
        QTest.mouseClick(win, Qt.LeftButton, Qt.NoModifier, QPoint(round(pos.x()), round(pos.y())))
        settle(100)

    # 1. Verify top-level menu entry exists and navigates to sec-gamesub.
    sections = val(page, 'sections')
    check('top-level nav contains gamesub', any(s.get('id') == 'gamesub' and s.get('label') == '游戏字幕增强' for s in sections))
    nav = win.findChild(QQuickItem, 'settings-navigation')
    nav_label = next(item for item in descendants(nav) if val(item, 'text') == '游戏字幕增强')
    click_item(nav_label)
    check('clicking top-level nav activates gamesub section', val(page, 'section') == 'gamesub')
    sec = win.findChild(QQuickItem, 'sec-gamesub')
    check('gamesub section is visible', sec is not None and sec.isVisible())

    # 2. Verify all 4 independent switches + master switch + all separated styles are present inside sec-gamesub.
    expected_controls = [
        'set-gamesub-subtitles', 'set-gamesub-display-mode', 'set-gamesub-offset', 'set-gamesub-open-dir',
        'set-gamesub-radio', 'set-gamesub-size', 'set-gamesub-position',
        'set-gamesub-npc', 'set-gamesub-npc-mode',
        'set-gamesub-lyrics', 'set-gamesub-lyrics-size', 'set-gamesub-lyrics-position',
        'set-gamesub-police', 'set-gamesub-police-display-mode',
    ]
    sec_names = {item.objectName() for item in descendants(sec) if item.objectName()}
    for name in expected_controls:
        check(f'control {name} lives in top-level gamesub section', name in sec_names)

    check('upstream and custom settings do not duplicate the master switch',
          sum(item.objectName() == 'set-gamesub-subtitles' for item in descendants(page)) == 1)
    click_item(sec.findChild(QQuickItem, 'set-gamesub-open-dir'))
    check('directory button calls the host entry point', bridge.opened_directories == 1)

    # Every row inside sec-gamesub must have a clear explanation hint.
    row_names = [
        'gamesub-status-row', 'gamesub-display-mode-row', 'gamesub-offset-row',
        'gamesub-radio-enabled-row', 'gamesub-size-row', 'gamesub-position-row',
        'gamesub-npc-enabled-row', 'npc-subtitle-mode-row',
        'gamesub-lyrics-enabled-row', 'gamesub-lyrics-size-row', 'gamesub-lyrics-position-row',
        'gamesub-police-enabled-row', 'gamesub-police-display-row',
    ]
    for row_name in row_names:
        row = sec.findChild(QObject, row_name)
        check(f'row {row_name} has non-empty user hint', row is not None and len(str(val(row, 'hint') or '').strip()) >= 8)

    # Capture top and bottom screenshots for visual layout review.
    win.grabWindow().save(str(args.out_dir/'gamesub-settings-top.png'))
    body_scroll = sec.parentItem().parentItem().parentItem()
    body_scroll.setProperty('contentY', max(0, val(body_scroll, 'contentHeight') - body_scroll.height()))
    settle(100)
    win.grabWindow().save(str(args.out_dir/'gamesub-settings-bottom.png'))
    body_scroll.setProperty('contentY', 0)
    settle(80)

    # 3. Verify clicking each of the 4 independent channel switches persists its own preference and updates style enablement.
    radio_sw = sec.findChild(QQuickItem, 'set-gamesub-radio')
    npc_sw = sec.findChild(QQuickItem, 'set-gamesub-npc')
    lyrics_sw = sec.findChild(QQuickItem, 'set-gamesub-lyrics')
    police_sw = sec.findChild(QQuickItem, 'set-gamesub-police')
    size_row = sec.findChild(QQuickItem, 'gamesub-size-row')
    npc_mode_row = sec.findChild(QQuickItem, 'npc-subtitle-mode-row')
    lyrics_size_row = sec.findChild(QQuickItem, 'gamesub-lyrics-size-row')
    police_display_row = sec.findChild(QQuickItem, 'gamesub-police-display-row')

    check('all 4 channel switches default to on',
          val(radio_sw, 'checked') and val(npc_sw, 'checked') and val(lyrics_sw, 'checked') and val(police_sw, 'checked'))
    click_item(radio_sw)
    check('radio toggle writes gameSubRadioEnabled=0', bridge.preferences.get('gameSubRadioEnabled') == 0 and not val(radio_sw, 'checked'))
    check('dialogue size stays enabled while NPC is still on', size_row.isEnabled())
    click_item(npc_sw)
    check('npc toggle writes gameSubNpcEnabled=0', bridge.preferences.get('gameSubNpcEnabled') == 0 and not val(npc_sw, 'checked'))
    check('dialogue size dims when both radio and NPC are off', not size_row.isEnabled())
    check('npc mode dims when NPC is off', not npc_mode_row.isEnabled())

    body_scroll.setProperty('contentY', max(0, val(body_scroll, 'contentHeight') - body_scroll.height()))
    settle(80)
    click_item(lyrics_sw)
    check('lyrics toggle writes gameSubLyricsEnabled=0', bridge.preferences.get('gameSubLyricsEnabled') == 0 and not val(lyrics_sw, 'checked'))
    check('lyrics size dims when music is off', not lyrics_size_row.isEnabled())
    click_item(police_sw)
    check('police toggle writes gameSubPoliceEnabled=0', bridge.preferences.get('gameSubPoliceEnabled') == 0 and not val(police_sw, 'checked'))
    check('police display dims when police is off', not police_display_row.isEnabled())

    # 4. Verify Hud.qml + VideoOverlayLayer.qml honor all 4 independent switches.
    radio_item = hud.findChild(QObject, 'gameSubCaption')
    lyrics_item = hud.findChild(QObject, 'radioLyricsOverlay')
    police_item = hud.findChild(QObject, 'policeOverlay')

    radio_ch = dict(visible=True, source='radio', original='Welcome to Vice City.', translation='欢迎来到罪恶都市。')
    podcast_ch = dict(visible=True, source='podcast', original='Tonight on the show.', translation='今晚的播客节目。')
    npc_ch = dict(visible=True, source='npc', original='Watch where you are going!', translation='走路看点路！')
    music_ch = dict(visible=True, source='music', original='Neon lights', translation='霓虹灯光')
    police_ch = dict(visible=True, source='police', speakerRole='dispatcher', original='All units respond.', translation='各单位注意响应。', audioId='p1', presentationId='p1')
    music_obj = dict(visible=True, audioId='song-1', title='Night Drive', artist='Synthwave', currentIndex=0,
                     cues=[dict(index=0, startSeconds=0, endSeconds=3, original='Neon lights', translation='霓虹灯光')])
    police_status = dict(visual=dict(state='lost', updatedAt=10),
                         location=dict(place='海景大道', source='officer', updatedAt=10),
                         majorEvent=dict(kind='officer_down', label='警员倒地', updatedAt=15))

    def set_hud(**kwargs):
        state = dict(active=True, reducedMotion=True, displayMode=0, size=1, position='belowOfficial',
                     musicPosition='right', musicSize=1, policeDisplayMode=1, timeSeconds=16,
                     layout=dict(videoRect=QRectF(0, 0, 1920, 1080), captionRect=QRectF(192, 942, 1536, 84), fontPx=27))
        state.update(kwargs)
        hud.setProperty('hudState', state)
        settle(70)

    # Radio switch off hides radio & podcast, leaves police/music active.
    set_hud(caption=dict(visible=True, channels=[radio_ch, police_ch]), music=music_obj, policeStatus=police_status,
            radioEnabled=False, npcEnabled=True, musicEnabled=True, policeEnabled=True)
    check('radioEnabled=False hides radio caption', not val(radio_item, 'captionVisible'))
    check('radioEnabled=False preserves music and police', val(lyrics_item, 'hasLyrics') and val(police_item, 'captionVisible'))
    set_hud(caption=dict(visible=True, channels=[podcast_ch]), radioEnabled=False)
    check('radioEnabled=False hides podcast caption', not val(radio_item, 'captionVisible') and not val(hud, 'hasContent'))

    # NPC switch off hides NPC caption, leaves radio/music/police intact.
    set_hud(caption=dict(visible=True, channels=[npc_ch]), npcEnabled=True)
    check('npcEnabled=True shows NPC caption', val(radio_item, 'captionVisible') and val(radio_item, 'prefix') == '路人：')
    set_hud(caption=dict(visible=True, channels=[npc_ch]), npcEnabled=False)
    check('npcEnabled=False hides NPC caption', not val(radio_item, 'captionVisible') and not val(hud, 'hasContent'))

    # Music switch off hides BOTH RadioLyricsOverlay and source=music fallback caption.
    set_hud(caption=dict(visible=True, channels=[music_ch]), music=music_obj, musicEnabled=False)
    check('musicEnabled=False hides lyrics overlay and does not leak music caption',
          not val(lyrics_item, 'hasContent') and not val(radio_item, 'captionVisible') and not val(hud, 'hasContent'))
    set_hud(caption=dict(visible=True, channels=[music_ch]), music=None, musicEnabled=False)
    check('musicEnabled=False blocks standalone music caption too',
          not val(radio_item, 'captionVisible') and not val(hud, 'hasContent'))

    # Police switch off hides caption, status card, and major event alert; re-enabling restores timestamps.
    set_hud(caption=dict(visible=True, channels=[police_ch]), policeStatus=police_status, policeEnabled=False)
    check('policeEnabled=False hides police caption, status, and alert',
          not val(police_item, 'captionVisible') and not val(police_item, 'hasAnyStatus')
          and val(police_item, 'majorEventObj') is None and not val(hud, 'hasContent'))
    set_hud(caption=dict(visible=True, channels=[police_ch]), policeStatus=police_status, policeEnabled=True)
    check('policeEnabled=True restores police caption and original timestamps',
          val(police_item, 'captionVisible') and val(police_item, 'hasAnyStatus')
          and val(police_item, 'majorEventObj')['updatedAt'] == 15)

    check('no QML warnings', not warnings)
    result = dict(success=True, qt=qVersion(), checks=checks, passed=len(checks), warnings=warnings)
    (args.out_dir/'result.json').write_text(json.dumps(result, ensure_ascii=False, indent=2)+'\n')
    print(f'Passed {len(checks)} GameSub settings & channel toggle checks; Qt {qVersion()}')
    win.close()
    engine.deleteLater()
    settle(30)


if __name__ == '__main__':
    main()
