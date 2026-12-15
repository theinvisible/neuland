#include "data/lang.h"

#include "core/log.h"
#include "core/text_format.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>

// Keeps the order of the file: a translator finds related texts next to each other, also in a template.
using json = nlohmann::ordered_json;

namespace neuland::data {

namespace {

bool readFile(const std::string& file, json& out) {
    std::ifstream f(file);
    if (!f) return false;
    out = json::parse(f, nullptr, false);
    return out.is_object() && out.contains("texts") && out["texts"].is_object();
}

// "de-AT" and "DE_at" mean the same language.
std::string normalized(std::string_view code) {
    std::string s(code);
    for (char& c : s) {
        if (c == '-') c = '_';
        else if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

const Language* match(std::span<const Language> all, std::string_view code) {
    std::string want = normalized(code);
    while (!want.empty()) {
        for (const Language& l : all)
            if (normalized(l.code) == want) return &l;
        const usize cut = want.find_last_of('_');
        want.resize(cut == std::string::npos ? 0 : cut);
    }
    return nullptr;
}

constexpr std::pair<const char*, i18n::PluralRule> kPluralRules[] = {
    {"one-other", i18n::PluralRule::OneOther}, {"zero-one", i18n::PluralRule::ZeroOne}, {"none", i18n::PluralRule::None},
    {"east-slavic", i18n::PluralRule::EastSlavic}, {"polish", i18n::PluralRule::Polish}, {"czech", i18n::PluralRule::Czech}};

bool isEmptyText(const json& v) { return v.is_string() && v.get_ref<const std::string&>().empty(); }

} // namespace

std::vector<Language> listLanguages(std::span<const std::string> dirs) {
    std::vector<Language> out;
    for (const std::string& dir : dirs) {
        std::error_code ec;
        for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
            if (e.path().extension() != ".json") continue;
            const std::string file = e.path().generic_string(), code = e.path().stem().string();
            if (code == kFallbackLanguage || code == kPseudoLanguage) {
                log::warn("lang: {} ignored, \"{}\" is built in", file, code);
                continue;
            }
            json j;
            if (!readFile(file, j)) {
                log::warn("lang: {} is not a language file", file);
                continue;
            }
            std::erase_if(out, [&](const Language& l) { return l.code == code; });
            out.push_back({code, j.contains("name") && j["name"].is_string() ? j["name"].get<std::string>() : code, file});
        }
    }
    std::sort(out.begin(), out.end(), [](const Language& a, const Language& b) { return a.code < b.code; });
    out.insert(out.begin(), Language{kFallbackLanguage, "English", {}});
    return out;
}

const Language& pickLanguage(std::span<const Language> all, std::string_view wanted, std::span<const std::string> systemLocales) {
    if (!wanted.empty())
        if (const Language* l = match(all, wanted)) return *l;
    for (const std::string& loc : systemLocales)
        if (const Language* l = match(all, loc)) return *l;
    static const Language english{kFallbackLanguage, "English", {}};
    const Language* l = match(all, kFallbackLanguage);
    return l ? *l : english;
}

bool loadCatalog(const std::string& file, i18n::Catalog& out, std::vector<std::string>* problems, bool pseudo) {
    json j;
    if (!readFile(file, j)) {
        log::error("lang: cannot read {}", file);
        return false;
    }
    auto problem = [&](const std::string& what) {
        log::warn("lang: {}: {}", file, what);
        if (problems) problems->push_back(what);
    };
    std::vector<std::pair<std::string, std::string>> entries;
    entries.reserve(j["texts"].size());
    auto add = [&](const std::string& key, const std::string& slot, const json& value) {
        if (!value.is_string()) return problem("\"" + key + "\" is not a string");
        std::string text = value.get<std::string>();
        if (text.empty()) return; // not translated yet
        if (formatSignature(key) != formatSignature(text))
            return problem("\"" + key + "\": the placeholders of \"" + text + "\" differ");
        if (pseudo) {
            const usize bar = key.find('|');
            text = "[" + (bar == std::string::npos ? key : key.substr(bar + 1)) + "]";
        }
        entries.emplace_back(slot, std::move(text));
    };
    for (const auto& [key, value] : j["texts"].items()) {
        if (!value.is_array()) add(key, key, value);
        else if (value.empty() || value.size() > 3) problem("\"" + key + "\": a list holds one to three plural forms");
        else
            for (usize k = 0; k < value.size(); ++k) add(key, k == 0 ? key : key + "#" + std::to_string(k + 1), value[k]);
    }
    i18n::PluralRule rule = i18n::PluralRule::OneOther;
    if (j.contains("plural")) {
        const std::string name = j["plural"].is_string() ? j["plural"].get<std::string>() : std::string();
        const auto* r = std::find_if(std::begin(kPluralRules), std::end(kPluralRules), [&](const auto& p) { return name == p.first; });
        if (r != std::end(kPluralRules)) rule = r->second;
        else problem("unknown plural rule \"" + name + "\"");
    }
    std::vector<std::string> collisions;
    out = i18n::Catalog::build(entries, &collisions);
    out.plural = rule;
    for (const std::string& k : collisions) problem("\"" + k + "\" has the same hash as another key");
    return true;
}

LanguageReport checkLanguage(const std::string& file, const std::string& reference) {
    LanguageReport r;
    json j, ref;
    i18n::Catalog unused;
    if (!readFile(reference, ref) || !readFile(file, j) || !loadCatalog(file, unused, &r.problems)) return r;
    r.readable = true;
    const json &texts = j["texts"], &all = ref["texts"];
    r.total = all.size();
    for (const auto& [key, value] : all.items()) {
        if (texts.contains(key) && !isEmptyText(texts[key])) ++r.translated;
        else r.missing.push_back(key);
    }
    for (const auto& [key, value] : texts.items())
        if (!all.contains(key)) r.unknown.push_back(key);
    return r;
}

bool writeLanguageTemplate(const std::string& file, const std::string& reference) {
    json ref;
    std::error_code ec;
    if (!readFile(reference, ref) || std::filesystem::exists(file, ec)) return false;
    json j = {{"name", std::filesystem::path(file).stem().string()}, {"plural", "one-other"}, {"texts", json::object()}};
    for (const auto& [key, value] : ref["texts"].items()) j["texts"][key] = "";
    std::filesystem::create_directories(std::filesystem::path(file).parent_path(), ec);
    std::ofstream f(file);
    f << j.dump(2) << '\n';
    return static_cast<bool>(f);
}

} // namespace neuland::data
