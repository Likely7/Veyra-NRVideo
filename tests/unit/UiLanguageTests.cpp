// English-only interface. apply() does not load a catalog.
#include "veyra/ui/UiLanguage.h"

#include <QCoreApplication>
#include <cstdio>
#include <string>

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
    expect(i18n::resolve(QStringLiteral("zh-CN")), QStringLiteral("en"), "preference ignored");
    expect(i18n::resolve(QStringLiteral("ja")), QStringLiteral("en"), "named language ignored");
    expect(i18n::resolve(QString()), QStringLiteral("en"), "empty preference");
    if (!i18n::apply(QStringLiteral("zh-TW"))) {
        std::printf("FAIL apply\n");
        return 1;
    }
    expect(i18n::current(), QStringLiteral("en"), "current stays English");
    expect(QCoreApplication::translate("Any", "Export finished"), QStringLiteral("Export finished"), "source text is English");
    expect(i18n::text(QStringLiteral("Export finished")), QStringLiteral("Export finished"), "text passthrough");
    expect(i18n::text(std::wstring(L"Capture card")), QStringLiteral("Capture card"), "wide passthrough");
    std::printf("ui i18n tests: %d failures\n", failures);
    return failures ? 1 : 0;
}
