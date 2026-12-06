from pathlib import Path
import sys
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(Path(__file__).resolve().parent))
from test_radio_lyrics import *
app=QGuiApplication([]);engine=QQmlApplicationEngine();engine.loadData(b'''import QtQuick
Window {width:1920;height:1080;visible:host.hasContent
 VideoHudHost {id:host;objectName:"host";width:1920;height:1080;active:true}
}''',QUrl.fromLocalFile(str(ROOT/'qml/Veyra/Activation.qml')))
window=engine.rootObjects()[0];host=window.findChild(QObject,'host')
host.setProperty('source',QUrl.fromLocalFile(str(ROOT/'qml/Veyra/overlay/Hud.qml')));settle()
assert not window.isVisible()
host.setProperty('hudState',dict(active=True,music=song(),musicPosition='right'));settle()
assert window.isVisible() and value(host,'hasContent'), 'Song must open the transparent HUD window from a hidden initial state'
lyrics=window.findChild(QObject,'radioLyricsOverlay')
radio=window.findChild(QObject,'gameSubCaption')
speech=dict(visible=True,source='radio',original='Host over music',translation='主持人正在说话')
for position,hidden in [('right',False),('bottom',True)]:
 host.setProperty('hudState',dict(active=True,music=song(),musicPosition=position,caption=speech,position='belowOfficial'));settle()
 assert window.isVisible() and value(radio,'captionVisible') and lyrics.isVisible()!=hidden
host.setProperty('hudState',dict(active=True,music=song(5),musicPosition='bottom'));settle()
assert window.isVisible() and lyrics.isVisible() and value(lyrics,'currentCueIndex')==5
host.setProperty('hudState',dict(active=False));settle()
assert not window.isVisible()
print('LYRICS_WINDOW_ACTIVATION_AND_COEXISTENCE_PASS')
