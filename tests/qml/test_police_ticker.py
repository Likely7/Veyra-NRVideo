"""Render bounded dispatch/place tickers, independent fact fading and outfit columns."""
import math
import argparse
import copy
import json
import os
from pathlib import Path

os.environ.setdefault('QT_QPA_PLATFORM', 'offscreen')
os.environ.setdefault('QT_QUICK_BACKEND', 'software')
from PySide6.QtCore import QObject, QPointF, QRectF, QUrl
from PySide6.QtGui import QFontInfo
from PySide6.QtGui import QGuiApplication
from PySide6.QtQml import QQmlApplicationEngine, QQmlExpression, QJSValue
from PySide6.QtQuick import QQuickWindow
from PySide6.QtTest import QTest

ROOT = Path(__file__).resolve().parents[2]


def val(obj, name):
    v = obj.property(name)
    return v.toVariant() if isinstance(v, QJSValue) else v


def descendants(item):
    for child in item.childItems():
        yield child
        yield from descendants(child)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out-dir', type=Path, required=True)
    args = parser.parse_args()
    args.out_dir.mkdir(parents=True, exist_ok=True)
    app = QGuiApplication([])
    engine = QQmlApplicationEngine()
    warnings, checks = [], []
    engine.warnings.connect(lambda ws: warnings.extend(str(w) for w in ws))
    engine.loadData(b'''import QtQuick
import "overlay" as Display
Window { width:1920; height:1080; visible:true; color:"transparent"
    Display.PoliceChannelOverlay { anchors.fill:parent; uiLocale:"zh-CN"; reducedMotion:true }
}''', QUrl.fromLocalFile(str(ROOT/'qml/Veyra/PoliceTickerTest.qml')))
    assert engine.rootObjects(), warnings
    win = engine.rootObjects()[0]
    hud = win.findChild(QObject, 'policeOverlay')
    card = win.findChild(QObject, 'policeStatusCard')

    def check(name, result):
        assert result, name
        checks.append(name)

    def apply(status, caption, now=100):
        hud.setProperty('currentTimeSec', float(now))
        hud.setProperty('status', status)
        hud.setProperty('caption', caption)
        QTest.qWait(100)
        win.grabWindow()

    def visible(name):
        return [x for x in descendants(hud) if x.objectName() == name and x.isVisible()]

    def ticker():
        return visible('policeCaptionPrimaryTicker')[0]

    def plate():
        return next(x for x in descendants(hud) if x.objectName() == 'policeCaptionPlate' and val(x, 'active'))

    def part(kind, color, stamp=98):
        return dict(type=kind, description=kind, colorKey=color, updatedAt=stamp)

    base = dict(visual=dict(state='lost', updatedAt=99), search=dict(state='active', updatedAt=99),
                mobility=dict(mode='car', description='红色跑车', colorKey='red', updatedAt=90),
                location=dict(place='繁缕街', source='officer', updatedAt=98),
                threat=dict(label='确认持械',certainty='confirmed',updatedAt=98),
                deployments=[dict(unit='空中单位',stage='on_scene',updatedAt=98),
                             dict(unit='战术单位',stage='en_route',updatedAt=98)],
                clothing=[dict(subjectId='suspect_a', parts=dict(headgear=part('棒球帽','black'),
                    top=part('战术背心','blue'), bottom=part('长裤','black'))),
                    dict(subjectId='suspect_b', parts=dict(top=part('夹克','red',85)))])
    short = dict(visible=True, identity='short', speakerRole='officer', text='注意前方路口。', updatedAt=99)
    long = dict(visible=True, identity='long', speakerRole='dispatcher', updatedAt=99,
                text='各单位请注意，嫌犯驾驶一辆红色跑车向高速公路方向逃离。保持警戒，注意沿途车辆；空中单位继续观察，地面单位前往附近路口协助搜索。')
    apply(base, short)
    short_card, short_caption, short_height = card.width(), plate().width(), card.height()
    check('short status uses content width below its 300px ceiling', 260 <= short_card < 300)
    check('short caption shrinks below 620px ceiling', short_caption < 620)
    check('short caption fits inside the minimap width',0 < short_caption < 300)
    panel = win.findChild(QObject,'policeStatusPanel')
    content = win.findChild(QObject,'policeStatusContent')
    divider = win.findChild(QObject,'policeStatusDivider')
    check('detailed card keeps its status-to-facts divider', divider.isVisible())
    for corner in ('topLeft', 'bottomRight'):
        hud.setProperty('position', corner)
        for visual in ('suspected', 'reported', 'visual', 'regained', 'lost'):
            apply(dict(visual=dict(state=visual, updatedAt=99)), short)
            headline = win.findChild(QObject,'policeVisualHeadline')
            header = headline.parentItem()
            icon = win.findChild(QObject,'policeStatusBadge')
            age = win.findChild(QObject,'policeVisualAge')
            centre = panel.mapToScene(QPointF(0,panel.height()/2)).y()
            check(corner+' '+visual+' single-line card omits an empty divider', not divider.isVisible())
            check(corner+' '+visual+' centres the status badge, headline and age within the card',
                  all(abs(x.mapToScene(QPointF(0,x.height()/2)).y()-centre) <= .5 for x in (icon,headline,age)))
    hud.setProperty('position', 'topLeft')
    apply(base,short)
    check('combined Chinese sight and search title fits beside the badge and clock',
          val(headline, 'font').pixelSize() == 20 and val(headline, 'overflow') == 0
          and val(hud, 'headerLabel') == '失去目视 · 搜寻中'
          and val(visible('policeStatusBadgeLabel')[0], 'text') == '失去目视'
          and val(headline, 'pages') == ['搜寻中'])
    check('status card has equal 14px left and right content insets',
          content.x() == 14 and panel.width()-content.x()-content.width() == 14)
    check('top-left remains aligned with minimap and clear of native bars',
          card.mapToScene(QPointF(0,0)) == QPointF(32,140))
    ages = [x for x in descendants(hud) if x.isVisible() and x.objectName() in
            ('policeVisualAge','policeSearchAge','policeMobilityAge','policeLocationAge','policeAppearanceAge','policeClothingAge','policeDeploymentTime')]
    check('only visual headline retains a visible timer', [x.objectName() for x in ages] == ['policeVisualAge'])
    check('headline timer tracks visual fact rather than newest unrelated report', val(ages[0], 'text') == '1秒前')
    units = visible('policeDeploymentChip')
    labels = visible('policeDeploymentLabel')
    # v1.1 v2: each support label hugs its own text and the pair packs from the left with an 8px gap.
    check('air and tactical units hug their labels on the same row, left-packed',
          len(units) == 2 and all(abs(u.width()-(math.ceil(l.implicitWidth())+31)) <= 1 for u, l in zip(units, labels))
          and abs(units[0].mapToScene(QPointF()).y()-units[1].mapToScene(QPointF()).y()) < .01
          and abs(units[1].mapToScene(QPointF()).x()-(units[0].mapToScene(QPointF()).x()+units[0].width()+8)) <= 1)
    contents = visible('policeDeploymentContent')
    check('support icon and text groups are centred in their equal-width frames',
          all(abs(row.mapToScene(QPointF(row.width()/2,0)).x()
                  -unit.mapToScene(QPointF(unit.width()/2,0)).x()) <= .5
              for row,unit in zip(contents,units)))
    check('support text keeps aligned baselines',
          abs(labels[0].mapToScene(QPointF(0,val(labels[0],'baselineOffset'))).y()
                  -labels[1].mapToScene(QPointF(0,val(labels[1],'baselineOffset'))).y()) < .75)
    check('standard support messages fit without elision',all(not val(label,'truncated') for label in labels))
    heading,armed = visible('policeAppearanceHeading')[0],visible('policeThreatLabel')[0]
    check('armed information shares the appearance heading baseline',
          abs(heading.mapToScene(QPointF(0,val(heading,'baselineOffset'))).y()
              -armed.mapToScene(QPointF(0,val(armed,'baselineOffset'))).y()) < .75)
    rows = visible('policeAppearanceRow')
    garments = [next(x for x in descendants(row) if x.objectName() == 'policeClothingRow' and val(x,'partKey') == 'top') for row in rows]
    # v1.1 v2: each person's garments stack from the top under its own appearance line.
    first_rows = [min((x for x in descendants(row) if x.objectName() == 'policeClothingRow' and x.isVisible()),
                      key=lambda x: x.mapToScene(QPointF()).y()) for row in rows]
    check('each outfit starts at the top of its own garment area',
          all(abs(x.y()) <= 1 for x in first_rows))
    check('no clothing colour dots introduced', not visible('policeClothingColorDot'))
    descriptions = visible('policeClothingDescription')
    check('clothing preserves reported type order',
          [val(x,'text') for x in descriptions] == ['棒球帽','战术背心','长裤','夹克'])
    # v1.1 v2: names and garments are left-aligned; garments indent past the identity icon column.
    check('every suspect name and garment is left-aligned',
          all(QQmlExpression(engine.rootContext(),x,'horizontalAlignment === Qt.AlignLeft').evaluate()[0]
              for x in visible('policeAppearanceSubject')+descriptions))
    # A sparse outfit is centred across the same area, without blank anatomy
    # slots; one, two and three garments use equally spaced cell centres.
    for count in (1,2,3):
        sparse = copy.deepcopy(base)
        parts = [('headgear',part('棒球帽','black')),('top',part('夹克','red')),('bottom',part('长裤','black'))]
        sparse['clothing'][1]['parts'] = dict(parts[:count])
        apply(sparse,short)
        b = visible('policeAppearanceRow')[1]
        area = next(x for x in descendants(b) if x.objectName() == 'policeClothingArea')
        garments = [x for x in descendants(area) if x.objectName() == 'policeClothingRow' and x.isVisible()]
        centres = sorted(x.y()+x.height()/2 for x in garments)
        check(f'{count} reported garments have evenly spaced centred slots',
              len(centres) == count and all(abs(y-(i+.5)*area.height()/count) <= .5 for i,y in enumerate(centres)))
    overloaded = copy.deepcopy(base)
    overloaded['clothing'].append(dict(subjectId='suspect_c',parts=dict(top=part('第三人上衣','white'))))
    overloaded['clothing'][0]['parts']['fullBody'] = part('连体服','green')
    apply(overloaded,short)
    check('no third suspect can appear even with an over-capacity snapshot',
          len(visible('policeAppearanceRow')) == 2 and all(val(x,'subjectId') != 'suspect_c' for x in visible('policeAppearanceRow')))
    check('full outfit replaces torso and legs instead of adding a fourth row',
          [r['part'] for r in val(hud,'appearanceColumns')[0]['rows']] == ['headgear','fullBody']
          and all(len(p['rows']) <= 3 for p in val(hud,'appearanceColumns')))
    overloaded['clothing'][0]['parts']['top']['updatedAt'] = 99
    apply(overloaded,short)
    check('newer separate clothes supersede an older full outfit',
          [r['part'] for r in val(hud,'appearanceColumns')[0]['rows']] == ['headgear','top','bottom'])
    apply(dict(clothing=[overloaded['clothing'][2]]),short)
    check('an unsupported third-person-only snapshot does not create an empty status card',
          not visible('policeAppearanceRow') and not val(hud,'hasAnyStatus'))
    anonymous = dict(appearance=dict(subjectId='unattributed', description='身高已通报', reportId='one-report', updatedAt=99),
                     clothing=[dict(subjectId='unattributed', reportId='one-report', parts=dict(top=part('开衫','brown')))])
    apply(anonymous, short)
    check('appearance and clothing in the same report share one generic person column',
          len(val(hud,'appearanceColumns')) == 1 and len(visible('policeAppearanceRow')) == 1)
    separate = copy.deepcopy(anonymous)
    separate['clothing'][0]['reportId'] = 'another-report'
    apply(separate, short)
    check('single player anonymous reports share one appearance column',
          len(val(hud,'appearanceColumns')) == 1)
    # PR #4 replay: A is described, an unowned garment follows, then B is described.
    replay = dict(suspects=dict(state='multiple', updatedAt=99),
                  appearances=[dict(subjectId='suspect_a', updatedAt=94,
                                    description='拉丁裔女性 · 健壮体型 · 女性 · 30多岁'),
                               dict(subjectId='suspect_b', updatedAt=98, description='留短发')],
                  clothing=[dict(subjectId='unattributed', parts=dict(top=dict(part('夹克','brown'), updatedAt=96)))])
    apply(replay, short)
    people = val(hud, 'appearanceColumns')
    check('unowned clothes attach to A, not the later B', [x['subjectId'] for x in people] == ['suspect_a','suspect_b']
          and [r['description'] for r in people[0]['rows']] == ['夹克'] and not people[1]['rows'])
    check('identity line removes contained repeats and orders age before build',
          '拉丁裔女性 · 30多岁 · 健壮体型' in [val(x,'text') for x in visible('policeAppearanceDescription')])
    older = copy.deepcopy(replay)
    older['appearances'][0]['updatedAt'] = 80
    apply(older, short)
    check('unowned clothes do not attach beyond 15 seconds', not any(x['rows'] for x in val(hud,'appearanceColumns')))
    mixed = copy.deepcopy(replay)
    mixed['appearances'][0]['subjectId'] = 'suspect_single'
    apply(mixed, short)
    names = visible('policeAppearanceSubject')
    check('generic and named columns reserve the same title line', len(names) == 2
          and abs(names[0].mapToScene(QPointF()).y()-names[1].mapToScene(QPointF()).y()) < .75)
    named = dict(appearance=dict(subjectId='jason_duval', name='杰森',
                                 identityConfirmed=True, updatedAt=99))
    apply(named, short)
    check('confirmed name alone opens the existing appearance section',
          val(hud,'hasAnyStatus') and len(visible('policeAppearanceRow')) == 1
          and any(val(item,'text') == '杰森' for item in visible('policeAppearanceSubject')))
    check('normalized named identity omits redundant confirmation badge',
          not visible('policeIdentityLabel'))
    apply(dict(appearances=[named['appearance'],dict(subjectId='lucia_caminos', name='露西娅',
                                                   identityConfirmed=True, updatedAt=99)]), short)
    check('two confirmed names keep two separate centered person columns',
          {val(item,'text') for item in visible('policeAppearanceSubject')} == {'杰森','露西娅'}
          and len(val(hud,'appearanceColumns')) == 2)
    apply(dict(appearance=dict(named['appearance'], identityConfirmed=False)), short)
    check('an unconfirmed name alone does not imply identified appearance', not val(hud,'hasAnyStatus'))
    apply(base,short)
    descriptions = visible('policeClothingDescription')
    check('reported blue/red clothing hues remain distinct',
          val(descriptions[1],'color').blueF() > val(descriptions[1],'color').redF()
          and val(descriptions[-1],'color').redF() > val(descriptions[-1],'color').blueF())
    fresh = val(visible('policeLocationValue')[0], 'color').redF()
    aging = copy.deepcopy(base)
    aging['search']['updatedAt'] = 140  # Renew the card, not the old location.
    hud.setProperty('status', aging)
    hud.setProperty('currentTimeSec', 140.)
    QTest.qWait(80)
    old = val(visible('policeLocationValue')[0], 'color').redF()
    check('location fades progressively but stays readable', .68 < old < fresh)
    # A new vehicle report must not refresh an old location or garment.
    before = val(descriptions[-1], 'color')
    update = copy.deepcopy(base)
    update['mobility']['updatedAt'] = 140
    hud.setProperty('status', update)
    QTest.qWait(80)
    check('unrelated update does not brighten old location', abs(val(visible('policeLocationValue')[0],'color').redF()-old) < .001)
    check('unrelated update does not brighten old clothing', val(visible('policeClothingDescription')[-1],'color') == before)
    # Long text hits the ceiling; the whole source remains in the ticker.
    long_place = '繁缕街上的鲍威尔建材仓库以北、沿滨海道路前往高速公路出口附近'
    wide = copy.deepcopy(base)
    wide['location']['place'] = long_place
    apply(wide, long)
    t = ticker()
    check('long status and caption respect their independent ceilings', card.width() == 300 and plate().width() == 620)
    units = visible('policeDeploymentChip')
    # v1.1 v2: support labels pack from the content's left edge with an 8px gap and never overflow it.
    check('support row starts at the content edge and stays inside it at maximum card width',
          units[0].mapToScene(QPointF()).x() == content.mapToScene(QPointF()).x()
          and units[-1].mapToScene(QPointF()).x()+units[-1].width()
              <= content.mapToScene(QPointF()).x()+content.width()+.01
          and abs(units[1].x()-units[0].x()-units[0].width()-8) < .01)
    hud.setProperty('statusMaxWidth',299.)
    QTest.qWait(100)
    units = visible('policeDeploymentChip')
    check('support labels stay left-packed inside odd card widths',
          units[0].x() == 0 and units[-1].x()+units[-1].width() <= content.width()+.01)
    hud.setProperty('statusMaxWidth',300.)
    QTest.qWait(100)
    check('radio holds complete original text without summarization', val(t,'text') == long['text'])
    check('reduced-motion static slices preserve every source character', ''.join(val(t,'pages')) == long['text'])
    location = visible('policeLocationValue')[0]
    check('long location is clipped to available value column', val(location,'clip') and val(location,'overflow') > 0 and val(location,'text') == long_place)
    # Switching off reduced motion starts a real timed, single-line marquee.
    hud.setProperty('reducedMotion', False)
    QTest.qWait(500)
    t, location = ticker(), visible('policeLocationValue')[0]
    check('marquees start at the beginning with a reading pause', val(t,'offset') == 0 and val(location,'offset') == 0)
    QTest.qWait(1550)
    check('both radio and location move within clipped bounds',
          0 < val(t,'offset') <= val(t,'overflow') and 0 < val(location,'offset') <= val(location,'overflow'))
    rolling_offset = val(t,'offset')
    hud.setProperty('status',copy.deepcopy(base))
    QTest.qWait(100)
    check('upper card resizing neither changes radio width nor restarts its scroll',
          plate().width() == 620 and val(t,'offset') > rolling_offset)
    hud.setProperty('status',copy.deepcopy(wide))
    QTest.qWait(650)
    check('rolling text stays on a single line', val(t.findChild(QObject,'policeCaptionPrimaryLine'),'lineCount') == 1)
    win.grabWindow().save(str(args.out_dir/'rolling.png'))
    # Finish at the real end of each source, pause there, then start over.
    for item in (t, location):
        item.setProperty('startPauseMs', 0)
        item.setProperty('pixelsPerSecond', 4000.)
        item.setProperty('resetKey', 'end-probe')
    QTest.qWait(500)
    check('both tickers reach and hold their complete final text',
          abs(val(t,'offset')-val(t,'overflow')) < .01
          and abs(val(location,'offset')-val(location,'overflow')) < .01)
    # New short message and place reset their own scroll, not another fact clock.
    apply(base, short)
    check('new caption and place reset to their starts', val(ticker(),'offset') == 0 and val(visible('policeLocationValue')[0],'offset') == 0)
    # Fractional intermediate positions stay visible until the spring settles;
    # wait for the actual geometry clock rather than its former rounded output.
    for _ in range(100):
        QTest.qWait(10)
        if not val(hud, 'layoutAnimating'):
            break
    check('panels shrink again after a long message', card.width() == short_card and plate().width() == short_caption)
    # Only unambiguous status-only repetitions can disappear; extra detail survives.
    pure = dict(short, text='失去目视，继续搜索。', identity='pure')
    apply(base, pure)
    check('pure visual/search duplicate collapses into headline', val(hud,'captionRedundant') and not val(hud,'captionVisible'))
    extra = dict(pure, text='失去目视，继续搜索。注意前方路口有来车。', identity='extra')
    apply(base, extra)
    check('tactical detail is never dropped by duplicate suppression', val(hud,'captionVisible'))
    regained = copy.deepcopy(base)
    regained['visual'] = dict(state='regained', updatedAt=100)
    apply(regained, pure)
    check('confirmed newer visual state suppresses stale contradictory pure caption', val(hud,'captionSuperseded') and not val(hud,'captionVisible'))
    hud.setProperty('showStatus', False)
    QTest.qWait(250)
    check('caption-only mode always preserves the full broadcast', val(hud,'captionVisible'))
    hud.setProperty('showStatus', True)
    hud.setProperty('reducedMotion', True)
    apply(wide, long)
    # Same normalized geometry and content in half, quarter and letterboxed frames.
    reference = None
    for w,h,rect in [(1920,1080,QRectF(0,0,1920,1080)),(960,540,QRectF(0,0,960,540)),
                     (480,270,QRectF(0,0,480,270)),(1280,800,QRectF(0,40,1280,720))]:
        win.setWidth(w); win.setHeight(h); QTest.qWait(30)
        hud.setProperty('videoRect',rect)
        QTest.qWait(100)
        win.grabWindow()
        scale = val(hud,'hudScale')
        items = [card,plate(),ticker(),visible('policeLocationValue')[0]]
        current = [(x.width(),x.height(),(x.mapToScene(QPointF()).x()-rect.x())/scale,
                    (x.mapToScene(QPointF()).y()-rect.y())/scale) for x in items]
        if reference is None: reference = current
        check(f'{w}x{h} preserves design geometry', all(abs(a-b)<.01 for x,y in zip(current,reference) for a,b in zip(x,y)))
    win.setWidth(1920); win.setHeight(1080); QTest.qWait(30)
    hud.setProperty('videoRect',QRectF(0,0,1920,1080))
    more = copy.deepcopy(base)
    more['deployments'].append(dict(unit='特警',stage='en_route',updatedAt=98))
    apply(more,short)
    check('a third support unit wraps and increases card height',
          len(visible('policeDeploymentChip')) == 3 and card.height() > short_height)
    apply(dict(visual=dict(state='regained',updatedAt=99)),short)
    check('removing optional intelligence shrinks both card dimensions',
          card.width() < short_card and card.height() < short_height)
    apply(dict(threat=dict(label='可能持械',certainty='suspected',updatedAt=99)),short)
    check('armed-only information remains visible without inventing outfit rows',
          bool(visible('policeAppearanceHeading')) and bool(visible('policeThreatChip'))
          and not visible('policeAppearanceRow') and not visible('policeSupportSection'))
    # Each language remains unwrapped; bilingual puts smaller English below Chinese.
    bilingual = dict(short,identity='two-language-rows',text='注意\n前方路口。',sourceText='Watch the junction.\nKeep clear of traffic.')
    apply(base,bilingual)
    chinese_height = plate().height()
    hud.setProperty('showSourceText',True)
    QTest.qWait(100)
    text_line = ticker().findChild(QObject,'policeCaptionPrimaryLine')
    source = visible('policeCaptionSourceTicker')[0]
    source_line = source.findChild(QObject,'policeCaptionSourceLine')
    check('bilingual renders Chinese above English, each on one unwrapped line',
          val(text_line,'lineCount') == val(source_line,'lineCount') == 1
          and plate().height() > chinese_height
          and ticker().y()+ticker().height() < source.y()
          and val(ticker(),'text') == '注意 前方路口。'
          and val(source,'text') == 'Watch the junction. Keep clear of traffic.')
    # The i18UI medium radio size keeps both lines in the same text column.
    check('English is smaller than Chinese and shares the text column',
          val(source,'font').pixelSize() == 19 < val(ticker(),'font').pixelSize() == 24
          and source.width() == ticker().width() and source.x() == ticker().x())
    chinese_font, english_font = (QFontInfo(val(line, 'font')) for line in (text_line, source_line))
    check('Chinese is medium white at full width; English stays smaller and regular',
          chinese_font.family() == 'Source Han Sans SC' and val(text_line,'font').weight() == 500 and chinese_font.weight() == 500
          and val(text_line,'color').name() == '#fafafa' and val(ticker(),'xStretch') == 1
          and 'spoqa' in english_font.family().lower() and val(source_line,'font').weight() == 400)
    for role in ('officer','dispatcher'):
        apply(base,dict(bilingual,speakerRole=role))
        badge = visible('policeCaptionBadge')[0]
        icon = visible('policeCaptionSpeakerIcon')[0]
        identity = visible('policeCaptionIdentityLayer')[0]
        body = visible('policeCaptionBodyLayer')[0]
        check(role+' speaker is centered beside both lines of bilingual speech',
              abs(badge.mapToScene(QPointF(badge.width(),0)).x()-identity.mapToScene(QPointF(identity.width(),0)).x()) <= .5
              and abs(icon.mapToScene(QPointF(0,icon.height()/2)).y()-badge.mapToScene(QPointF(0,badge.height()/2)).y()) <= .5
              and abs(badge.mapToScene(QPointF(0,badge.height()/2)).y()
                      -body.mapToScene(QPointF(0,body.height()/2)).y()) <= .5)
    apply(base,dict(long,identity='long-two-language-rows',sourceText='All units, maintain observation and proceed to nearby junctions to assist the search. '*3))
    hud.setProperty('reducedMotion',False)
    QTest.qWait(1600)
    source = visible('policeCaptionSourceTicker')[0]
    before_zh,before_en = val(ticker(),'offset'),val(source,'offset')
    check('long bilingual captions scroll separately inside matching 620px bounds',
          plate().width() == 620 and before_zh > 0 and before_en > 0
          and ticker().width() == source.width())
    hud.setProperty('status',dict(visual=dict(state='regained',updatedAt=99)))
    QTest.qWait(100)
    check('upper card resizing preserves both bilingual scroll positions',
          val(ticker(),'offset') > before_zh and val(source,'offset') > before_en)
    hud.setProperty('reducedMotion',True)
    hud.setProperty('showSourceText',False)
    apply(base,dict(short,identity='minimum-caption',text='收到。'))
    check('very short radio can be narrower than the upper card',0 < plate().width() < card.width())
    for source in ('cctv','witness'):
        report = dict(visual=dict(state='reported',source=source,updatedAt=99))
        apply(report,short)
        check(source+' indirect report uses the common received-report headline',
              val(visible('policeVisualHeadline')[0],'text') == '接到报案'
              and val(hud,'status')['visual']['source'] == source)
    apply(dict(wantedStyle=dict(state='reported',updatedAt=99)),short)
    check('wanted-only reported fallback uses the same received-report wording',
          val(visible('policeVisualHeadline')[0],'text') == '接到报案')
    groups = {
        '空中单位在途': ('requested','ordered','authorized','dispatched','expected','en_route','arriving','deploying'),
        '空中单位已到场': ('on_scene',),
        '空中单位返航中': ('withdrawing','returning'),
        '空中单位已撤离': ('withdrawn',),
        '空中单位不可用': ('unavailable','refueling'),
    }
    for label, stages in groups.items():
        glyphs, tones = set(),set()
        for stage in stages:
            raw = dict(unit='空中单位',stage=stage,label='旧的详细标签'+stage,updatedAt=98)
            apply(dict(deployments=[raw]),short)
            chip = visible('policeDeploymentChip')[0]
            glyph = next(x for x in descendants(chip) if val(x,'text') and x.objectName() != 'policeDeploymentLabel')
            glyphs.add(val(glyph,'text'))
            tones.add((val(chip,'urgent'),val(chip,'mobilizing'),val(chip,'inactive')))
            check(stage+' uses its merged UI label while preserving native metadata',
                  val(visible('policeDeploymentLabel')[0],'text') == label
                  and val(hud,'status')['deployments'][0] == raw)
            check(stage+' only confirms arrival for an explicit on-scene report',val(chip,'urgent') == (stage == 'on_scene'))
        check(label+' uses one shared glyph and emphasis',len(glyphs) == len(tones) == 1)
    for stage,label in [('ordered','路障待部署'),('deploying','路障已设置'),('on_scene','路障已设置')]:
        item = dict(unit='路障',stage=stage,label='匝道路障已设置' if stage=='on_scene' else '路障部署指令',updatedAt=98)
        apply(dict(deployments=[item]),short)
        check(stage+' roadblock retains a clear deployment or set label',val(visible('policeDeploymentLabel')[0],'text') == label)
    apply(dict(deployments=[dict(unit='空中单位',stage='reported',updatedAt=98)]),short)
    check('unspecified support mention is subtitle-only',not visible('policeDeploymentChip') and val(hud,'supportNotice') is None)
    states = (
        ('reported', '#ffffff', True), ('responding', '#999999', False),
        ('pursuit', '#ffffff', False), ('visual_lost', '#ffffff', False),
        ('heat_known', '#ed2939', False), ('heat_unknown', '#ed2939', True),
        ('inactive', '#3b3b3b', False),
    )
    for state, tone, hollow in states:
        sample = copy.deepcopy(base)
        sample['wantedStyle'] = dict(state=state, updatedAt=99)
        apply(sample, short)
        badge = win.findChild(QObject,'policeStatusBadge')
        label = win.findChild(QObject,'policeStatusBadgeLabel')
        border = QQmlExpression(engine.rootContext(), badge, 'border.width').evaluate()[0]
        stroke = QQmlExpression(engine.rootContext(), badge, 'border.color').evaluate()[0]
        fill = val(badge,'color')
        check(state+' uses the old wanted-star colour and hollow/solid form',
              badge.isVisible() and (border, stroke.name()) == (1 if hollow else 0, tone)
              and (fill.alpha() == 0 if hollow else fill.alpha() == 255 and fill.name() == tone))
        check(state+' badge text contrasts with its fill',
              val(label,'color').name() == (tone if hollow else '#ffffff' if state == 'inactive' else '#0d0f14'))
        frame = win.findChild(QObject,'policeStatusOutline')
        check(state+' draws no detail-card outline', not frame.isVisible())
        caption_frame = win.findChild(QObject,'policeCaptionOutline')
        check(state+' leaves the radio plate without an outline',
              caption_frame is None or not caption_frame.isVisible() or val(caption_frame,'strokeColor').alphaF() == 0)
        win.grabWindow().save(str(args.out_dir/(state+'.png')))

    lost = dict(base, wantedStyle=dict(state='visual_lost', updatedAt=99))
    apply(lost, short)
    hud.setProperty('reducedMotion', False)
    pulse_colours = set()
    for _ in range(22):
        pulse_colours.add(val(badge, 'color').name())
        if {'#ffffff', '#cccccc', '#999999'} <= pulse_colours:
            break
        QTest.qWait(50)
    check('lost sight pulses through the old white-to-grey steps',
          {'#ffffff', '#cccccc', '#999999'} <= pulse_colours)
    hud.setProperty('reducedMotion', True)
    QTest.qWait(270)
    check('reduced motion holds the badge at white', val(badge, 'color').name() == '#ffffff'
          and not val(win.findChild(QObject, 'wantedPulseTimer'), 'running'))
    apply(dict(base, wantedStyle=dict(state='inactive', updatedAt=99)), short)
    # The detail card idles out, while confirmed backend knowledge stays intact.
    hud.setProperty('currentTimeSec',200.)
    QTest.qWait(80)
    check('silence hides the detail card without erasing explicit wanted-style state',
          not val(hud,'hasAnyStatus') and val(hud,'status')['wantedStyle']['state'] == 'inactive')
    check('no QML warnings', not warnings)
    result = dict(success=True, checks=checks, count=len(checks), warnings=warnings,
                  status_max=300, caption_max=500, Windows_player_built=False)
    (args.out_dir/'result.json').write_text(json.dumps(result, ensure_ascii=False, indent=2)+'\n')
    print(json.dumps(result, ensure_ascii=False))
    win.close()


if __name__ == '__main__':
    main()
