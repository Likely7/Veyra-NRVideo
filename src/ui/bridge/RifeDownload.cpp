// SPDX-License-Identifier: GPL-3.0-only
#include "../QmlPlayerBridge_p.h"
#include "../TranslationAssets.h"
#include "veyra/gfx/RifeDmlBackend.h"

namespace veyra::ui {
namespace {
// Official Microsoft NuGet + AmusementClub vs-mlrt external-models packages.
// Extracted directly into userDataDirectory()/components/rife/ via bsdtar.
constexpr ModelFile ortFiles[]{
    {"onnxruntime.dll", "e7eedec6a6f26dc39dc948276a75ef6d2bee3fff944d874ceed0bbd3b97bff40", 17328152},
    {"onnxruntime_providers_shared.dll", "265c8daf29637cb259cac8be9f08f2cd45f3883f0f0e4949cbfddd5b4cbec3b6", 22040},
};
constexpr ModelFile dmlFiles[]{
    {"DirectML.dll", "9c9e6d822561c6c41b90e6994b3e8857cf1d66dbfb1e0c4c799c7c89b4e92da1", 18527776},
};
constexpr ModelFile rife426Files[]{
    {"rife_v4.26.onnx", "af25762dfec02a4bbb949decea63988b01fa56c46c0ff9dc66ac8e2f12cbb661", 22748049},
};
constexpr ModelFile rife422LiteFiles[]{
    {"rife_v4.22_lite.onnx", "2a1eca144923e6f5d9b10c07f8355883361ae378d67539e50bba1616effaa0cc", 19539632},
};
constexpr ModelSource rife426Fallbacks[]{
    {"https://gh-proxy.com/https://github.com/AmusementClub/vs-mlrt/releases/download/external-models/rife_v4.26.7z"},
};
constexpr ModelSource rife422LiteFallbacks[]{
    {"https://gh-proxy.com/https://github.com/AmusementClub/vs-mlrt/releases/download/external-models/rife_v4.22_lite.7z"},
};
constexpr ModelAsset rifeAssets[]{
    {
        .destination = "ort-1.24.4",
        .url = "https://api.nuget.org/v3-flatcontainer/microsoft.ml.onnxruntime.directml/1.24.4/microsoft.ml.onnxruntime.directml.1.24.4.nupkg",
        .bytes = 12458649,
        .sha256 = "57e9f11b73437bef7a309496135d4c1f96b1a8e9ddba60013fa27bfc1d788681",
        .members = ortFiles,
        .archivePrefix = "runtimes/win-x64/native/",
        .stripComponents = 3,
        .verifyExisting = true,
        .allowAdditionalFiles = true,
    },
    {
        .destination = "dml-1.15.4",
        .url = "https://api.nuget.org/v3-flatcontainer/microsoft.ai.directml/1.15.4/microsoft.ai.directml.1.15.4.nupkg",
        .bytes = 202292617,
        .sha256 = "4e7cb7ddce8cf837a7a75dc029209b520ca0101470fcdf275c1f49736a3615b9",
        .members = dmlFiles,
        .archivePrefix = "bin/x64-win/",
        .stripComponents = 2,
        .verifyExisting = true,
        .allowAdditionalFiles = true,
    },
    {
        .destination = "rife-v4.26",
        .url = "https://github.com/AmusementClub/vs-mlrt/releases/download/external-models/rife_v4.26.7z",
        .bytes = 19591599,
        .sha256 = "dfdabd84a2a3db773f87604b8cc255e94a6a72f13550d910ccd3b4ee2606cd4f",
        .members = rife426Files,
        .archivePrefix = "rife_v2/",
        .stripComponents = 1,
        .verifyExisting = true,
        .fallbacks = rife426Fallbacks,
        .allowAdditionalFiles = true,
    },
    {
        .destination = "rife-v4.22_lite",
        .url = "https://github.com/AmusementClub/vs-mlrt/releases/download/external-models/rife_v4.22_lite.7z",
        .bytes = 16745789,
        .sha256 = "e7c3872fd217663911f0b89a5940bdc314f5a061fd5fa8639fd1674d31d2f1cf",
        .members = rife422LiteFiles,
        .archivePrefix = "rife_v2/",
        .stripComponents = 1,
        .verifyExisting = true,
        .fallbacks = rife422LiteFallbacks,
        .allowAdditionalFiles = true,
    },
};
} // namespace

QVariantMap QmlPlayerBridge::rifeDownload() const {
    const auto* installer = impl_->rifeInstaller;
    if (!installer) return {};
    const qint64 total = std::max<qint64>(1, installer->totalBytes());
    return {
        {"active", installer->downloading()},
        {"percent", int(std::clamp<qint64>(installer->received() * 100 / total, 0, 100))},
        {"status", installer->status()},
    };
}

void QmlPlayerBridge::downloadRife() {
    (void)currentEffectCapabilities(true);
    const auto cap = effectCapabilities().value(QStringLiteral("rife")).toMap();
    if (cap.value("available").toBool()) {
        addEffect(QStringLiteral("rife-fg"));
        return;
    }
    if (!cap.value("downloadable").toBool()) {
        emit notice(cap.value("reason").toString(), true);
        return;
    }

    auto& installer = impl_->rifeInstaller;
    if (installer && installer->downloading()) return;
    if (installer) installer->deleteLater();
    installer = new ModelAssets(QString::fromStdWString(gfx::RifeDmlBackend::downloadRoot().wstring()),
        std::span(rifeAssets));
    installer->setParent(this);
    impl_->rifeInstallCancelled = false;
    const auto backend = settings().frameGenerationBackend;
    const auto enabled = fgEnabled();
    const auto mode = impl_->chain.mode;
    connect(installer, &ModelAssets::changed, this, [this, job = installer, backend, enabled, mode] {
        if (job != impl_->rifeInstaller) return;
        emit rifeDownloadChanged();
        if (job->downloading()) return;
        if (!job->installed()) {
            emit notice(QStringLiteral("RIFE · ") + job->status(), !impl_->rifeInstallCancelled);
            return;
        }
        (void)currentEffectCapabilities(true);
        emit effectCapabilitiesChanged();
        refreshComponentList();
        if (settings().frameGenerationBackend == backend && fgEnabled() == enabled && impl_->chain.mode == mode &&
            addEffect(QStringLiteral("rife-fg")) < 0) return;
        emit notice(tr("RIFE frame generation runtime and models are ready"), false);
    });
    installer->download();
}

void QmlPlayerBridge::cancelRifeDownload() {
    if (auto* installer = impl_->rifeInstaller; installer && installer->downloading()) {
        impl_->rifeInstallCancelled = true;
        installer->cancel();
    }
}
} // namespace veyra::ui
