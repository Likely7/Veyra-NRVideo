// RTX Video SR tier across a switch to DLSS SR, FSR, NIS or XeSS and back (issue 729): the
// production pages on the real bridge, without a source. Needs an RTX card; of the RTX families
// and the other algorithms it takes those this card and this package can run.
// usage: veyra_sr_tier_memory_tests <absolute scratch dir that does not exist>
#include "veyra/engine/EngineController.h"
#include "veyra/engine/EnhancementSettings.h"
#include "veyra/ui/QmlPlayerBridge.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <memory>

namespace {
using veyra::ui::QmlPlayerBridge;
int checks = 0, failures = 0;
void check(bool ok, const QString& label) {
    ++checks;
    if (!ok) ++failures;
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", label.toUtf8().constData());
}
QJsonObject readPrefs(const QString& profile) {
    QFile file(profile + "/qml-preferences.v1.json");
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject{};
}
bool writePrefs(const QString& profile, const QJsonObject& prefs) {
    QFile file(profile + "/qml-preferences.v1.json");
    const auto bytes = QJsonDocument(prefs).toJson();
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size();
}

struct Family { const char* id; int quality[5]; };  // by tier, 0 unused; streaming has medium and ultra only
constexpr Family kFamilies[] = {{"rtx", {0, 1, 2, 3, 4}}, {"rtx-hb", {0, 16, 17, 18, 19}},
                                {"rtx-st", {0, 21, 21, 23, 23}}, {"rtx-db", {0, 12, 13, 14, 15}}};
QStringList missing;  // families this card does not have

// The selects and the tier buttons of one SR pass, as the user reaches them.
struct Pass {
    QString name;
    std::function<void(const char*, const QString&)> pick;  // "algorithm" or "tier"
    std::function<int()> quality;
    bool deblur;                                            // the second pass does not offer it
};

struct Shell {
    QQmlEngine engine;
    std::unique_ptr<QObject> root;
    QQuickWindow* window = nullptr;
    explicit Shell(QmlPlayerBridge& bridge) {
        engine.addImportPath(QString::fromUtf8(VEYRA_QML_DIR));
        bridge.setInitialPage("pro");
        engine.rootContext()->setContextProperty("veyra", &bridge);
        QQmlComponent component(&engine, QUrl::fromLocalFile(QString::fromUtf8(VEYRA_QML_DIR) + "/Veyra/Main.qml"));
        root.reset(component.create());
        window = qobject_cast<QQuickWindow*>(root.get());
        if (!window) std::fprintf(stderr, "%s\n", component.errorString().toUtf8().constData());
    }
    static QQuickItem* find(QQuickItem* item, const QString& name) {
        if (item->objectName() == name) return item;
        for (auto* child : item->childItems()) if (auto* found = find(child, name)) return found;
        return nullptr;
    }
    void pick(const QString& name, const QString& id) {
        QQuickItem* item = nullptr;
        if (!QTest::qWaitFor([&] { return (item = find(window->contentItem(), name)) != nullptr; }, 5000) ||
            !QMetaObject::invokeMethod(item, "picked", Q_ARG(QString, id)))
            check(false, name + " is on the page");
    }
    void press(const QString& name) {
        auto* item = find(window->contentItem(), name);
        check(item && QMetaObject::invokeMethod(item, "clicked"), name + " is on the page");
    }
    void page(QmlPlayerBridge& bridge, const char* id) {
        bridge.setNodeMode(*id == 'n');
        QMetaObject::invokeMethod(root.get(), "goPage", Q_ARG(QVariant, QVariant(QString::fromLatin1(id))));
    }
    Pass pass(QmlPlayerBridge& bridge, const QString& page, bool second) {
        const QString algorithm = page + (second ? "-dual-sr-algorithm" : "-sr-backend");
        const QString tier = page + (second ? "-dual-sr-quality" : "-sr-quality");
        return {page + (second ? ", second pass" : ", base"),
                [this, algorithm, tier](const char* what, const QString& id) { pick(*what == 'a' ? algorithm : tier, id); },
                [&bridge, second] { return second ? bridge.dualSrQuality() : bridge.videoSrQuality(); }, !second};
    }
};

// Every family at every tier, to every other algorithm and back.
void roundTrips(const Pass& pass, const QList<int>& others) {
    for (const auto& family : kFamilies) {
        if (missing.contains(family.id) || (!pass.deblur && family.quality[1] == 12)) continue;
        for (int tier = 1; tier <= 4; ++tier) {
            if (family.quality[1] == 21 && tier % 2) continue;
            for (const int other : others) {
                pass.pick("algorithm", family.id);
                pass.pick("tier", QString::number(tier));
                const int before = pass.quality();
                pass.pick("algorithm", QString::number(other));
                const int away = pass.quality();
                pass.pick("algorithm", family.id);
                check(before == family.quality[tier] && away == other && pass.quality() == before,
                      QString("%1: %2 tier %3 -> %4 -> back: %5").arg(pass.name, family.id).arg(tier).arg(other).arg(pass.quality()));
            }
        }
    }
}

// Between RTX families: streaming has no low and high of its own and must not lose them.
void families(const Pass& pass, int other) {
    if (missing.contains("rtx-st")) return;
    const auto go = [&](std::initializer_list<const char*> steps) { for (const auto* s : steps) pass.pick(s[0] >= '0' && s[0] <= '9' ? "tier" : "algorithm", s); return pass.quality(); };
    const auto away = QString::number(other).toLatin1();
    check(go({"rtx", "3", "rtx-hb"}) == 18, pass.name + ": standard high -> high bitrate stays high");
    check(go({"rtx", "3", "rtx-st"}) == 23 && go({"rtx"}) == 3, pass.name + ": standard high -> streaming (ultra) -> standard high");
    check(go({"rtx", "1", "rtx-st"}) == 21 && go({"rtx-hb"}) == 16, pass.name + ": standard low -> streaming (medium) -> high bitrate low");
    go({"rtx", "3", "rtx-st"});
    pass.pick("algorithm", away);
    check(go({"rtx"}) == 3, pass.name + ": standard high -> streaming -> another algorithm -> standard high");
    check(go({"rtx", "1", "rtx-st", "4", "rtx"}) == 4, pass.name + ": a tier picked on streaming counts");
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    char disableUpdate[] = "--portable-update-probe";
    char* appArgs[] = {argv[0], argv[1], disableUpdate, nullptr};
    int appArgCount = 3;
    QApplication app(appArgCount, appArgs);
    const auto root = QString::fromLocal8Bit(argv[1]);
    if (!QDir::isAbsolutePath(root) || QDir(root).exists() || !QDir().mkpath(root + "/runtime")) return 2;
    // The menus look for this file only; nothing loads it while no source is open.
    QFile runtime(root + "/runtime/nvngx_vsr.dll");
    if (!runtime.open(QIODevice::WriteOnly)) return 2;
    runtime.close();
    qputenv("VEYRA_VFG_RUNTIME", QDir::toNativeSeparators(root + "/runtime").toLocal8Bit());

    const QString profile = root + "/profile", fresh = root + "/fresh";
    QDir().mkpath(profile); QDir().mkpath(fresh);
    auto engine = std::make_unique<veyra::engine::EngineController>();
    const auto open = [&](const QString& directory) {
        return std::make_unique<QmlPlayerBridge>(*engine, std::filesystem::path(directory.toStdWString()));
    };
    QList<int> others;
    {
        auto bridge = open(fresh);
        const auto caps = bridge->effectCapabilities();
        const auto runs = [&](int q) { return caps.value("sr" + QString::number(q)).toMap().value("available").toBool(); };
        for (const auto& family : kFamilies)
            if (!runs(family.quality[4])) { missing << family.id; std::printf("SKIP %s is not available here\n", family.id); }
        if (missing.contains("rtx") || missing.contains("rtx-hb")) return 77;
        for (const int q : {0, int(veyra::engine::kVideoSrFsr), int(veyra::engine::kVideoSrNis), int(veyra::engine::kVideoSrXess)})
            if (runs(q)) others << q; else std::printf("SKIP sr%d is not available here\n", q);
        if (others.isEmpty()) return 77;

        // A profile that never left the default tier behaves and saves as before.
        Shell shell(*bridge);
        if (!shell.window) return 2;
        const auto pass = shell.pass(*bridge, "list", false);
        pass.pick("algorithm", QString::number(others.first()));
        pass.pick("algorithm", "rtx");
        check(pass.quality() == 2, "a fresh profile starts RTX Video SR at medium");
    }
    const auto freshKeys = readPrefs(fresh).keys();
    check(!freshKeys.isEmpty() && freshKeys.filter("SrTier").isEmpty(), "and stores no tier");

    const auto away = QString::number(others.first());
    {
        auto bridge = open(profile);
        Shell shell(*bridge);
        if (!shell.window) return 2;
        bridge->setDualSrEnabled(true);
        const auto base = shell.pass(*bridge, "list", false), second = shell.pass(*bridge, "list", true);
        roundTrips(base, others);
        families(base, others.first());
        roundTrips(second, others);
        families(second, others.first());

        // The passes do not share a tier.
        base.pick("algorithm", "rtx"); base.pick("tier", "1");
        second.pick("algorithm", "rtx"); second.pick("tier", "4");
        base.pick("algorithm", away); second.pick("algorithm", away);
        base.pick("algorithm", "rtx"); second.pick("algorithm", "rtx");
        check(base.quality() == 1 && second.quality() == 4, "the base and the second pass keep a tier each");

        // The one-click buttons of the 4K notice switch the algorithm as well.
        base.pick("tier", "4"); base.pick("algorithm", away);
        if (!missing.contains("rtx-db")) {
            shell.press("list-sr-oneclick-deblur");
            check(base.quality() == 15, "one-click 1:1 deblur comes back at ultra");
            base.pick("algorithm", away);
        }
        shell.press("list-sr-oneclick-smart");
        check(base.quality() == 4 && bridge->smartSr(), "one-click smart SR comes back at ultra");

        // A preset brings its own tier, and that one is the last in use afterwards.
        base.pick("tier", "1");
        check(bridge->savePresetAs("low", veyra::engine::kPresetAllContent, false), "save a preset at low");
        base.pick("tier", "4");
        check(bridge->applyPresetIndex(int(bridge->presets().size()) - 1) && base.quality() == 1, "a preset applies its own tier");
        base.pick("algorithm", away); base.pick("algorithm", "rtx");
        check(base.quality() == 1, "the tier of an applied preset comes back");
        base.pick("tier", "4"); base.pick("algorithm", away);
        check(bridge->applyPresetIndex(int(bridge->presets().size()) - 1) && base.quality() == 1, "a preset is not overridden by the kept tier");

        // Streaming medium of a preset is medium, also right after standard low.
        if (!missing.contains("rtx-st")) {
            base.pick("algorithm", "rtx-st"); base.pick("tier", "2");
            check(bridge->savePresetAs("streaming", veyra::engine::kPresetAllContent, false), "save a preset on streaming");
            base.pick("algorithm", "rtx"); base.pick("tier", "1");
            check(bridge->applyPresetIndex(int(bridge->presets().size()) - 1) && base.quality() == 21, "it applies streaming medium");
            base.pick("algorithm", "rtx");
            check(base.quality() == 2, "a tier from before the preset does not come back");
        }

        // Node page.
        base.pick("algorithm", "rtx"); base.pick("tier", "4"); base.pick("algorithm", away);
        second.pick("algorithm", "rtx"); second.pick("tier", "3"); second.pick("algorithm", away);
        shell.page(*bridge, "node");
        bridge->addEffect("sr");
        bridge->setDualSrEnabled(true);
        const auto node = shell.pass(*bridge, "node", false);
        roundTrips(node, others);
        families(node, others.first());
        const auto nodeSecond = shell.pass(*bridge, "node", true);
        roundTrips(nodeSecond, others);

        // The list and the node chain have settings of their own, and a tier each.
        node.pick("algorithm", "rtx"); node.pick("tier", "1"); node.pick("algorithm", away);
        nodeSecond.pick("algorithm", "rtx"); nodeSecond.pick("tier", "1"); nodeSecond.pick("algorithm", away);
        shell.page(*bridge, "pro");
        base.pick("algorithm", "rtx"); second.pick("algorithm", "rtx");
        check(base.quality() == 4 && second.quality() == 3, "the node page leaves the tiers of the list alone");
        shell.page(*bridge, "node");
        node.pick("algorithm", "rtx"); nodeSecond.pick("algorithm", "rtx");
        check(node.quality() == 1 && nodeSecond.quality() == 1, "and keeps its own");
        shell.page(*bridge, "pro");

        base.pick("algorithm", "rtx-hb"); base.pick("tier", "4"); base.pick("algorithm", away);
        second.pick("algorithm", "rtx"); second.pick("tier", "3"); second.pick("algorithm", away);
    }
    {
        // Restart while another algorithm is selected.
        auto bridge = open(profile);
        Shell shell(*bridge);
        const auto base = shell.pass(*bridge, "list", false), second = shell.pass(*bridge, "list", true);
        check(base.quality() == others.first() && second.quality() == others.first(), "the other algorithm survives a restart");
        base.pick("algorithm", "rtx-hb"); second.pick("algorithm", "rtx");
        check(base.quality() == 19 && second.quality() == 3, "both tiers come back after a restart");
    }
    {
        // A profile of an earlier version: the session has the quality, the preferences no tier.
        auto prefs = readPrefs(profile);
        prefs.remove("rtxSrTier"); prefs.remove("rtxDualSrTier");
        check(writePrefs(profile, prefs), "make a profile of an earlier version");
        auto bridge = open(profile);
        Shell shell(*bridge);
        const auto base = shell.pass(*bridge, "list", false), second = shell.pass(*bridge, "list", true);
        check(base.quality() == 19 && second.quality() == 3, "its algorithms and tiers load as before");
        base.pick("algorithm", away); base.pick("algorithm", "rtx-hb");
        second.pick("algorithm", away); second.pick("algorithm", "rtx");
        check(base.quality() == 19 && second.quality() == 3, "and come back after a switch");
        base.pick("algorithm", away);
    }
    for (const auto& value : {QJsonValue(9), QJsonValue(-1), QJsonValue("high"), QJsonValue(QJsonObject{})}) {
        auto prefs = readPrefs(profile);
        prefs["rtxSrTier"] = value;
        check(writePrefs(profile, prefs), "damage the stored tier");
        auto bridge = open(profile);
        Shell shell(*bridge);
        const auto base = shell.pass(*bridge, "list", false);
        base.pick("algorithm", "rtx");
        check(base.quality() == 2, "a damaged tier means medium");
        base.pick("algorithm", away);
    }
    std::printf("%s sr tier memory checks=%d failures=%d\n", failures ? "FAIL" : "PASS", checks, failures);
    return failures ? 1 : 0;
}
