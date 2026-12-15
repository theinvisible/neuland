#pragma once
#include "core/i18n.h"

#include <span>
#include <string>
#include <string_view>
#include <vector>

// Language files: <code>.json = {"name": "Deutsch", "plural": "one-other", "texts": {"Demolish": "Abreißen", ...}}.
// The code is the file stem ("de", "pt_BR"). Two folders are searched: assets/lang (shipped) and lang/ in the user's
// data folder, where anybody can drop a file; there it also replaces a shipped language of the same code. A new file is
// a new language, nothing has to be rebuilt. English is always there: it is the text in the code.
// How to write one: assets/lang/README.md. An empty text counts as "not translated yet" and shows in English.
namespace neuland::data {

struct Language {
    std::string code; // "en", "de", "pt_BR"
    std::string name; // in the language itself
    std::string file; // empty for English
};

inline constexpr const char* kFallbackLanguage = "en";
inline constexpr const char* kPseudoLanguage = "pseudo"; // every known text in [brackets]: shows what is not translatable yet

// English first, then the files by code. Later folders win. Missing folders are fine, broken files are logged and left out.
std::vector<Language> listLanguages(std::span<const std::string> dirs);

// The language to show: `wanted` (setting or --lang) if it exists, otherwise the first match for the preferred locales
// of the system ("de_AT" -> "de_AT", then "de"), otherwise English.
const Language& pickLanguage(std::span<const Language> all, std::string_view wanted, std::span<const std::string> systemLocales);

// Reads a language file. Entries that cannot stand in for their key (other placeholders, no string, hash collision) are
// dropped and described in `problems`; false if the file is unusable as a whole.
bool loadCatalog(const std::string& file, i18n::Catalog& out, std::vector<std::string>* problems = nullptr, bool pseudo = false);

// For translators. The reference is a complete file (de.json, the tests keep it complete), so the program needs no list
// of its own texts.
struct LanguageReport {
    bool readable = false;
    usize total = 0, translated = 0;
    std::vector<std::string> missing;  // keys without a text
    std::vector<std::string> unknown;  // keys the game does not use (any more)
    std::vector<std::string> problems; // as in loadCatalog
};
LanguageReport checkLanguage(const std::string& file, const std::string& reference);
// Writes a file with all keys and empty texts. Never overwrites; false on any error.
bool writeLanguageTemplate(const std::string& file, const std::string& reference);

} // namespace neuland::data
