// QML bridge: the local control API (docs/LOCAL_CAPTURE_CONTROL.md) beyond the
// capture routes. Every write goes through the bridge action a hotkey or the
// interface uses (Hotkeys.cpp, applyPresetIndex, setFgMultiplier, setCompareMode),
// so the API can never set what the interface would refuse. The server has
// already checked the body against the route's schema; this checks it against
// the application state (preset exists in this mode, multiplier offered).
//
// Like the capture routes, these act whatever the interface shows: an open
// dialog, crop editing or the Ctrl+L lock do not block them (documented).
#include "../QmlPlayerBridge_p.h"
#include "veyra/ui/PlaybackServer.h"

#include <QJsonArray>
#include <QJsonObject>

#include <format>
#include <string>
#include <vector>

namespace veyra::ui {
namespace {
QString onOff(bool on) { return on ? QmlPlayerBridge::tr("已开启") : QmlPlayerBridge::tr("已关闭"); }
}  // namespace

ControlReply QmlPlayerBridge::dispatchControlCommand(const ControlCommand& command) {
    using Result = CaptureControlResult;
    switch (command.action) {
    case ControlAction::Screenshot: return {dispatchLocalCaptureControl(CaptureControlAction::Screenshot), {}};
    case ControlAction::RecordStart: return {dispatchLocalCaptureControl(CaptureControlAction::RecordStart), {}};
    case ControlAction::RecordStop: return {dispatchLocalCaptureControl(CaptureControlAction::RecordStop), {}};
    case ControlAction::ReplaySave: return {dispatchLocalCaptureControl(CaptureControlAction::ReplaySave), {}};
    default: break;
    }
    // No source-opening gate, as with the hotkeys: the setters validate themselves.

    // The reply carries what the toast showed during this action, so a script can
    // print why something was refused: for a refusal the last error notice, else
    // the last notice. Notices are emitted synchronously on this thread.
    QString message, errorMessage;
    const auto heard = connect(this, &QmlPlayerBridge::notice, this, [&](const QString& text, bool isError) {
        message = text;
        if (isError) errorMessage = text;
    });
    const auto finish = [&](Result result) {
        disconnect(heard);
        const bool refusal = result == Result::Refused || result == Result::Invalid;
        return ControlReply{result, refusal && !errorMessage.isEmpty() ? errorMessage : message};
    };
    auto& chain = impl_->chain;
    switch (command.action) {
    case ControlAction::PresetSelect: {
        const auto& entries = impl_->facade.presets().entries();
        int index = -1;
        if (command.index >= 0) {
            if (size_t(command.index) < entries.size() && entries[size_t(command.index)].kind == chain.mode) index = command.index;
        } else {
            // The name as saved; failing that, the name the interface shows (均衡 → Balanced),
            // if exactly one preset of this mode shows it.
            for (size_t i = 0; i < entries.size() && index < 0; ++i)
                if (entries[i].kind == chain.mode && utf8Of(entries[i].name) == command.name) index = int(i);
            if (index < 0) {
                std::vector<int> shown;
                for (size_t i = 0; i < entries.size(); ++i)
                    if (entries[i].kind == chain.mode && uiText(entries[i].name) == command.name) shown.push_back(int(i));
                if (shown.size() == 1) index = shown.front();
            }
        }
        if (index < 0) { message = tr("当前模式下没有这个预设"); errorMessage.clear(); return finish(Result::Invalid); }
        // Selecting the live preset applies it again, as a click in the list does:
        // that resets what was changed since (audio offset, FG backend…).
        const std::wstring name = entries[size_t(index)].name;  // the library may reload during apply
        if (!applyPresetIndex(index)) return finish(Result::Refused);
        impl_->hotkeyFailedPreset.clear(); impl_->hotkeyFailedAnchor.clear();
        veyra::log::info("local-control", std::format("preset index={}", index));
        emit notice(tr("预设：%1").arg(uiText(name)), false);
        return finish(Result::Accepted);
    }
    case ControlAction::PresetNext:
    case ControlAction::PresetPrev:
        return finish(cyclePreset(command.action == ControlAction::PresetNext ? 1 : -1) ? Result::Accepted : Result::Refused);
    case ControlAction::FgSet:
        if (fgEnabled() == command.enabled) { message = tr("补帧") + QStringLiteral(" · ") + onOff(command.enabled); return finish(Result::Unchanged); }
        return finish(toggleFgHotkey() ? Result::Accepted : Result::Refused);
    case ControlAction::SrSet:
        if (srEnabled() == command.enabled) { message = tr("超分") + QStringLiteral(" · ") + onOff(command.enabled); return finish(Result::Unchanged); }
        return finish(toggleSrHotkey() ? Result::Accepted : Result::Refused);
    case ControlAction::NrSet:
        if (nrAnyEnabled() == command.enabled) { message = QStringLiteral("NR · ") + onOff(command.enabled); return finish(Result::Unchanged); }
        return finish(toggleNrHotkey() ? Result::Accepted : Result::Refused);
    case ControlAction::FgMultiplierSet: {
        // Choices start at 2X: 1 passes the schema and is refused here.
        bool offered = false;
        for (const auto& choice : fgMultiplierChoices()) offered |= choice.toMap().value("id").toInt() == command.value;
        if (!offered) { message = tr("当前补帧后端不提供 %1X").arg(command.value); return finish(Result::Invalid); }
        const auto* node = chain.firstOf(engine::EffectType::FrameGeneration);
        if (!node) { emit notice(tr("请先添加补帧节点"), true); return finish(Result::Refused); }
        // Like the multiplier hotkey: setting the rate never switches frame generation on.
        if (!node->enabled) { emit notice(tr("补帧未开启"), false); return finish(Result::Refused); }
        if (int(chain.fgMultiplier) == command.value) { message = fgRateNotice(command.value); return finish(Result::Unchanged); }
        const int before = int(chain.fgMultiplier);
        setFgMultiplier(command.value);
        if (int(chain.fgMultiplier) != command.value) return finish(Result::Refused);  // the setter said why
        impl_->hotkeyFailedMultiplier = 0;
        veyra::log::info("local-control", std::format("fg multiplier {}->{}", before, command.value));
        emit notice(fgRateNotice(command.value), false);
        return finish(Result::Accepted);
    }
    case ControlAction::FgMultiplierNext: {
        // True with no change: the backend offers a single multiplier.
        const auto before = chain.fgMultiplier;
        if (!cycleFgMultiplier()) return finish(Result::Refused);
        return finish(chain.fgMultiplier == before ? Result::Unchanged : Result::Accepted);
    }
    case ControlAction::CompareSet: {
        const int target = command.value;
        const QString label = tr("对比") + QStringLiteral(" · ") + (target == 1 ? tr("只看原画") : target == 2 ? tr("分屏") : tr("已关闭"));
        if (compareMode() == target) { message = label; return finish(Result::Unchanged); }
        // Shown first, as with the hotkey: setCompareMode's "FG paused" notice may follow.
        emit notice(label, false);
        setCompareMode(target);
        veyra::log::info("local-control", std::format("compare {}", target));
        return finish(compareMode() == target ? Result::Accepted : Result::Refused);
    }
    case ControlAction::CompareToggle:
        return finish(toggleCompare() ? Result::Accepted : Result::Refused);
    default:
        return finish(Result::Unavailable);
    }
}

QJsonObject QmlPlayerBridge::localControlPresets() const {
    const auto& entries = impl_->facade.presets().entries();
    QJsonArray items;
    // index: the position in the library for this run (it shifts when presets are
    // added or removed); name: as saved, the stable selector; label: as shown.
    for (size_t i = 0; i < entries.size(); ++i) {
        if (entries[i].kind != impl_->chain.mode) continue;
        items.append(QJsonObject{{"index", int(i)}, {"name", utf8Of(entries[i].name)}, {"label", uiText(entries[i].name)}});
    }
    const auto current = matchedPresetName();
    return {{"current", current.isEmpty() ? QJsonValue() : QJsonValue(current)},
            {"mode", impl_->chain.mode == engine::ChainMode::Node ? "node" : "list"},
            {"items", items}};
}
}  // namespace veyra::ui
