#pragma once
#include "core/types.h"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Translation of player-visible text (devlog 069). The English text in the code is the key; a language file maps it to
// the translation (assets/lang/<code>.json, loaded by data/lang.h). Without a catalog everything stays English.
//
//   tr("Demolish")                    the hash is computed by the compiler, the lookup is one probe into a flat table
//   tr({"Load", "cargo"})             context, where one English word needs two translations: key "cargo|Load"
//   trn(n, "%d cart", "%d carts")     singular/plural; goes into fmt() (core/text_format.h). Languages with more than two
//                                     forms name their rule in the file, see PluralRule
//   trName(def.name)                  text known at run time only: names from the defs, enum names of the sim
//
// **Main thread only.** Neither the sim nor the AI threads call tr*: they return English names, the HUD translates
// where it shows them. The returned pointers stay valid until the next setCatalog(), which Game calls between frames.
namespace neuland {

namespace i18n {

constexpr u64 kHashSeed = 14695981039346656037ull;

constexpr u64 hashAppend(u64 h, std::string_view s) { // FNV-1a
    for (const char c : s) h = (h ^ static_cast<u8>(c)) * 1099511628211ull;
    return h;
}
// 0 marks a free slot in the table, so no key may have it.
constexpr u64 hashFinish(u64 h) { return h == 0 ? 1 : h; }
constexpr u64 hashKey(std::string_view key) { return hashFinish(hashAppend(kHashSeed, key)); }
// The same value as hashKey("context|text").
constexpr u64 hashKey(std::string_view text, std::string_view context) {
    return hashFinish(hashAppend(hashAppend(hashAppend(kHashSeed, context), "|"), text));
}

// Which form a number takes. Form 0 is the translation of the singular key, form 1 that of the plural key, forms 2 and 3
// are further texts for the plural key (a list in the language file, stored under "key#2", "key#3").
enum class PluralRule : u8 {
    OneOther,   // 1 | rest: English, German, Spanish, Italian, ... (default)
    ZeroOne,    // 0 and 1 | rest: French, Brazilian Portuguese
    None,       // a single form, the plural key: Turkish, Hungarian, ...
    EastSlavic, // 1, 21, 31 | 2-4, 22-24 | rest: Russian, Ukrainian, Serbian, Croatian
    Polish,     // 1 | 2-4, 22-24 | rest
    Czech,      // 1 | 2-4 | rest: Czech, Slovak
};

constexpr u32 pluralForm(PluralRule rule, i64 n) {
    const i64 a = n < 0 ? -n : n, d = a % 10, h = a % 100;
    const bool few = d >= 2 && d <= 4 && (h < 12 || h > 14);
    switch (rule) {
    case PluralRule::OneOther: return a == 1 ? 0 : 1;
    case PluralRule::ZeroOne: return a <= 1 ? 0 : 1;
    case PluralRule::None: return 1;
    case PluralRule::EastSlavic: return d == 1 && h != 11 ? 0 : few ? 1 : 2;
    case PluralRule::Polish: return a == 1 ? 0 : few ? 1 : 2;
    case PluralRule::Czech: return a == 1 ? 0 : a >= 2 && a <= 4 ? 1 : 2;
    }
    return 1;
}

// Open addressing in a power of two, at most half full; all texts in one block. Nothing allocates after build().
class Catalog {
public:
    // Key -> translation. Keys whose hash is already taken are skipped and reported in `collisions`.
    static Catalog build(const std::vector<std::pair<std::string, std::string>>& entries, std::vector<std::string>* collisions = nullptr);

    PluralRule plural = PluralRule::OneOther;

    bool empty() const { return slots_.empty(); }
    usize size() const { return size_; }
    const char* find(u64 hash) const { // nullptr if there is no such key
        if (slots_.empty()) return nullptr;
        for (usize i = static_cast<usize>(hash) & mask_;; i = (i + 1) & mask_) {
            const Slot& s = slots_[i];
            if (s.hash == hash) return text_.data() + s.offset;
            if (s.hash == 0) return nullptr;
        }
    }

private:
    struct Slot {
        u64 hash = 0;
        u32 offset = 0;
    };
    std::vector<Slot> slots_;
    std::string text_; // '\0' behind every entry
    usize mask_ = 0, size_ = 0;
};

namespace detail {
inline Catalog active;
const char* missing(const char* text, u64 hash); // logs each text once, returns it unchanged
} // namespace detail

void setCatalog(Catalog c);
inline const Catalog& catalog() { return detail::active; }

} // namespace i18n

struct TextKey {
    const char* text;
    u64 hash;
    consteval TextKey(const char* t) : text(t), hash(i18n::hashKey(t)) {}
    consteval TextKey(const char* t, const char* context) : text(t), hash(i18n::hashKey(t, context)) {}
};

inline const char* tr(TextKey k) {
    const i18n::Catalog& c = i18n::detail::active;
    if (c.empty()) return k.text;
    const char* t = c.find(k.hash);
    return t ? t : i18n::detail::missing(k.text, k.hash);
}

inline const char* trn(i64 n, TextKey one, TextKey many) {
    const i18n::Catalog& c = i18n::detail::active;
    if (c.empty()) return n == 1 ? one.text : many.text;
    const u32 form = i18n::pluralForm(c.plural, n);
    if (form == 0) return tr(one);
    if (form >= 2) // hashing goes on where the key ended: the same value as hashKey("key#2")
        if (const char* t = c.find(i18n::hashFinish(i18n::hashAppend(many.hash, form == 2 ? "#2" : "#3")))) return t;
    return tr(many);
}

// Returns its argument if there is no translation. Proper names (islands, a player's savegames) are meant to fall
// through here, so nothing is logged; tests/test_i18n.cpp checks that the names of the defs and the sim are complete.
inline const char* trName(const char* name) {
    const i18n::Catalog& c = i18n::detail::active;
    if (c.empty()) return name;
    const char* t = c.find(i18n::hashKey(name));
    return t ? t : name;
}
inline const char* trName(const std::string& name) { return trName(name.c_str()); }
const char* trName(std::string&&) = delete; // the result may point into the argument

} // namespace neuland
