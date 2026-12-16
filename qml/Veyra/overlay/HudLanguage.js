// SPDX-License-Identifier: GPL-3.0-only
.pragma library

// HUD messages are separate from the timed subtitle database.
const messages = {
    en: {now:"Now", radio:"Radio", podcast:"Podcast", npc:"Pedestrian", dispatcher:"Dispatch",
        officer:"Officer", air_dispatch:"Air support", military:"Military", air_unit:"Air unit",
        police:"Police radio", provisional:"Tentative", visual:"Visual pursuit", regained:"Visual regained",
        lost:"Visual lost", reported:"Incident reported", suspected:"Possible sighting", active:"Searching",
        ordered:"Search ordered", standdown:"Stand-down ordered", pending:"Awaiting {unit}",
        incoming:"{unit} en route", on_scene:"{unit} on scene", leaving:"{unit} leaving",
        withdrawn:"{unit} withdrawn", unavailable:"{unit} unavailable", deploying:"{unit} deploying",
        additional:"Additional {unit} requested", roadblock_pending:"Roadblock requested",
        roadblock_set:"Roadblock set", inactive:"Inactive", responding:"Responding",
        search_report:"Search report", location:"Known location", deployment_location:"Deployment site",
        swat:"SWAT", tactical:"Tactical unit", noose:"NOOSE", roadblock:"Roadblock", k9:"K-9",
        maritime:"Marine unit", coast_guard:"Coast Guard", tank:"Tank", support:"Support",
        witness:"Witness", cctv:"CCTV", tracker:"Tracker"},
    zh: {roadblock:"路障", support:"支援", radio:"电台", podcast:"播客", npc:"路人", dispatcher:"调度中心", officer:"警员",
        air_dispatch:"空中支援", military:"军方", air_unit:"空中单位", police:"警频",
        provisional:"暂定", visual:"目视追捕", regained:"重新目视", lost:"失去目视", reported:"接到报案",
        suspected:"疑似发现", active:"搜寻中", ordered:"已下达搜索指令", standdown:"已下达撤回指令",
        inactive:"未激活", responding:"正在响应", search_report:"搜索通报", location:"已知位置",
        deployment_location:"警力部署点"},
    ko: {now:"방금", radio:"라디오", podcast:"팟캐스트", npc:"행인", dispatcher:"상황실", officer:"경찰관",
        air_dispatch:"항공 지원", military:"군", air_unit:"항공대", police:"경찰 무전", provisional:"잠정",
        visual:"용의자 추적 중", regained:"용의자 재포착", lost:"용의자를 놓침", reported:"신고 접수",
        active:"수색 중", incoming:"{unit} 이동 중", on_scene:"{unit} 현장 도착", roadblock:"도로 차단",
        roadblock_pending:"도로 차단 요청", roadblock_set:"도로 차단 완료", support:"지원"},
    ja: {now:"たった今", radio:"ラジオ", podcast:"ポッドキャスト", npc:"通行人", dispatcher:"指令室", officer:"警察官",
        air_dispatch:"航空支援", military:"軍", air_unit:"航空隊", police:"警察無線", provisional:"暫定",
        visual:"容疑者を追跡中", regained:"容疑者を再確認", lost:"容疑者を見失った", reported:"通報を受理",
        active:"捜索中", incoming:"{unit}が移動中", on_scene:"{unit}が現場に到着", roadblock:"道路封鎖",
        roadblock_pending:"道路封鎖を要請", roadblock_set:"道路封鎖完了", support:"支援"},
    fa: {now:"اکنون", radio:"رادیو", podcast:"پادکست", npc:"عابر", dispatcher:"مرکز فرماندهی", officer:"افسر",
        air_dispatch:"پشتیبانی هوایی", military:"ارتش", air_unit:"واحد هوایی", police:"بی‌سیم پلیس",
        provisional:"موقت", visual:"تعقیب با دید مستقیم", regained:"هدف دوباره دیده شد", lost:"هدف از دید خارج شد",
        reported:"گزارش دریافت شد", active:"در حال جست‌وجو", incoming:"{unit} در راه است",
        on_scene:"{unit} در محل حاضر است", roadblock:"انسداد جاده", roadblock_pending:"درخواست انسداد جاده",
        roadblock_set:"جاده مسدود شد", support:"پشتیبانی"},
    ar: {now:"الآن", radio:"الراديو", podcast:"بودكاست", npc:"عابر", dispatcher:"غرفة العمليات", officer:"ضابط",
        air_dispatch:"دعم جوي", military:"الجيش", air_unit:"وحدة جوية", police:"لاسلكي الشرطة",
        provisional:"مؤقت", visual:"مطاردة مرئية", lost:"فُقد الاتصال البصري", active:"جارٍ البحث",
        incoming:"{unit} في الطريق", on_scene:"وصلت {unit} إلى الموقع", support:"الدعم"}
}
const units = {"警力":"police", "特警":"swat", "战术单位":"tactical", "国安局":"noose", "空中单位":"air_unit",
    "军方":"military", "军方增援":"military", "路障":"roadblock", "roadblocks":"roadblock", "警犬":"k9", "警犬单位":"k9",
    "水上单位":"maritime", "海岸警卫队":"coast_guard", "坦克":"tank", "坦克支援":"tank",
    "增援":"support"}
function base(locale) { return String(locale || "zh-Hans").split("-")[0].toLowerCase() }
function text(locale, key, params) {
    const message = (messages[base(locale)] || messages.en)[key] || messages.en[key] || ""
    return message.replace(/\{([a-z_]+)\}/g, (_, name) => String(params && params[name] || ""))
}
function unitId(item) { return item && (item.unitId || units[item.unit] || item.unit) || "support" }
// Resolve the UI locale, not the independently selected subtitle pack.
function cardFontLocale(locale) {
    const tag = String(locale || "zh-Hans").toLowerCase().replace(/_/g, "-")
    const language = base(tag)
    if (language !== "zh") return language
    if (/(?:^|-)hans(?:-|$)/.test(tag)) return "zh-Hans"
    if (/(?:^|-)(?:hk|mo)(?:-|$)/.test(tag)) return "zh-HK"
    if (/(?:^|-)(?:hant|tw)(?:-|$)/.test(tag)) return "zh-Hant"
    return "zh-Hans"
}
function hasHan(text) { return /[\u3400-\u9fff\uf900-\ufaff\u{20000}-\u{323af}]/u.test(String(text || "")) }
function hasKana(text) { return /[\u3041-\u3096\u30a1-\u30fa\uff66-\uff9d]/.test(String(text || "")) }
function hasHangul(text) { return /[\u1100-\u11ff\u3130-\u318f\ua960-\ua97f\uac00-\ud7ff]/.test(String(text || "")) }
// Han appears in Japanese and Korean too. Keep those runs on their own style.
function isChineseCaption(text, locale) {
    return hasHan(text) && base(locale) !== "ja" && !hasKana(text) && !hasHangul(text)
}
function isRtl(locale) { return ["ar","fa","ur","he"].indexOf(base(locale)) !== -1 }

function captionFamily(locale, arabicFont) {
    if (isRtl(locale) && arabicFont) return arabicFont
    return Qt.application.font.family
}

// Dynamic radio facts keep their original labels in the snapshot. Translate
// known terms by their stable English key; unfamiliar values use the original.
const factTerms = {
    "jacket": ["夾克","재킷","ジャケット"],
    "leather jacket": ["皮夾克","가죽 재킷","革ジャン"],
    "shirt": ["襯衫","셔츠","シャツ"],
    "patterned shirt": ["花紋襯衫","무늬 셔츠","柄シャツ"],
    "t-shirt": ["T恤","티셔츠","Tシャツ"],
    "hoodie": ["連帽衫","후드티","パーカー"],
    "sweater": ["毛衣","스웨터","セーター"],
    "tank top": ["背心","민소매","タンクトップ"],
    "coat": ["外套","코트","コート"],
    "pants": ["長褲","바지","ズボン"],
    "trousers": ["長褲","바지","ズボン"],
    "jeans": ["牛仔褲","청바지","ジーンズ"],
    "shorts": ["短褲","반바지","短パン"],
    "dress": ["連身裙","원피스","ワンピース"],
    "skirt": ["裙子","치마","スカート"],
    "hat": ["帽子","모자","帽子"],
    "cap": ["便帽","캡 모자","キャップ"],
    "helmet": ["頭盔","헬멧","ヘルメット"],
    "mask": ["面罩","마스크","マスク"],
    "sunglasses": ["太陽眼鏡","선글라스","サングラス"],
    "suit": ["西裝","정장","スーツ"],
    "black": ["黑色","검은색","黒"],
    "grey": ["灰色","회색","灰色"],
    "white": ["白色","흰색","白"],
    "silver": ["銀色","은색","銀色"],
    "blue": ["藍色","파란색","青"],
    "green": ["綠色","초록색","緑"],
    "red": ["紅色","빨간색","赤"],
    "orange": ["橙色","주황색","オレンジ"],
    "yellow": ["黃色","노란색","黄色"],
    "gold": ["金色","금색","金色"],
    "brown": ["棕色","갈색","茶色"],
    "beige": ["米色","베이지색","ベージュ"],
    "pink": ["粉色","분홍색","ピンク"],
    "purple": ["紫色","보라색","紫"],
    "multi-colored": ["多色","여러 색","多色"],
    "car": ["汽車","승용차","乗用車"],
    "sedan": ["轎車","세단","セダン"],
    "coupe": ["雙門轎車","쿠페","クーペ"],
    "sports car": ["跑車","스포츠카","スポーツカー"],
    "pickup truck": ["皮卡","픽업트럭","ピックアップトラック"],
    "truck": ["卡車","트럭","トラック"],
    "van": ["廂型車","밴","バン"],
    "suv": ["休旅車","SUV","SUV"],
    "motorcycle": ["機車","오토바이","バイク"],
    "bicycle": ["單車","자전거","自転車"],
    "aircraft": ["航空器","항공기","航空機"],
    "helicopter": ["直升機","헬리콥터","ヘリコプター"],
    "boat": ["船隻","보트","ボート"],
    "parachute": ["降落傘","낙하산","パラシュート"],
    "swimming": ["游泳","수영 중","遊泳中"],
    "train": ["列車","열차","列車"],
    "male": ["男性","남성","男性"],
    "female": ["女性","여성","女性"],
    "muscular": ["健壯","근육질","筋肉質"],
    "thin": ["偏瘦","마른 체형","やせ型"],
    "on foot": ["徒步","도보","徒歩"],
    "airborne": ["空中移動","공중 이동","空中を移動"],
    "vehicle": ["載具","차량","車両"],
    "unknown vehicle": ["未知載具","미확인 차량","車種不明"],
    "short hair": ["短髮","짧은 머리","短髪"],
    "long hair": ["長髮","긴 머리","長髪"],
    "parking lot": ["停車場","주차장","駐車場"],
    "alley": ["小巷","골목","路地"],
    "prison": ["監獄","교도소","刑務所"],
    "dye pack stains": ["染料包墨漬","염료 팩 얼룩","染料パックの染み"]
}
const legacyFactKeys = {
    "夹克":"jacket", "衬衫":"shirt", "花纹衬衫":"patterned shirt",
    "蓝色":"blue", "轿车":"sedan", "摩托车":"motorcycle",
    "徒步":"On foot", "载具":"Vehicle", "未知车辆":"Unknown vehicle",
    "短发":"Short hair", "长发":"Long hair", "肌肉发达":"Muscular",
    "可能为本地人":"Possibly a local", "染料包墨迹":"Dye pack stains",
    "拉丁裔女性":"Latina woman", "拉丁裔女性，约5英尺5英寸":"Latina woman, about 5 ft 5 in",
    "拉丁裔女性，略高于5英尺":"Latina woman, just over 5 ft", "拉丁裔女性，约5英尺3英寸":"Latina woman, about 5 ft 3 in",
    "佩戴大量珠宝":"Wearing a lot of jewelry", "白人男性":"White man", "白人男性，约6英尺":"White man, about 6 ft",
    "白人男性，略高于6英尺":"White man, just over 6 ft", "白人男性，高个":"Tall white man",
    "嫌犯车辆已损毁":"Suspect vehicle destroyed", "嫌犯车辆失去行驶能力":"Suspect vehicle disabled",
    "停车场":"Parking lot", "车道入口":"Driveway entrance", "小巷":"Alley", "监狱":"Prison", "水域":"Water",
    "支路":"Side road", "军事基地":"Military base", "Mile Zero 军事基地":"Mile Zero military base",
    "Mile Zero 航空站":"Mile Zero air station"
}
function factText(locale, label, original, key) {
    const tag = cardFontLocale(locale)
    const columns = {"zh-Hant":0, "zh-HK":0, ko:1, ja:2}
    const local = String(label || "")
    const english = String(original || key || legacyFactKeys[local] || "")
    if (tag === "zh-Hans" && local) return local
    const id = String(key || english).trim().toLowerCase().replace(/^an?\s+/, "")
    const term = Object.prototype.hasOwnProperty.call(factTerms, id) ? factTerms[id] : null
    if (term && columns[tag] !== undefined) return term[columns[tag]]
    return english || local
}
