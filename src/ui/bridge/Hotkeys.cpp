// QML bridge: enhancement hotkeys (preset cycle, FG/SR/NR toggles, compare).
// Every action goes through the existing setter and its validation; refusals
// keep the setter's own notice, and success is confirmed with a short notice
// (the toast overlay, which never reaches recordings, replay or the virtual camera).
#include "../QmlPlayerBridge_p.h"
#include "HotkeyCycle.h"

namespace veyra::ui {
namespace {
QString onOff(bool on) { return on ? QmlPlayerBridge::tr("已开启") : QmlPlayerBridge::tr("已关闭"); }
}

bool QmlPlayerBridge::cyclePreset(int step) {
    if (step == 0) return false;
    step = step > 0 ? 1 : -1;
    const auto& entries = impl_->facade.presets().entries();
    // Only presets for the current edit mode: applyPresetIndex refuses the others.
    std::vector<int> same;
    for (size_t i = 0; i < entries.size(); ++i)
        if (entries[i].kind == impl_->chain.mode) same.push_back(int(i));
    if (same.empty()) { emit notice(tr("没有可切换的预设"), false); return false; }
    const auto position = [&](const std::wstring& name) {
        for (size_t k = 0; k < same.size(); ++k)
            if (entries[size_t(same[k])].name == name) return int(k);
        return -1;
    };
    int anchor = -1;
    // A preset the engine refused on the last press in the same direction is
    // stepped past, not retried. The other direction starts from the live preset.
    const bool resume = !impl_->hotkeyFailedPreset.empty() && impl_->hotkeyFailedStep == step &&
                        impl_->hotkeyFailedAnchor == impl_->lastAppliedPresetName;
    if (resume) anchor = position(impl_->hotkeyFailedPreset);
    if (anchor < 0 && !impl_->lastAppliedPresetName.empty()) anchor = position(impl_->lastAppliedPresetName);
    if (anchor < 0) {
        const QString current = currentPresetName();
        for (size_t k = 0; k < same.size() && anchor < 0; ++k)
            if (utf8Of(entries[size_t(same[k])].name) == current) anchor = int(k);
    }
    const int target = hotkey::cycleTarget(int(same.size()), anchor, step);
    if (target < 0) return false;
    // The only preset of this mode is the live one: re-applying it would drop
    // tweaks and rebuild the graph without switching anything.
    if (target == anchor) {
        impl_->hotkeyFailedPreset.clear(); impl_->hotkeyFailedAnchor.clear();
        emit notice(tr("没有可切换的预设"), false);
        return false;
    }
    const std::wstring name = entries[size_t(same[size_t(target)])].name;  // the library may reload during apply
    const std::wstring anchorName = impl_->lastAppliedPresetName;
    // Stepping past refusals came all the way round to the live preset: every
    // other preset was refused, so re-applying (and undoing tweaks) is not a switch.
    if (resume && !anchorName.empty() && name == anchorName) {
        impl_->hotkeyFailedPreset.clear(); impl_->hotkeyFailedAnchor.clear();
        emit notice(tr("没有可切换的预设"), false);
        return false;
    }
    if (!applyPresetIndex(same[size_t(target)])) {
        impl_->hotkeyFailedPreset = name;
        impl_->hotkeyFailedAnchor = anchorName;
        impl_->hotkeyFailedStep = step;
        veyra::log::info("ui-hotkey", std::format("preset {} refused", step > 0 ? "next" : "prev"));
        return false;
    }
    impl_->hotkeyFailedPreset.clear(); impl_->hotkeyFailedAnchor.clear();
    veyra::log::info("ui-hotkey", std::format("preset {} index={}", step > 0 ? "next" : "prev", same[size_t(target)]));
    // Names the catalog knows (原画, 均衡…) show in the interface language; others as saved.
    emit notice(tr("预设：%1").arg(uiText(name)), false);
    return true;
}

bool QmlPlayerBridge::cycleFgMultiplier() {
    auto& chain = impl_->chain;
    const auto* node = chain.firstOf(engine::EffectType::FrameGeneration);
    if (!node) { emit notice(tr("请先添加补帧节点"), true); return false; }
    // setFgMultiplier would also switch FG on; the multiplier key only changes the rate.
    if (!node->enabled) { emit notice(tr("补帧未开启"), false); return false; }
    std::vector<int> choices;
    for (const auto& choice : fgMultiplierChoices()) choices.push_back(choice.toMap().value("id").toInt());
    const int current = int(chain.fgMultiplier);
    int from = current;
    const QString backend = fgBackendName();
    if (impl_->hotkeyFailedMultiplier != 0 && impl_->hotkeyFailedFrom == uint32_t(current) &&
        impl_->hotkeyFailedBackend == backend)
        from = int(impl_->hotkeyFailedMultiplier);
    const int next = hotkey::nextMultiplier(choices, from);
    if (next < 2) { emit notice(tr("补帧倍率超出当前后端范围"), true); return false; }
    if (next == current) {
        impl_->hotkeyFailedMultiplier = 0;
        if (choices.size() == 1) {
            emit notice(tr("补帧 %1X（当前后端上限）").arg(current), false);
            return true;
        }
        // Every other multiplier was refused for this chain: nothing changed.
        emit notice(tr("补帧 %1X").arg(current), false);
        return false;
    }
    setFgMultiplier(next);
    if (int(chain.fgMultiplier) != next) {
        // The setter (or the engine through revalidate) refused and said why.
        impl_->hotkeyFailedMultiplier = uint32_t(next); impl_->hotkeyFailedFrom = uint32_t(current);
        impl_->hotkeyFailedBackend = backend;
        veyra::log::info("ui-hotkey", std::format("fg multiplier {}->{} refused", current, next));
        return false;
    }
    impl_->hotkeyFailedMultiplier = 0;
    veyra::log::info("ui-hotkey", std::format("fg multiplier {}->{}", current, next));
    emit notice(fgRateNotice(next), false);
    return true;
}

bool QmlPlayerBridge::pickFgMultiplier(int multiplier) {
    auto& chain = impl_->chain;
    const auto* node = chain.firstOf(engine::EffectType::FrameGeneration);
    if (!node) { emit notice(tr("请先添加补帧节点"), true); return false; }
    // setFgMultiplier would also switch FG on; a multiplier pick only changes the rate.
    if (!node->enabled) { emit notice(tr("补帧未开启"), false); return false; }
    bool offered = false;
    for (const auto& choice : fgMultiplierChoices()) offered = offered || choice.toMap().value("id").toInt() == multiplier;
    if (!offered) { emit notice(tr("补帧倍率超出当前后端范围"), true); return false; }
    const int current = int(chain.fgMultiplier);
    if (multiplier == current) return true;
    setFgMultiplier(multiplier);
    if (int(chain.fgMultiplier) != multiplier) {
        // The setter (or the engine through revalidate) refused and said why.
        veyra::log::info("ui-fullscreen", std::format("bar fg multiplier {}->{} refused", current, multiplier));
        return false;
    }
    impl_->hotkeyFailedMultiplier = 0;  // an explicit pick starts the key's cycle afresh
    veyra::log::info("ui-fullscreen", std::format("bar fg multiplier {}->{}", current, multiplier));
    emit notice(fgRateNotice(multiplier), false);
    return true;
}

// What frame generation will actually do at multiplier m, for the confirmation.
QString QmlPlayerBridge::fgRateNotice(int multiplier) const {
    // Compare shows real frames only, so frame generation is paused while it is on.
    if (impl_->compareMode != 0) return tr("对比模式下补帧暂停（对比只能用真实帧），关闭对比后自动恢复");
    // The engine runs a still image at 1X whatever is requested.
    if (impl_->snapshot.image) return tr("补帧 %1X（图片来源不补帧）").arg(multiplier);
    return tr("补帧 %1X").arg(multiplier);
}

bool QmlPlayerBridge::toggleFgHotkey() {
    const bool was = fgEnabled();
    if (!was) {
        const auto cap = effectAvailability(QStringLiteral("frame-generation"));
        if (impl_->chain.firstOf(engine::EffectType::FrameGeneration) && !cap.value("available", true).toBool()) {
            emit notice(cap.value("reason").toString(), true); return false;
        }
    }
    setFgEnabled(!was);
    const bool now = fgEnabled();
    if (now == was) return false;  // the setter already explained
    veyra::log::info("ui-hotkey", std::format("fg {}", now ? "on" : "off"));
    emit notice(!now ? tr("补帧") + QStringLiteral(" · ") + onOff(false)
               : impl_->compareMode != 0 || impl_->snapshot.image ? fgRateNotice(fgMultiplier())
               : tr("补帧") + QStringLiteral(" · ") + onOff(true) + QStringLiteral(" · ") + QString::number(fgMultiplier()) + QStringLiteral("X"), false);
    return true;
}

bool QmlPlayerBridge::toggleSrHotkey() {
    const bool was = srEnabled();
    setSrEnabled(!was);
    const bool now = srEnabled();
    if (now == was) return false;
    veyra::log::info("ui-hotkey", std::format("sr {}", now ? "on" : "off"));
    emit notice(tr("超分") + QStringLiteral(" · ") + onOff(now), false);
    return true;
}

bool QmlPlayerBridge::toggleNrHotkey() {
    if (!impl_->chain.firstOf(engine::EffectType::NrEnhance)) { emit notice(tr("未添加 NR 层"), false); return false; }
    const bool was = nrAnyEnabled();
    if (!setAllNrEnabled(!was)) return false;
    const bool now = nrAnyEnabled();
    if (now == was) return false;
    veyra::log::info("ui-hotkey", std::format("nr {}", now ? "on" : "off"));
    emit notice(QStringLiteral("NR · ") + onOff(now), false);
    return true;
}

bool QmlPlayerBridge::toggleCompare() {
    const int target = impl_->compareMode == 0 ? impl_->lastCompareMode : 0;
    // Shown first on purpose: when frame generation is live, setCompareMode's
    // "FG paused" notice replaces it in the single toast slot.
    emit notice(tr("对比") + QStringLiteral(" · ") + (target == 1 ? tr("只看原画") : target == 2 ? tr("分屏") : tr("已关闭")), false);
    setCompareMode(target);
    veyra::log::info("ui-hotkey", std::format("compare {}", target));
    return impl_->compareMode == target;
}
}  // namespace veyra::ui
