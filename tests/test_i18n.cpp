// Translation (devlog 069): formatter, catalog, choice of the language, completeness of the language files.
#include "test_common.h"

#include "core/i18n.h"
#include "core/text_format.h"
#include "data/lang.h"

#include <nlohmann/json.hpp>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

using namespace neuland;
namespace fs = std::filesystem;

namespace {

const std::string kLangDir = std::string(NEULAND_SOURCE_DIR) + "/assets/lang";

// The tests share one process: whatever sets a catalog has to take it away again.
struct CatalogGuard {
    ~CatalogGuard() { i18n::setCatalog({}); }
};

struct TempDir {
    fs::path path = fs::temp_directory_path() / "neuland_lang_test";
    TempDir() { fs::remove_all(path); fs::create_directories(path); }
    ~TempDir() { std::error_code ec; fs::remove_all(path, ec); }
    std::string write(const std::string& name, const std::string& text) const {
        std::ofstream(path / name) << text;
        return (path / name).generic_string();
    }
};

template <class... A>
std::string viaPrintf(const char* f, A... a) {
    char buf[512];
    std::snprintf(buf, sizeof buf, f, a...);
    return buf;
}

std::string readText(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}

// Reads the string literal that starts at s[i] == '"'; i ends up behind it. Adjacent literals are not used for texts.
std::string literal(const std::string& s, usize& i) {
    std::string out;
    for (++i; i < s.size() && s[i] != '"'; ++i) {
        if (s[i] == '\\') ++i;
        out += s[i];
    }
    ++i;
    return out;
}

// Keys of all tr("..."), tr({"...", "context"}), trn(n, "...", "...") and TextKey("...") in a source file.
void collectKeys(const std::string& src, std::set<std::string>& keys) {
    for (const std::string call : {"tr(", "trn(", "TextKey("}) {
        for (usize at = src.find(call); at != std::string::npos; at = src.find(call, at + 1)) {
            if (at > 0 && (std::isalnum(static_cast<unsigned char>(src[at - 1])) || src[at - 1] == '_')) continue;
            usize i = at + call.size();
            if (call == "trn(") {
                i = src.find('"', i);
                keys.insert(literal(src, i));
                i = src.find('"', i);
                keys.insert(literal(src, i));
            } else if (src[i] == '"') {
                keys.insert(literal(src, i));
            } else if (src[i] == '{') {
                ++i;
                const std::string text = literal(src, i);
                i = src.find('"', i);
                keys.insert(literal(src, i) + "|" + text);
            }
        }
    }
}

// Every text the game can show: literals in the code plus names of the defs, the sim and the keys.
std::set<std::string> requiredKeys() {
    std::set<std::string> keys;
    for (const char* dir : {"/src/game", "/src/ui", "/src/platform"})
        for (const auto& e : fs::directory_iterator(std::string(NEULAND_SOURCE_DIR) + dir))
            if (e.is_regular_file()) collectKeys(readText(e.path()), keys);
    CHECK(keys.size() > 300); // the scan itself works

    data::Defs defs;
    REQUIRE(defs.load(std::string(NEULAND_SOURCE_DIR) + "/assets/defs"));
    for (const auto& g : defs.goods()) keys.insert(g.name);
    for (const auto& t : defs.population().tiers) keys.insert(t.name);
    for (const auto& s : defs.ships()) keys.insert(s.name);
    for (const auto& p : defs.ai().presets) keys.insert(p.name);
    for (const auto& b : defs.buildings()) {
        keys.insert(b.name);
        for (const auto& u : b.upgrades) keys.insert(u.name);
    }
    for (std::string c : defs.categories()) {
        c[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(c[0])));
        keys.insert(c);
    }
    for (const auto& e : fs::directory_iterator(std::string(NEULAND_SOURCE_DIR) + "/assets/defs"))
        if (e.path().filename().string().starts_with("islands")) { // every map of the menu
            data::Defs::MapInfo map;
            REQUIRE(data::Defs::peekMap(e.path().string(), map));
            keys.insert(map.name);
        }

    auto names = [&](auto nameOf) {
        for (int i = 0; i < 64; ++i)
            if (const std::string n = nameOf(i); n != "?" && n != "-" && n != "ok") keys.insert(n);
    };
    names([](int i) { return sim::placeErrorName(static_cast<sim::PlaceError>(i)); });
    names([](int i) { return sim::upgradeErrorName(static_cast<sim::UpgradeError>(i)); });
    names([](int i) { return sim::workStatusName(static_cast<sim::WorkStatus>(i)); });
    names([](int i) { return sim::shipStateName(static_cast<sim::ShipState>(i)); });
    names([](int i) { return data::loadErrorName(static_cast<data::LoadError>(i)); });
    std::istringstream route(readText(std::string(NEULAND_SOURCE_DIR) + "/src/sim/route.cpp")); // messages of validateRoute
    for (std::string line; std::getline(route, line);)
        if (line.find("return fail(") != std::string::npos)
            for (usize i = line.find('"'); i != std::string::npos; i = line.find('"', i)) keys.insert(literal(line, i));

    for (usize a = 0; a < keymap::kActionCount; ++a) keys.insert(keymap::actionLabel(static_cast<keymap::Action>(a)));
    for (u32 k = 1; k < 0x200; ++k)
        for (const u32 key : {k, k | 0x40000000u}) { // printable keys and SDL's scancode range
            const std::string n = keymap::keyName(key);
            const bool word = n.size() >= 3 && std::isalpha(static_cast<unsigned char>(n[0])) && std::isalpha(static_cast<unsigned char>(n[1]));
            if (word && !n.starts_with("Key ") && !n.starts_with("Alt") && n != "Tab" && n != "Esc") keys.insert(n);
        }
    return keys;
}

} // namespace

TEST_CASE("text_format: prints like printf") {
    for (const int v : {0, 1, -1, 42, -12345, 2147483647}) {
        for (const char* f : {"%d", "%5d|", "%-5d|", "%05d", "%+d", "% d", "a %d b"}) CHECK(fmt(f, v) == viaPrintf(f, v));
    }
    for (const double v : {0.0, -0.0, 0.05, 0.25, 1.5, -2.345, 1234567.891, 1e15}) {
        for (const char* f : {"%f", "%.0f", "%.1f", "%+.1f", "%8.2f|", "%-8.2f|", "%08.2f", "%+.2f"}) CHECK(fmt(f, v) == viaPrintf(f, v));
    }
    CHECK(fmt("%02llu:%02llu", u64{7}, u64{61}) == "07:61");
    CHECK(fmt("%016llx", u64{0xabcdef}) == "0000000000abcdef");
    CHECK(fmt("%X", 255u) == "FF");
    CHECK(fmt("%u %zu %lld", u8{200}, usize{3}, static_cast<long long>(-9223372036854775807ll - 1)) == "200 3 -9223372036854775808");
    CHECK(fmt("%s/%s/%s", "a", std::string("b"), std::string_view("c")) == "a/b/c");
    CHECK(fmt("%-4s|%4s|", "ab", "cd") == viaPrintf("%-4s|%4s|", "ab", "cd"));
    CHECK(fmt("%d %%", 50) == "50 %");
    CHECK(fmt("%s", std::string(1000, 'x')).size() == 1000); // the old helpers cut at 255
}

TEST_CASE("text_format: a wrong format string is ugly, never dangerous") {
    CHECK(fmt("%2$s has %1$d", 3, "Ann") == "Ann has 3"); // word order of another language
    CHECK(fmt("%d", "text") == "text");
    CHECK(fmt("%s", 7) == "7");
    CHECK(fmt("%.1f", 7) == "7.0");
    CHECK(fmt("%d", 2.6) == "3");
    CHECK(fmt("%d %d", 1) == "1 ?");
    CHECK(fmt("%9$d", 1) == "?");
    CHECK(fmt("100 %") == "100 %");
    CHECK(fmt("%n %p %", 1) == "%n %p %");
    CHECK(fmt("%s", static_cast<const char*>(nullptr)) == "(null)");
    CHECK(fmt("%999999999d", 1).size() == 999);

    CHECK(formatSignature("%d of %s") == "ds");
    CHECK(formatSignature("%2$s: %1$u") == "ds");
    CHECK(formatSignature("%d %%") == "d");
    CHECK(formatSignature("%.1f") == formatSignature("%+.2f"));
    CHECK(formatSignature("%d") != formatSignature("%s"));
    CHECK(formatSignature("%2$s") == "-s");
}

TEST_CASE("i18n: lookup, context, missing texts and plural forms") {
    CatalogGuard guard;
    CHECK(std::string(tr("Demolish")) == "Demolish"); // no catalog: English
    CHECK(std::string(trn(1, "%d cart", "%d carts")) == "%d cart");
    CHECK(std::string(trn(2, "%d cart", "%d carts")) == "%d carts");
    static_assert(i18n::hashKey("cargo|Load") == i18n::hashKey("Load", "cargo"));

    i18n::setCatalog(i18n::Catalog::build({{"Demolish", "Abreißen"}, {"Load", "Laden"}, {"cargo|Load", "Beladen"}, {"%d cart", "%d Karre"}, {"%d carts", "%d Karren"}}));
    CHECK(std::string(tr("Demolish")) == "Abreißen");
    CHECK(std::string(tr("Load")) == "Laden");
    CHECK(std::string(tr({"Load", "cargo"})) == "Beladen");
    CHECK(std::string(tr("not there")) == "not there");
    CHECK(std::string(trName("Demolish")) == "Abreißen");
    const std::string island = "Nordland";
    CHECK(trName(island) == island.c_str()); // the very same pointer, proper names pass through
    CHECK(fmt(trn(1, "%d cart", "%d carts"), 1) == "1 Karre");
    CHECK(fmt(trn(5, "%d cart", "%d carts"), 5) == "5 Karren");

    i18n::Catalog pl = i18n::Catalog::build({{"%d cart", "%d wóz"}, {"%d carts", "%d wozy"}, {"%d carts#2", "%d wozów"}});
    pl.plural = i18n::PluralRule::Polish;
    i18n::setCatalog(std::move(pl));
    auto carts = [](int n) { return fmt(trn(n, "%d cart", "%d carts"), n); };
    CHECK(carts(1) == "1 wóz");
    CHECK(carts(3) == "3 wozy");
    CHECK(carts(5) == "5 wozów");
    CHECK(carts(12) == "12 wozów");
    CHECK(carts(22) == "22 wozy");
    CHECK(i18n::pluralForm(i18n::PluralRule::EastSlavic, 21) == 0);
    CHECK(i18n::pluralForm(i18n::PluralRule::EastSlavic, 11) == 2);
    CHECK(i18n::pluralForm(i18n::PluralRule::ZeroOne, 0) == 0);
    CHECK(i18n::pluralForm(i18n::PluralRule::Czech, 22) == 2);

    // Many keys: everything is found, also with collisions inside the table.
    std::vector<std::pair<std::string, std::string>> many;
    for (int i = 0; i < 5000; ++i) many.emplace_back("key " + std::to_string(i), "text " + std::to_string(i));
    const i18n::Catalog big = i18n::Catalog::build(many);
    CHECK(big.size() == many.size());
    for (const auto& [k, v] : many) REQUIRE(std::string(big.find(i18n::hashKey(k))) == v);
    CHECK(big.find(i18n::hashKey("key 5000")) == nullptr);
}

TEST_CASE("lang: the system decides unless the player did, English is the fallback") {
    const std::vector<data::Language> all = {{"en", "English", {}}, {"de", "Deutsch", "de.json"}, {"pt", "Português", "pt.json"}, {"pt_BR", "Português (Brasil)", "pt_BR.json"}};
    const std::vector<std::string> austria = {"de_AT", "en_US"}, brazil = {"pt_BR"}, japan = {"ja_JP"}, mixed = {"ja_JP", "de"};
    CHECK(data::pickLanguage(all, "", austria).code == "de");
    CHECK(data::pickLanguage(all, "", brazil).code == "pt_BR");
    CHECK(data::pickLanguage(all, "", japan).code == "en");
    CHECK(data::pickLanguage(all, "", mixed).code == "de");
    CHECK(data::pickLanguage(all, "", {}).code == "en");
    CHECK(data::pickLanguage(all, "en", austria).code == "en");
    CHECK(data::pickLanguage(all, "PT-br", austria).code == "pt_BR");
    CHECK(data::pickLanguage(all, "xx", austria).code == "de"); // file is gone: as if nothing was chosen
    CHECK(data::pickLanguage({}, "de", austria).code == "en");
}

TEST_CASE("lang: files of the user extend and replace the shipped ones, bad entries are dropped") {
    TempDir shipped;
    const fs::path user = shipped.path / "user";
    fs::create_directories(user);
    shipped.write("de.json", R"({"name": "Deutsch", "texts": {"Build": "Bauen"}})");
    shipped.write("broken.json", "{");
    shipped.write("user/de.json", R"({"name": "Deutsch, eigen", "texts": {"Build": "Errichten"}})");
    shipped.write("user/fr.json", R"({"name": "Français", "plural": "zero-one", "texts": {
        "Build": "Construire", "Sell": "", "%d carts": ["%d chariots", "%d CHARIOTS"],
        "Storage %s": "Stock %d", "Route: %s": 5, "Orders: %u": []}})");
    shipped.write("user/en.json", R"({"name": "x", "texts": {}})"); // built in, cannot be replaced
    const std::vector<std::string> dirs = {shipped.path.generic_string(), user.generic_string(), "does/not/exist"};
    const auto all = data::listLanguages(dirs);
    REQUIRE(all.size() == 3);
    CHECK(all[0].code == "en");
    CHECK(all[0].file.empty());
    CHECK(all[1].name == "Deutsch, eigen");
    CHECK(all[2].name == "Français");

    i18n::Catalog c;
    std::vector<std::string> problems;
    REQUIRE(data::loadCatalog(all[2].file, c, &problems));
    CHECK(problems.size() == 3);
    CHECK(c.plural == i18n::PluralRule::ZeroOne);
    CHECK(c.size() == 3);
    CHECK(c.find(i18n::hashKey("Sell")) == nullptr); // empty = not translated yet
    CHECK(std::string(c.find(i18n::hashKey("%d carts#2"))) == "%d CHARIOTS");
    CHECK_FALSE(data::loadCatalog(shipped.path.generic_string() + "/broken.json", c));
    REQUIRE(data::loadCatalog(all[1].file, c, nullptr, true));
    CHECK(std::string(c.find(i18n::hashKey("Build"))) == "[Build]"); // --lang pseudo

    // What a translator does: new file, fill in a text, check.
    const std::string fresh = (user / "es.json").generic_string();
    REQUIRE(data::writeLanguageTemplate(fresh, kLangDir + "/de.json"));
    CHECK_FALSE(data::writeLanguageTemplate(fresh, kLangDir + "/de.json")); // never overwrites
    data::LanguageReport r = data::checkLanguage(fresh, kLangDir + "/de.json");
    CHECK(r.readable);
    CHECK(r.translated == 0);
    CHECK(r.missing.size() == r.total);
    CHECK(r.problems.empty());
    r = data::checkLanguage(all[2].file, kLangDir + "/de.json");
    CHECK(r.translated >= 1);
    CHECK(r.problems.size() == 3);
    CHECK(std::find(r.missing.begin(), r.missing.end(), "Sell") != r.missing.end());
}

TEST_CASE("lang: assets/lang covers every text of the game") {
    const std::set<std::string> required = requiredKeys();
    const auto de = nlohmann::json::parse(readText(kLangDir + "/de.json"));
    std::set<std::string> have;
    for (const auto& [k, v] : de["texts"].items()) have.insert(k);
    for (const std::string& k : required) CHECK_MESSAGE(have.count(k) == 1, "missing in de.json: \"" << k << "\"");
    for (const std::string& k : have) CHECK_MESSAGE(required.count(k) == 1, "in de.json, but not used by the game: \"" << k << "\"");

    const std::vector<std::string> dirs = {kLangDir};
    for (const data::Language& l : data::listLanguages(dirs)) { // contributed languages may be incomplete, not wrong
        if (l.file.empty()) continue;
        const data::LanguageReport r = data::checkLanguage(l.file, kLangDir + "/de.json");
        CHECK(r.readable);
        for (const std::string& p : r.problems) FAIL_CHECK(l.code << ": " << p);
        for (const std::string& k : r.unknown) FAIL_CHECK(l.code << ": unknown key \"" << k << "\"");
        if (l.code == "de") CHECK(r.missing.empty());
    }
}

TEST_CASE("lang: German looks as it did, keys keep their stored names") {
    CatalogGuard guard;
    i18n::Catalog c;
    REQUIRE(data::loadCatalog(kLangDir + "/de.json", c));
    i18n::setCatalog(std::move(c));
    data::Defs defs;
    REQUIRE(defs.load(std::string(NEULAND_SOURCE_DIR) + "/assets/defs"));
    const ui::InfoLines l = ui::buildingDatasheetLines(defs, static_cast<u16>(defs.buildingIndex("mill")));
    CHECK(l[0].text == "Mühle");
    CHECK(l[1].text == "2×2 Tiles");
    CHECK(l[2].text.starts_with("Kosten: "));
    CHECK(keymap::keyLabel(SDLK_SPACE) == "Leertaste");
    CHECK(keymap::keyLabel(0x430) == "Taste 1072");
    CHECK(keymap::keyName(SDLK_SPACE) == "Space"); // goes into settings.json, whatever the language

    keymap::Keymap km;
    keymap::fromJson(nlohmann::json::parse(R"({"pause": ["Pfeil hoch", "Rückschritt"], "help": ["Taste 1072"]})"), km); // an old file
    CHECK(km.at(0, keymap::Action::Pause) == SDLK_UP);
    CHECK(km.at(1, keymap::Action::Pause) == SDLK_BACKSPACE);
    CHECK(km.at(0, keymap::Action::Help) == 0x430);
    keymap::Keymap again;
    keymap::fromJson(keymap::toJson(km), again);
    CHECK(again.at(0, keymap::Action::Pause) == SDLK_UP);
    CHECK(again.at(0, keymap::Action::Help) == 0x430);
}

// Measurement for the devlog: sim_tests -ns -tc="i18n: cost*"
TEST_CASE("i18n: cost per call" * doctest::skip()) {
    CatalogGuard guard;
    i18n::Catalog c;
    REQUIRE(data::loadCatalog(kLangDir + "/de.json", c));
    constexpr int n = 20'000'000;
    const std::string name = "Sugar cane farm";
    auto measure = [&](const char* what, auto f) {
        u64 sum = 0;
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < n; ++i) sum += f(i);
        const std::chrono::duration<double, std::nano> d = std::chrono::steady_clock::now() - t0;
        MESSAGE(what << ": " << d.count() / n << " ns (" << sum % 10 << ")");
    };
    auto tr4 = [](int i) {
        const char* t = (i & 1) ? ((i & 2) ? tr("Demolish") : tr("Storage")) : ((i & 2) ? tr("Capacity %d per good") : tr("Close"));
        return static_cast<u64>(static_cast<unsigned char>(t[0]));
    };
    measure("tr, English", tr4);
    const auto t0 = std::chrono::steady_clock::now();
    REQUIRE(data::loadCatalog(kLangDir + "/de.json", c));
    MESSAGE("load de.json: " << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() << " ms");
    i18n::setCatalog(std::move(c));
    measure("tr, German", tr4);
    measure("trName, German", [&](int) { return static_cast<u64>(static_cast<unsigned char>(trName(name)[0])); });
    measure("fmt", [](int i) { return static_cast<u64>(fmt("Capacity %d per good, %.1f gold", i, 2.5).size()); });
    measure("snprintf + string", [](int i) {
        char buf[256];
        std::snprintf(buf, sizeof buf, "Capacity %d per good, %.1f gold", i, 2.5);
        return static_cast<u64>(std::string(buf).size());
    });
}
