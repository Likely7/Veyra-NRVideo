#pragma once

#include <QObject>
#include <QUrl>
#include <QVariantMap>
#include <memory>

namespace veyra::engine { struct RecordingHud; }

namespace veyra::ui {

// The recorder owns the frame clock. This scene supplies a reusable snapshot
// when the GameSub content changes; it never sees player chrome or video.
class RecordingHudRenderer final : public QObject {
public:
    RecordingHudRenderer(std::shared_ptr<engine::RecordingHud> mailbox, QUrl source);
    ~RecordingHudRenderer() override;
    void setState(const QVariantMap& state);

private:
    void tick();
    struct Impl;
    std::unique_ptr<Impl> d_;
};

} // namespace veyra::ui
