// SPDX-License-Identifier: GPL-3.0-or-later
//
// See tuning_classes.h. The idea and the table are ReSkate's (Extension/Trainer/trainer_classes.cpp); the search is ours.
// It copies a piece at a time right after asking whether it is still there, and rests longer than it works (at the lowest priority it never
// got a turn: the game's workers do not leave one).
// (Through a pipe, which cannot fault, it took the game down to 17 ticks a second for over 40 s: console 2026-12-31.)
//
// ponytail: not here: the flip speed curves and the flip landing limit (found by other shapes than a class's defaults).
#include <stddef.h>
#include <stdint.h>
extern "C" {
#include "core/memory.h"
#include "plugin/log.h"
unsigned long elapsed_ms(void);
extern volatile unsigned long g_transition_in_ms; // features/assets/load_screen_probe.c
void rs_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
}
#include "features/skater/tuning_classes.h"
#include "Extension/Trainer/trainer_classes.h"

#include <orbis/libkernel.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstring>
#include <mutex>
#include <vector>

namespace {
using namespace dingosdk::trainer;
constexpr std::size_t kMaxCopies = 12; // found more often than this, it is not told apart from chance
constexpr std::size_t kStep = 1 << 20, kSpan = 4096;
alignas(16) unsigned char g_buffer[kStep + kSpan];

struct Slot {
    std::uint16_t at;
    int field;    // in class_fields, -1: a number that only tells the copy
    double stock; // doubles: a row of floats here would itself look like a copy
};
struct Pattern {
    std::string name;
    std::vector<Slot> slots;
    std::size_t anchor;
    std::vector<uint64_t> copies;
};
std::vector<Pattern> g_patterns; // fixed once made
std::vector<double> g_want, g_written;
bool g_changed;

std::mutex g_lock; // g_fresh
std::vector<std::vector<uint64_t>> g_fresh;
std::atomic<bool> g_searching{false}, g_done{false};

uint32_t bits(double v) {
    const float f = static_cast<float>(v);
    uint32_t w;
    std::memcpy(&w, &f, 4);
    return w;
}
int field_of(const char *key, const char *name) {
    for (const auto &c : class_specs)
        if (!std::strcmp(c.key, key))
            for (int i = 0; i < c.count; ++i)
                if (!std::strcmp(class_fields[c.first + i].name, name)) return c.first + i;
    return -1;
}
void make_patterns() {
    for (const auto &f : class_fields) g_want.push_back(f.stock);
    g_written = g_want;
    // A class's own layout, and its numbers alone in eight-byte slots.
    for (const auto &c : class_specs)
        for (const bool wide : {false, true}) {
            Pattern p{std::string(c.key) + (wide ? " (slots)" : ""), {}, c.anchor, {}};
            for (int i = 0; i < c.count; ++i) {
                const auto &f = class_fields[c.first + i];
                p.slots.push_back({static_cast<std::uint16_t>(wide ? i * 8 : f.offset), c.first + i, f.stock});
            }
            g_patterns.push_back(std::move(p));
        }
    // The native code's packed copy of the push speeds, filled when a skater spawns (ReSkate's `mirrors`).
    const auto push = [](const char *name) { return field_of("push", name); };
    g_patterns.push_back({"push (native)",
                          {{0, -1, 0.25}, {4, -1, 0.85}, {12, -1, 1.5}, {16, -1, 0.7},
                           {20, push("MaxPushSpeedLight"), 4.0}, {24, push("MaxPushSpeedMedium"), 8.5}, {28, push("MaxPushSpeedStrong"), 9.5},
                           {32, push("LongInputHoldTime_S"), 0.45}, {36, push("ShortInputHoldTime_S"), 0.15},
                           {40, push("MinMediumPushOverrideSpeed"), 7.2}, {44, push("ForwardToPushEngageHorsePushSpeed"), 12.0},
                           {48, -1, 0.9}, {56, -1, 6.25}},
                          9, {}});
}

// ---------------------------------------------------------------- the search, on its own thread

void scan(const unsigned char *buffer, uint64_t base, std::size_t have, const std::vector<bool> &filter, std::vector<std::vector<uint64_t>> &found) {
    for (std::size_t i = 0; i + 4 <= have; i += 4) {
        uint32_t word;
        std::memcpy(&word, buffer + i, 4);
        if (!word || !filter[(word * 0x9e3779b1u) >> 16]) continue;
        for (std::size_t n = 0; n < g_patterns.size(); ++n) {
            const auto &p = g_patterns[n];
            const auto &a = p.slots[p.anchor];
            if (bits(a.stock) != word || a.at > i || i - a.at >= kStep || found[n].size() > kMaxCopies) continue;
            const std::size_t start = i - a.at;
            const bool all = std::all_of(p.slots.begin(), p.slots.end(), [&](const Slot &s) {
                uint32_t v;
                if (start + s.at + 4 > have) return false;
                std::memcpy(&v, buffer + start + s.at, 4);
                return s.stock == 0 || v == bits(s.stock); // no default of its own: whatever the game put there
            });
            if (all) found[n].push_back(base + start);
        }
    }
}
void *search(void *) {
    const unsigned long began = elapsed_ms();
    std::size_t bytes = 0, rest = 0;
    unsigned long told = began;
    try {
        {
            auto *buffer = g_buffer;
            const auto own = reinterpret_cast<uint64_t>(g_buffer);
            std::vector<std::vector<uint64_t>> found(g_patterns.size());
            std::vector<bool> filter(65536);
            for (const auto &p : g_patterns) filter[(bits(p.slots[p.anchor].stock) * 0x9e3779b1u) >> 16] = true;
            for (uint64_t at = 0;;) {
                OrbisKernelVirtualQueryInfo info;
                std::memset(&info, 0, sizeof(info));
                if (sceKernelVirtualQuery(reinterpret_cast<const void *>(at), 1, &info, sizeof(info)) != 0) break;
                const auto start = reinterpret_cast<uint64_t>(info.unk01), end = reinterpret_cast<uint64_t>(info.unk02);
                if (end <= start || end <= at) break;
                at = end;
                // The CPU's own data: read and write and nothing for the GPU, ordinary cached memory (type 0), not the game's image.
                // Only the process's ordinary memory: a mapped device (neither of the three) is never read.
                if (!(info.isFlexibleMemory || info.isDirectMemory || info.isPooledMemory) || info.isStack || info.unk04 != 3 || info.unk05 != 0 || (start >= g_base && start < g_seg_end)) continue;
                for (uint64_t p = start; p < end; p += kStep) {
                    const auto got = static_cast<std::size_t>(std::min<uint64_t>(kStep + kSpan, end - p));
                    if (!readable(p, got, nullptr, nullptr)) break; // the game gave it back meanwhile
                    std::memcpy(buffer, reinterpret_cast<const void *>(p), got);
                    scan(buffer, p, got, filter, found);
                    bytes += std::min(got, kStep);
                    if ((rest += got) >= 2 * kStep) rest = 0, sceKernelUsleep(3000); // by size: most regions are 64 KiB
                    if (elapsed_ms() - told > 5000)
                        told = elapsed_ms(), rs_log("ProsperoSkate: tuning: class search: %zu MB, at 0x%lx of 0x%lx-0x%lx", bytes >> 20,
                                                    static_cast<unsigned long>(p), static_cast<unsigned long>(start), static_cast<unsigned long>(end));
                }
            }
            for (auto &f : found)
                f.erase(std::remove_if(f.begin(), f.end(), [&](uint64_t a) { return a >= own && a < own + kStep + kSpan; }), f.end());
            const std::lock_guard hold(g_lock);
            g_fresh = std::move(found);
        }
    } catch (const std::exception &e) {
        rs_log("ProsperoSkate: tuning: class search: %s", e.what());
    }
    rs_log("ProsperoSkate: [+%lu ms] tuning: class search: %zu MB in %lu ms", elapsed_ms(), bytes >> 20, elapsed_ms() - began);
    g_done.store(true, std::memory_order_release);
    return nullptr;
}

// ---------------------------------------------------------------- the game thread

// Brings a copy to what is wanted. False: it is someone else's memory now.
bool level(const Pattern &p, uint64_t copy, int &wrote) {
    const auto span = std::max_element(p.slots.begin(), p.slots.end(), [](const Slot &a, const Slot &b) { return a.at < b.at; })->at + 4u;
    if (!readable(copy, span, nullptr, nullptr)) return false;
    for (const auto &s : p.slots) {
        if (s.stock == 0) continue;
        const auto now = *reinterpret_cast<const volatile uint32_t *>(copy + s.at);
        const auto f = static_cast<std::size_t>(s.field);
        if (now != bits(s.stock) && (s.field < 0 || (now != bits(g_written[f]) && now != bits(g_want[f])))) return false;
    }
    for (const auto &s : p.slots) {
        if (s.field < 0) continue;
        const auto f = static_cast<std::size_t>(s.field);
        if (g_want[f] == s.stock && g_written[f] == s.stock) continue; // never touched
        auto *at = reinterpret_cast<volatile uint32_t *>(copy + s.at);
        if (*at != bits(g_want[f])) *at = bits(g_want[f]), ++wrote;
    }
    return true;
}
bool used(const Pattern &p) {
    return std::any_of(p.slots.begin(), p.slots.end(), [](const Slot &s) {
        // As the game holds them: the double 0.45 is not the float 0.45, and that alone made every start search.
        return s.field >= 0 && bits(g_want[static_cast<std::size_t>(s.field)]) != bits(s.stock);
    });
}
void take_fresh() {
    std::vector<std::vector<uint64_t>> fresh;
    {
        const std::lock_guard hold(g_lock);
        fresh.swap(g_fresh);
    }
    if (fresh.size() != g_patterns.size()) return;
    std::string text;
    for (std::size_t n = 0; n < fresh.size(); ++n) {
        auto &p = g_patterns[n];
        const bool many = fresh[n].size() > kMaxCopies;
        if (!many)
            for (const auto a : fresh[n])
                if (std::find(p.copies.begin(), p.copies.end(), a) == p.copies.end()) p.copies.push_back(a);
        if (many || !p.copies.empty()) text += (text.empty() ? "" : ", ") + p.name + " " + (many ? "too many" : std::to_string(p.copies.size()));
    }
    for (std::size_t at = 0; at < text.size() || !at; at += 150) // a log line is short
        rs_log("ProsperoSkate: tuning: classes found: %s", text.empty() ? "none" : text.substr(at, 150).c_str());
}
} // namespace

std::size_t tuning_class_fields() { return class_field_count; }
float tuning_class_stock(std::size_t field) { return class_fields[field].stock; }
std::string tuning_class_id(std::size_t field) {
    if (!std::strncmp(class_fields[field].name, "Code", 4)) return {}; // a script block's own words
    for (const auto &c : class_specs)
        if (field >= c.first && field < std::size_t{c.first} + c.count) {
            std::string id = std::string(c.key) + "." + class_fields[field].name;
            for (auto &ch : id) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            return id;
        }
    return {};
}
void tuning_class_want(std::size_t field, float value) {
    if (g_patterns.empty()) make_patterns();
    const double v = value;
    if (g_want[field] != v) g_want[field] = v, g_changed = true;
}
void tuning_class_tick(bool in_world, unsigned skaters) {
    static unsigned long s_next, s_search_at, s_wait = 20000, s_world;
    static unsigned s_skaters;
    static bool s_due;
    if (g_patterns.empty()) return;
    const unsigned long now = elapsed_ms();
    if (g_done.exchange(false, std::memory_order_acq_rel)) {
        take_fresh();
        g_searching.store(false, std::memory_order_release);
        g_changed = true;
    }
    if (!in_world) {
        for (auto &p : g_patterns) p.copies.clear();
        s_world = 0, s_wait = 20000, s_search_at = 0;
        return;
    }
    if (!s_world) s_world = now, s_due = true;
    if (!g_changed && now < s_next) return;
    s_next = now + 1000;
    int wrote = 0;
    bool any = false;
    for (auto &p : g_patterns) {
        const auto had = p.copies.size();
        p.copies.erase(std::remove_if(p.copies.begin(), p.copies.end(), [&](uint64_t a) { return !level(p, a, wrote); }), p.copies.end());
        if (!used(p)) continue;
        any = true;
        if (p.copies.size() < had) s_due = true;
    }
    if (g_changed) g_written = g_want;
    g_changed = false;
    if (wrote) rs_log("ProsperoSkate: [+%lu ms] tuning: %d class values written", now, wrote);
    if (skaters != s_skaters) s_skaters = skaters, s_due = true;
    // Not while the level loads: the one start that searched before the skater was there stayed on its loading screen (2026-12-31).
    const unsigned long picture = g_transition_in_ms;
    const bool loaded = (picture > s_world && now - picture >= 3000) || now - s_world > 120000;
    if (!any || !s_due || !loaded || now < s_search_at || g_searching.exchange(true)) return;
    s_due = false;
    s_search_at = now + s_wait, s_wait = std::min(s_wait * 2, 600000ul); // skaters that come and go do not keep it searching
    if (rs_thread_start(search, nullptr, 0x40000, "ProsperoSkateTuning") == 0) g_searching.store(false); // 1: started
}
