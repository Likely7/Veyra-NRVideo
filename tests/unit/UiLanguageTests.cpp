// Interface language runtime (UiLanguage.h) against the real catalog.
#include "veyra/ui/UiLanguage.h"

#include <QCoreApplication>
#include <QLocale>
#include <cstdio>

namespace {
int failures = 0;
void expect(const QString& got, const QString& want, const char* what) {
    if (got == want) return;
    ++failures;
    std::printf("FAIL %s\n  got:  %s\n  want: %s\n", what, got.toUtf8().constData(), want.toUtf8().constData());
}
} // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    using namespace veyra::ui;

    const struct { const char* code; const char* play; } languages[] = {
        {"es", "Reproducir"}, {"fr", "Lire"}, {"de", "Abspielen"},
        {"pt-BR", "Reproduzir"}, {"ru", "Воспроизвести"}, {"tr", "Oynat"},
        {"pl", "Odtwarzaj"}
    };
    for (const auto& language : languages) {
        const auto code = QString::fromLatin1(language.code);
        expect(i18n::resolve(code), code, "explicit language");
        if (!i18n::apply(code)) return 1;
        expect(QCoreApplication::translate("Player", "播放"), QString::fromUtf8(language.play), "localized playback action");
    }

    expect(i18n::resolve(QStringLiteral("ja")), QStringLiteral("ja"), "explicit choice kept");
    if (!i18n::apply(QStringLiteral("en"))) { std::printf("FAIL catalog did not load\n"); return 1; }

    // Exact entry, through Qt's own translate() as qsTr()/tr() use it.
    expect(QCoreApplication::translate("Any", "导出完成"), QStringLiteral("Export finished"), "exact via translator");
    // Disambiguated entry, and the plain one beside it.
    expect(QCoreApplication::translate("Any", "关闭", "off"), QStringLiteral("Off"), "disambiguation");
    expect(QCoreApplication::translate("Any", "关闭"), QStringLiteral("Close"), "plain entry next to a disambiguated one");
    // std::format message from the engine: slots carried across.
    expect(i18n::text(QStringLiteral("主机搜索发生错误（5），详情见日志；可手填 IP。")),
           QStringLiteral("Host search hit an error (5); details in the log. You can enter the IP by hand."), "format pattern");
    // A message built from pieces joined by "；".
    expect(i18n::text(QStringLiteral("HDR 视频自动使用 HEVC Main10 编码；视频导出完成")),
           QStringLiteral("HDR video automatically uses HEVC Main10; Video export finished"), "segments");
    // A capture format label with a technical tag at the end.
    expect(i18n::text(QStringLiteral("1920 x 1080 @ 120.00 fps · NV12 · 原生 · 低延迟 [format 16]")),
           QStringLiteral("1920 x 1080 @ 120.00 fps · NV12 · Native · low latency [format 16]"), "tagged segment");
    // The presentation status (VideoPresenter) joins its pieces with " · "; each is its own entry.
    expect(i18n::text(QStringLiteral("英伟达低延迟：关 · 显示同步：自动 · 不撕裂，也不等待垂直同步（延迟最低）")),
           QStringLiteral("NVIDIA Low Latency: Off · Display sync: auto · no tearing and no VSync wait (lowest latency)"), "presentation status pieces");
    expect(i18n::text(QStringLiteral("英伟达低延迟不可用，当前使用低排队（详见日志） · 输出上限：关闭 · 垂直同步：屏幕队列 1 帧，读帧前等待刷新 · 显示同步：垂直同步")),
           QStringLiteral("NVIDIA Low Latency unavailable; using low queue depth (see the log) · Output cap: off · VSync: 1-frame display queue, waits for refresh before reading a frame · Display sync: VSync"),
           "presentation fallback status pieces");
    // Engine-generated disconnect message and separately formatted detail.
    const auto disconnected = QStringLiteral("PlayStation 已结束或拒绝串流，请检查主机状态后重新连接。（终止码 12 / 错误 2012）");
    const auto disconnectedEn = QStringLiteral("PlayStation ended or rejected the stream. Please check the console status and reconnect. (exit code 12 / error 2012)");
    expect(i18n::text(disconnected), disconnectedEn, "composite PlayStation disconnect");
    expect(i18n::text(disconnected + QStringLiteral(" [HTTP 503]")), disconnectedEn + QStringLiteral(" [HTTP 503]"), "disconnect with technical tag");
    expect(i18n::text(QStringLiteral("图片已保存：D:/视频/我的片子.mkv")),
           QStringLiteral("Image saved: D:/视频/我的片子.mkv"), "unknown nested path preserved");
    expect(QCoreApplication::translate("QmlPlayerBridge", "GameSub 更新已下载，下次启动生效"),
           QStringLiteral("GameSub update downloaded. It will take effect on the next launch."), "GameSub header notice");
    expect(QCoreApplication::translate("QmlPlayerBridge", "VFG (CUDA 原版)"),
           QStringLiteral("VFG (Original CUDA)"), "VFG variant name");
    // Unknown text and paths come back unchanged.
    expect(i18n::text(QStringLiteral("D:/视频/我的片子.mkv")), QStringLiteral("D:/视频/我的片子.mkv"), "path untouched");

    expect(i18n::resolve(QStringLiteral("ko")), QStringLiteral("ko"), "explicit Korean choice kept");
    if (QLocale::system().language() == QLocale::Korean)
        expect(i18n::resolve(QStringLiteral("auto")), QStringLiteral("ko"), "Korean system language detected");
    if (!i18n::apply(QStringLiteral("ko"))) { std::printf("FAIL Korean catalog did not load\n"); return 1; }
    expect(i18n::current(), QStringLiteral("ko"), "Korean language active");
    expect(QCoreApplication::translate("Any", "导出完成"), QStringLiteral("내보내기 완료"), "Korean exact translation");
    expect(QCoreApplication::translate("Any", "关闭", "off"), QStringLiteral("끔"), "Korean off disambiguation");
    expect(QCoreApplication::translate("Any", "关闭"), QStringLiteral("닫기"), "Korean close disambiguation");
    expect(i18n::text(QStringLiteral("主机搜索发生错误（5），详情见日志；可手填 IP。")),
           QStringLiteral("호스트 검색 중 오류가 발생했습니다(5). 자세한 내용은 로그를 확인하세요. IP를 직접 입력할 수 있습니다."), "Korean format pattern");
    expect(i18n::text(QStringLiteral("HDR 视频自动使用 HEVC Main10 编码；视频导出完成")),
           QStringLiteral("HDR 동영상은 자동으로 HEVC Main10으로 인코딩됩니다; 동영상 내보내기 완료"), "Korean status pieces");
    expect(i18n::text(QStringLiteral("D:/视频/我的片子.mkv")), QStringLiteral("D:/视频/我的片子.mkv"), "Korean leaves unknown paths untouched");
    i18n::apply(QStringLiteral("en"));
    expect(QCoreApplication::translate("Any", "导出完成"), QStringLiteral("Export finished"), "switching back from Korean");

    i18n::apply(QStringLiteral("zh-CN"));
    expect(QCoreApplication::translate("Any", "导出完成"), QStringLiteral("导出完成"), "source language");
    expect(i18n::text(QStringLiteral("导出完成")), QStringLiteral("导出完成"), "source language text()");

    std::printf("ui i18n tests: %d failures\n", failures);
    return failures ? 1 : 0;
}
