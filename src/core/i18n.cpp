#include "core/i18n.h"

#include "core/log.h"

#include <unordered_set>

namespace neuland::i18n {

Catalog Catalog::build(const std::vector<std::pair<std::string, std::string>>& entries, std::vector<std::string>* collisions) {
    Catalog c;
    if (entries.empty()) return c;
    usize cap = 16, bytes = 0;
    while (cap < entries.size() * 2) cap *= 2;
    for (const auto& e : entries) bytes += e.second.size() + 1;
    c.slots_.resize(cap);
    c.mask_ = cap - 1;
    c.text_.reserve(bytes);
    for (const auto& [key, text] : entries) {
        const u64 h = hashKey(key);
        usize i = static_cast<usize>(h) & c.mask_;
        while (c.slots_[i].hash != 0 && c.slots_[i].hash != h) i = (i + 1) & c.mask_;
        if (c.slots_[i].hash == h) {
            if (collisions) collisions->push_back(key);
            continue;
        }
        c.slots_[i] = {h, static_cast<u32>(c.text_.size())};
        c.text_.append(text.c_str(), text.size() + 1);
        ++c.size_;
    }
    return c;
}

namespace {
std::unordered_set<u64>& reported() {
    static std::unordered_set<u64> set;
    return set;
}
} // namespace

void setCatalog(Catalog c) {
    detail::active = std::move(c);
    reported().clear();
}

const char* detail::missing(const char* text, u64 hash) {
    if (reported().insert(hash).second) log::warn("i18n: no translation for \"{}\"", text);
    return text;
}

} // namespace neuland::i18n
