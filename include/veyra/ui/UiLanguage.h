#pragma once
// CodyKoInABox Edition is English-only. qsTr() and tr() source strings are
// English, so the interface does not load i18n/catalog.json. The catalog stays
// in the tree as the map scripts/i18n/apply_english.py uses when Chinese source
// text shows up again.
#include <QString>
#include <string>

namespace veyra::ui::i18n {

// Ignored. This edition always runs in English.
QString resolve(const QString& preference);
// Does not install a translator. Returns true.
bool apply(const QString& code);
QString current();

// Status and error text used to be translated here. The source is English now.
QString text(const QString& source);
QString text(const std::wstring& source);

} // namespace veyra::ui::i18n
