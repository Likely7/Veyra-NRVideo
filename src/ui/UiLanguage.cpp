#include "veyra/ui/UiLanguage.h"

namespace veyra::ui::i18n {

QString resolve(const QString&) {
    return QStringLiteral("en");
}

bool apply(const QString&) {
    return true;
}

QString current() {
    return QStringLiteral("en");
}

QString text(const QString& source) {
    return source;
}

QString text(const std::wstring& source) {
    return QString::fromWCharArray(source.data(), int(source.size()));
}

} // namespace veyra::ui::i18n
