// SPDX-License-Identifier: GPL-3.0-or-later
//
// The physics tuning. The game keeps it in one asset (Gameplay/SkatePhysicsTuning) every skater's physics reads. The names,
// offsets and defaults of its values are a table made from the PS4 game's own data (src/modmerge/test/tuning_dump.cpp).
// Two sources change them: ReSkate's presets (tuning_presets.h, SANDBOX > TUNE) and an enabled mod's trainer.json, a player's saved
// trainer. The rules are ReSkate's (Extension/Trainer/trainer.cpp): a rule multiplies the game's own number or sets it, a
// graph's " x" scales its outputs, a linked value scales the graphs the game really reads.
// Nothing is written before the live asset holds the table's defaults, and the game's own numbers come back when all is off.
//
// The numbers outside that asset (on foot jump and run, push, wallies) are in tuning_classes.cpp; they are entries here too.
#include <cstddef>
#include <cstdint>
#include <stddef.h>
#include <stdint.h>
extern "C" {
#include "core/config.h"
#include "core/memory.h"
#include "runtime/client_tick.h"
unsigned long elapsed_ms(void);
void rs_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
}
#if !defined(PS4_VERSION_125) && !defined(PS4_VERSION_130) // the table is 1.29's
#include "build/ps4-1.29/addr.h"
#endif
#include "features/mods/enabled.h"
#include "features/skater/tuning.h"
#include "features/skater/tuning_classes.h"
#include "modmerge/vfs/io.h"
#include "../../../Launcher/src/json.h"
#include "features/skater/tuning_presets.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#if defined(ADDR_TUNING_ASSET)
namespace {
namespace tr = dingosdk::trainer;
enum Kind : unsigned char { kReal, kFlag, kInt8, kInt16, kInt32, kInt64, kCurve, kGraph, kClass };
struct Row {
    const char *id; // lower case, as the presets and trainer.json name it
    unsigned short offset;
    Kind kind;
    float stock; // a curve: its number of points
};
#include "build/ps4-1.29/tuning_table.inc"
constexpr std::size_t kRows = sizeof(kTable) / sizeof(kTable[0]), kAsset = 0x4580, kPoint = 0x1c;
#define TUNING_FILE "/data/ProsperoSkate/tuning.txt"

struct Entry {
    std::string id;
    unsigned short offset;              // kClass: the field's number
    Kind kind;
    bool detail = false, frozen = false;
    double stock = 0, value = 0;        // a graph or curve: a multiplier, stock 1
    std::vector<int> members, drives;   // a graph's outputs; what a linked value scales
    std::vector<float> points;          // a curve: the game's own outputs
};
std::vector<Entry> g_entries;
std::map<std::string, int, std::less<>> g_index;
unsigned char g_own[kAsset], g_want[kAsset];
uint64_t g_asset, g_type;
int g_code; // 0 not checked, 1 the known code, -1 another

std::mutex g_lock; // the preset choice and the status line
std::vector<std::string> g_active;
std::string g_status = "waiting for the skater";
std::atomic<unsigned> g_generation{1};
std::atomic<unsigned> g_skaters{0}; // counted up with each skater core not seen before
std::atomic<unsigned> g_refresh{0}; // counted up when the asset changed: each core copies it again
bool g_loaded;
constexpr float kJump = 0.73f; // the game's own jump.BaseJumpHeight
std::atomic<float> g_jump{kJump};

int size_of(Kind k) { return k == kReal || k == kInt32 ? 4 : k == kInt64 ? 8 : k == kInt16 ? 2 : 1; }
double number(const unsigned char *image, const Entry &e) {
    if (e.kind == kReal) {
        float v;
        std::memcpy(&v, image + e.offset, 4);
        return v;
    }
    int64_t v = 0;
    std::memcpy(&v, image + e.offset, static_cast<std::size_t>(size_of(e.kind)));
    return e.kind == kInt32 ? static_cast<double>(static_cast<int32_t>(v)) : static_cast<double>(v);
}
void put(unsigned char *image, const Entry &e, double value) {
    if (e.kind == kReal) {
        const float v = static_cast<float>(value);
        std::memcpy(image + e.offset, &v, 4);
        return;
    }
    const int64_t v = std::llround(value);
    std::memcpy(image + e.offset, &v, static_cast<std::size_t>(size_of(e.kind)));
}
void set_status(const std::string &text) {
    const std::lock_guard hold(g_lock);
    g_status = text;
}
bool words_match(std::string_view id, std::string_view pattern) { // trainer.cpp matches(): every word in, a '!' word out
    for (std::size_t at = 0; at < pattern.size();) {
        const auto end = std::min(pattern.find(' ', at), pattern.size());
        auto word = pattern.substr(at, end - at);
        at = end + 1;
        if (word.empty()) continue;
        const bool absent = word[0] == '!';
        if (absent) word.remove_prefix(1);
        if ((id.find(word) != id.npos) == absent) return false;
    }
    return true;
}

// The FloatCurve a pointer of the asset leads to: its points, when their number is the table's.
volatile float *curve_points(uint64_t asset, unsigned offset, std::size_t count) {
    uint64_t curve = 0, points = 0;
    std::memcpy(&curve, reinterpret_cast<const void *>(asset + offset), 8);
    curve &= ~4ull;
    if (curve < 0x10000 || !readable(curve, 0x28, nullptr, nullptr)) return nullptr;
    std::memcpy(&points, reinterpret_cast<const void *>(curve + 0x18), 8);
    if (points < 0x10000 || !readable(points - 4, 4 + count * kPoint, nullptr, nullptr)) return nullptr;
    if ((*reinterpret_cast<const volatile uint32_t *>(points - 4) & 0x7fffffff) != count) return nullptr;
    return reinterpret_cast<volatile float *>(points);
}

void build() {
    g_entries.reserve(kRows + 200);
    const auto add = [](Entry e) {
        g_index.emplace(e.id, static_cast<int>(g_entries.size()));
        g_entries.push_back(std::move(e));
    };
    for (const auto &r : kTable) add({r.kind == kCurve ? std::string(r.id) + " x" : std::string(r.id), r.offset, r.kind});
    for (std::size_t i = 0; i < kRows; ++i) {
        const std::string id = g_entries[i].id;
        if (g_entries[i].kind != kReal || !id.ends_with(".y0")) continue;
        const auto parent = id.substr(0, id.size() - 3);
        Entry graph{parent + " x", 0, kGraph};
        for (std::size_t j = 0; j < kRows; ++j) {
            auto &o = g_entries[j];
            if (o.id.size() <= parent.size() + 1 || !o.id.starts_with(parent) || o.id[parent.size()] != '.') continue;
            const auto leaf = std::string_view(o.id).substr(parent.size() + 1);
            if (leaf.find('.') != leaf.npos) continue;
            o.detail = true;
            if (o.kind == kReal && ((leaf[0] == 'y' && leaf.size() <= 3) || leaf == "min_y" || leaf == "max_y")) graph.members.push_back(static_cast<int>(j));
        }
        add(std::move(graph));
    }
    for (std::size_t i = 0; i < tuning_class_fields(); ++i)
        if (auto id = tuning_class_id(i); !id.empty() && !g_index.contains(id)) add({std::move(id), static_cast<unsigned short>(i), kClass});
    for (const auto &link : tr::value_links()) {
        const auto from = g_index.find(link.value), to = g_index.find(link.drives);
        if (from != g_index.end() && to != g_index.end()) g_entries[static_cast<std::size_t>(from->second)].drives.push_back(to->second);
    }
}

// The live asset, once it is seen to be the table's: its numbers are the game's own.
bool adopt(uint64_t asset) {
    std::memcpy(g_own, reinterpret_cast<const void *>(asset), kAsset);
    std::size_t numbers = 0, same = 0;
    for (std::size_t i = 0; i < kRows; ++i) {
        if (kTable[i].kind == kCurve) continue;
        ++numbers;
        const double is = number(g_own, g_entries[i]), was = kTable[i].stock;
        same += std::fabs(is - was) <= 1e-5 * std::max(1.0, std::fabs(was));
    }
    uint64_t type = 0;
    std::memcpy(&type, g_own + 8, 8);
    rs_log("ProsperoSkate: [+%lu ms] tuning: asset 0x%lx, type 0x%lx, %zu of %zu values are the table's", elapsed_ms(),
           static_cast<unsigned long>(asset), static_cast<unsigned long>(type - g_base), same, numbers);
    if (same * 100 < numbers * 95) return false; // a mod may change some; another layout changes nearly all
    g_type = type;
    std::size_t curves = 0, missing = 0;
    for (auto &e : g_entries) {
        e.frozen = false;
        if (e.kind == kGraph) e.stock = 1;
        else if (e.kind == kClass) e.stock = tuning_class_stock(e.offset);
        else if (e.kind == kCurve) {
            e.stock = 1, e.points.clear();
            const auto count = static_cast<std::size_t>(kTable[&e - g_entries.data()].stock);
            if (const auto *p = curve_points(asset, e.offset, count))
                for (std::size_t n = 0; n < count; ++n) e.points.push_back(static_cast<float>(p[n * kPoint / 4 + 5]));
            e.points.empty() ? ++missing : ++curves;
        } else e.stock = number(g_own, e);
    }
    rs_log("ProsperoSkate: tuning: %zu curves found, %zu not", curves, missing);
    return true;
}

void set(Entry &e, double value) {
    if (e.frozen || !std::isfinite(value)) return;
    e.value = e.kind == kFlag ? (value != 0 ? 1 : 0) : value;
    if (e.drives.empty() || e.stock == 0) return;
    for (const int i : e.drives) {
        auto &to = g_entries[static_cast<std::size_t>(i)];
        set(to, to.stock * (e.value / e.stock));
    }
}
int apply(const tr::BuiltinPreset &preset) {
    int count = 0;
    for (const auto &rule : preset.rules)
        for (auto &e : g_entries) {
            const bool scale = e.kind == kCurve || e.kind == kGraph;
            if (rule.exact ? scale || e.id != rule.pattern : e.detail || scale != rule.curves || !words_match(e.id, rule.pattern)) continue;
            if (e.kind == kFlag && rule.multiply) continue;
            set(e, rule.multiply ? e.stock * rule.amount : rule.amount);
            ++count;
        }
    return count;
}
// A mod's trainer.json (ReSkate's own file of a player's trainer): `values` {id: {value, frozen}} holds what its presets
// had set too, so `active` is only named.
void apply_mod(const std::string &mod) {
    const std::string path = RS_MODS_DIR "/" + mod + "/trainer.json";
    if (!mm::file_exists(path.c_str())) return;
    const auto bytes = mm::read_file(path);
    std::string text(reinterpret_cast<const char *>(bytes.data()), bytes.size());
    if (text.starts_with("\xef\xbb\xbf")) text.erase(0, 3);
    Json root;
    const Json *values = nullptr;
    if (!JsonParser::parse(text, root) || !(values = root.get("values"))) {
        rs_log("ProsperoSkate: tuning: %s/trainer.json has no values", mod.c_str());
        return;
    }
    int count = 0;
    std::string left;
    // The linked values first: a graph the file names itself then keeps its own number.
    for (const bool linked : {true, false})
        for (const auto &[id, v] : values->obj) {
            const Json *value = v.get("value");
            const auto at = g_index.find(id);
            if (at == g_index.end() || !value || value->type != Json::Num) {
                if (linked) left += (left.empty() ? "" : ", ") + id;
                continue;
            }
            auto &e = g_entries[static_cast<std::size_t>(at->second)];
            if (e.drives.empty() == linked) continue;
            set(e, value->num);
            ++count;
        }
    for (const auto &[id, v] : values->obj)
        if (const auto at = g_index.find(id); v.b("frozen") && at != g_index.end()) g_entries[static_cast<std::size_t>(at->second)].frozen = true;
    rs_log("ProsperoSkate: tuning: %s: %d values from its trainer.json, left out: %s", mod.c_str(), count, left.empty() ? "none" : left.c_str());
}

void write(uint64_t asset) {
    int values = 0, curves = 0;
    std::memcpy(g_want, g_own, kAsset);
    for (const auto &e : g_entries)
        if (e.kind == kGraph)
            for (const int m : e.members) {
                const auto &o = g_entries[static_cast<std::size_t>(m)];
                if (o.value == o.stock) put(g_want, o, o.stock * e.value); // a point set by hand keeps its number
            }
    for (const auto &e : g_entries)
        if (e.kind < kCurve && e.value != e.stock) put(g_want, e, e.value);
    for (std::size_t i = 0; i < kRows; ++i) {
        const auto &e = g_entries[i];
        if (e.kind == kCurve) {
            if (e.points.empty()) continue;
            auto *p = curve_points(asset, e.offset, e.points.size());
            bool changed = false;
            for (std::size_t n = 0; p && n < e.points.size(); ++n) {
                const float y = static_cast<float>(e.points[n] * e.value);
                volatile float &at = p[n * kPoint / 4 + 5];
                if (at != y) at = y, changed = true;
            }
            curves += changed;
            continue;
        }
        const auto n = static_cast<std::size_t>(size_of(e.kind));
        void *live = reinterpret_cast<void *>(asset + e.offset);
        if (!std::memcmp(live, g_want + e.offset, n)) continue;
        std::memcpy(live, g_want + e.offset, n);
        ++values;
    }
    if (!values && !curves) return;
    g_refresh.fetch_add(1, std::memory_order_release);
    rs_log("ProsperoSkate: [+%lu ms] tuning: %d values and %d curves written", elapsed_ms(), values, curves);
}

void load_choice() {
    g_loaded = true;
    if (!mm::file_exists(TUNING_FILE)) return;
    const auto bytes = mm::read_file(TUNING_FILE);
    std::string line;
    const std::lock_guard hold(g_lock);
    for (const auto b : bytes) {
        const char c = static_cast<char>(b);
        if (c != '\n') line += c;
        else if (!line.empty()) g_active.push_back(std::move(line)), line.clear();
    }
}
// No Bail: the limits past which the game makes a skater on the board fall (a hit on a body part, a squash, a sudden stop, a hard landing)
// out of reach, and its two checks off. The fall is then never decided, so the body does not go limp. What happens on foot stays.
constexpr double kNoBailTimes = 1000;
constexpr std::string_view kNoBail[] = {
    "physicswipeout.wipeout_groundskeletonmaxdisp", "physicswipeout.wipeout_groundskeletonmaxcontact",
    "physicswipeout.wipeout_groundskeletonmaxcontactarms", "physicswipeout.wipeout_groundopposingcontact",
    "physicswipeout.wipeout_groundbalancetotal", "physicswipeout.wipeout_groundmaxangulardeckerror",
    "physicswipeout.wipeout_groundyacceleration", "physicswipeout.wipeout_groundmaxsquash",
    "physicswipeout.wipeout_groundmaxsquashcoffin", "physicswipeout.wipeout_groundvehiclecontact",
    "physicswipeout.wipeout_groundskitchingcontact", "physicswipeout.wipeout_airskeletonmaxdisp",
    "physicswipeout.wipeout_airskeletonmaxcontact", "physicswipeout.wipeout_airskeletonmaxcontactarms",
    "physicswipeout.wipeout_airmaxsquash", "physicswipeout.wipeout_airmaxspeedintostairs", "physicswipeout.wipeout_airmaxspeedintoground",
    "physicswipeout.wipeout_airmaxspeedintocollisionneargrind", "physicswipeout.wipeout_airyacceleration",
    "physicswipeout.wipeout_airxzacceleration", "physicswipeout.wipeout_airtrick_maxycontactforce",
    "physicswipeout.wipeout_airtrick_maxxzcontactforce", "physicswipeout.wipeout_airtrick_maxxzrelativevel",
    "physicswipeout.wipeout_airtrick_maxyrelativevel", "physicswipeout.wipeout_grindmaxangulardeckerror",
    "physicswipeout.wipeout_grindskeletonmaxdisp", "physicswipeout.wipeout_grindxzdeck", "physicswipeout.wipeout_bonelessxzacceleration",
    "physicswipeout.wipeout_bonelessyacceleration", "physicswipeout.maxspeedlandingonboard", "physicswipeout.maxchangeinspeed",
    "physicsfootplant.wipeoutmaxlandingspeeddown", "physicsfootplant.wipeoutmaxlandingspeedhoriz",
    "skatephysicswipeout.groundxzaccelerationthreshold", "physicsmode.wipeout_groundxzacceleration",
    "physicsmode.wipeout_groundhighyacceleration", "physicsmode.wipeout_groundhighxzacceleration",
    "skatephysicswipeout.onboardfootplantwipeoutforcelimits.leg", "skatephysicswipeout.onboardfootplantwipeoutforcelimits.arm",
    "skatephysicswipeout.onboardfootplantwipeoutforcelimits.head", "skatephysicswipeout.onboardfootplantwipeoutforcelimits.torso",
    "skatephysicswipeout.onboardfootplantwipeoutforcelimits.foot", "skatephysicswipeout.onboardongroundwipeoutforcelimits.leg",
    "skatephysicswipeout.onboardongroundwipeoutforcelimits.arm", "skatephysicswipeout.onboardongroundwipeoutforcelimits.head",
    "skatephysicswipeout.onboardongroundwipeoutforcelimits.torso", "skatephysicswipeout.onboardongroundwipeoutforcelimits.foot",
    "skatephysicswipeout.onboardinairwipeoutforcelimits.leg", "skatephysicswipeout.onboardinairwipeoutforcelimits.arm",
    "skatephysicswipeout.onboardinairwipeoutforcelimits.head", "skatephysicswipeout.onboardinairwipeoutforcelimits.torso",
    "skatephysicswipeout.onboardinairwipeoutforcelimits.foot", "skatephysicswipeout.onboardslidingwipeoutforcelimits.leg",
    "skatephysicswipeout.onboardslidingwipeoutforcelimits.arm", "skatephysicswipeout.onboardslidingwipeoutforcelimits.head",
    "skatephysicswipeout.onboardslidingwipeoutforcelimits.torso", "skatephysicswipeout.onboardslidingwipeoutforcelimits.foot",
    "skatephysicswipeout.onboardinairsquashlimits.leg", "skatephysicswipeout.onboardinairsquashlimits.upperleg",
    "skatephysicswipeout.onboardinairsquashlimits.head", "skatephysicswipeout.onboardinairsquashlimits.hips",
    "skatephysicswipeout.onboardinairsquashlimits.foot", "skatephysicswipeout.onboardslidingsquashlimits.leg",
    "skatephysicswipeout.onboardslidingsquashlimits.upperleg", "skatephysicswipeout.onboardslidingsquashlimits.head",
    "skatephysicswipeout.onboardslidingsquashlimits.hips", "skatephysicswipeout.onboardslidingsquashlimits.foot",
    "skatephysicswipeout.onboardongroundcoffinsquashlimits.leg", "skatephysicswipeout.onboardongroundcoffinsquashlimits.upperleg",
    "skatephysicswipeout.onboardongroundcoffinsquashlimits.head", "skatephysicswipeout.onboardongroundcoffinsquashlimits.hips",
    "skatephysicswipeout.onboardongroundcoffinsquashlimits.foot", "skatephysicswipeout.onboardongroundsquashlimits.leg",
    "skatephysicswipeout.onboardongroundsquashlimits.upperleg", "skatephysicswipeout.onboardongroundsquashlimits.head",
    "skatephysicswipeout.onboardongroundsquashlimits.hips", "skatephysicswipeout.onboardongroundsquashlimits.foot",
};
constexpr std::string_view kNoBailOff[] = {
    "physicsmode.wipeoutcheckforsquashedskeleton", "physicsmode.wipeoutcheckforbadlanding",
};
void apply_no_bail() {
    int count = 0;
    const auto to = [&](std::string_view id, bool off) {
        const auto at = g_index.find(id);
        if (at == g_index.end()) return;
        auto &e = g_entries[static_cast<std::size_t>(at->second)];
        e.frozen = false; // the player's switch wins over a preset or a mod
        set(e, off ? 0 : std::max(e.value, e.stock) * kNoBailTimes);
        ++count;
    };
    for (const auto id : kNoBail) to(id, false);
    for (const auto id : kNoBailOff) to(id, true);
    rs_log("ProsperoSkate: tuning: No Bail: %d of %zu limits raised", count, std::size(kNoBail) + std::size(kNoBailOff));
}
void compute(std::string &what) {
    for (auto &e : g_entries) e.value = e.stock, e.frozen = false;
    // Highest priority first and frozen as they are set: a preset picked in the menu does not undo a mod's frozen values.
    for (const auto &mod : enabled_mods()) {
        const std::string path = RS_MODS_DIR "/" + mod + "/trainer.json";
        if (!mm::file_exists(path.c_str())) continue;
        apply_mod(mod);
        what += (what.empty() ? "" : ", ") + mod;
        break; // one player's trainer at a time
    }
    std::vector<std::string> active;
    {
        const std::lock_guard hold(g_lock);
        active = g_active;
    }
    for (const auto &name : active)
        for (const auto &p : tr::builtin_presets())
            if (p.name == name) {
                rs_log("ProsperoSkate: tuning: %s: %d values", name.c_str(), apply(p));
                what += (what.empty() ? "" : ", ") + name;
            }
    if (cfg_enabled("no_bail")) {
        apply_no_bail();
        what += what.empty() ? "No Bail" : ", No Bail";
    }
}
void tick() {
    static unsigned done; // the generation written
    static uint64_t refused;
    if (g_code < 0) return;
    if (!g_world_ready) {
        tuning_class_tick(false, 0);
        g_asset = 0;
        return;
    }
    if (!g_code) {
        static const unsigned char refresh[] = ADDR_TUNING_REFRESH_BYTES, setter[] = ADDR_TUNING_SETTER_BYTES;
        g_code = !std::memcmp(reinterpret_cast<const void *>(g_base + ADDR_TUNING_REFRESH), refresh, sizeof(refresh)) &&
                         !std::memcmp(reinterpret_cast<const void *>(g_base + ADDR_TUNING_SETTER), setter, sizeof(setter)) ? 1 : -1;
        rs_log("ProsperoSkate: tuning: code bytes %s", g_code > 0 ? "OK" : "MISMATCH, off");
        if (g_code < 0) return set_status("this game version is not known");
        build();
        load_choice();
    }
    uint64_t asset = 0, type = 0;
    if (!read_u64(g_base + ADDR_TUNING_ASSET, &asset) || !asset || asset == refused || !readable(asset, kAsset, nullptr, nullptr)) return;
    std::memcpy(&type, reinterpret_cast<const void *>(asset + 8), 8);
    if (asset != g_asset) {
        if (g_type && type != g_type) return; // the pointer outlived its asset
        g_asset = 0;
        if (!adopt(asset)) {
            refused = asset;
            return set_status("the game's values are not the known ones: off");
        }
        g_asset = asset, done = 0;
    } else if (type != g_type) return;
    static int no_bail = -1;
    if (const int on = cfg_enabled("no_bail") != 0; on != no_bail) {
        if (no_bail >= 0) g_generation.fetch_add(1, std::memory_order_release);
        no_bail = on;
    }
    const unsigned now = g_generation.load(std::memory_order_acquire);
    if (now != done) {
        done = now;
        std::string what;
        compute(what);
        for (const auto &e : g_entries)
            if (e.kind == kClass) tuning_class_want(e.offset, static_cast<float>(e.value));
        const auto jump = g_index.find(std::string_view("jump.basejumpheight"));
        const double height = jump == g_index.end() ? 0 : g_entries[static_cast<std::size_t>(jump->second)].value;
        g_jump.store(height > 0 && height < 100 ? static_cast<float>(height) : kJump, std::memory_order_relaxed);
        set_status(what.empty() ? "the game's own" : what);
    }
    tuning_class_tick(true, g_skaters.load(std::memory_order_relaxed));
    write(asset); // compares first: also what the game has put back
}
} // namespace

float rs_tuning_jump_height(void) { return g_jump.load(std::memory_order_relaxed); }
void rs_tuning_tick(void) {
    if (!cfg_enabled("tuning")) return;
    try {
        tick();
    } catch (const std::exception &e) {
        rs_log("ProsperoSkate: tuning: %s: off", e.what());
        g_code = -1;
    }
}
void rs_tuning_refresh_core(uint64_t core) {
    static struct { uint64_t core; unsigned seen; } s_cores[8]; // physics thread only
    static unsigned s_next;
    const unsigned now = g_refresh.load(std::memory_order_acquire);
    for (auto &c : s_cores)
        if (c.core == core) {
            if (c.seen == now) return;
            c.seen = now;
            goto refresh;
        }
    s_cores[s_next++ % 8] = {core, now};
    g_skaters.fetch_add(1, std::memory_order_relaxed);
    if (!now) return;
refresh:
    uint64_t block = 0;
    if (!read_u64(core + ADDR_CORE_TUNING, &block) || !block || !readable(block, 0xc98, nullptr, nullptr)) return;
    reinterpret_cast<void (*)(uint64_t)>(g_base + ADDR_TUNING_REFRESH)(block);
    static int s_logged;
    if (s_logged++ < 10) rs_log("ProsperoSkate: [+%lu ms] tuning: the skater 0x%lx copied the values", elapsed_ms(), static_cast<unsigned long>(core));
}
int rs_tuning_presets(void) { return static_cast<int>(tr::builtin_presets().size()); }
const char *rs_tuning_preset(int i, const char **note) {
    const auto &p = tr::builtin_presets()[static_cast<std::size_t>(i)];
    if (note) *note = p.note.data(); // string literals: ended
    return p.name.data();
}
int rs_tuning_preset_on(int i) {
    const std::lock_guard hold(g_lock);
    return std::find(g_active.begin(), g_active.end(), tr::builtin_presets()[static_cast<std::size_t>(i)].name) != g_active.end();
}
void rs_tuning_preset_set(int i, int on) {
    const std::string name(tr::builtin_presets()[static_cast<std::size_t>(i)].name);
    std::string text;
    {
        const std::lock_guard hold(g_lock);
        g_active.erase(std::remove(g_active.begin(), g_active.end(), name), g_active.end());
        if (on) g_active.push_back(name);
        for (const auto &n : g_active) text += n + "\n";
    }
    try {
        mm::write_file(TUNING_FILE, {reinterpret_cast<const std::byte *>(text.data()), text.size()});
    } catch (const std::exception &e) {
        rs_log("ProsperoSkate: tuning: the choice was not kept: %s", e.what());
    }
    g_generation.fetch_add(1, std::memory_order_release);
}
void rs_tuning_status(char *out, int size) {
    const std::lock_guard hold(g_lock);
    snprintf(out, static_cast<std::size_t>(size), "%s", g_status.c_str());
}
#else
void rs_tuning_tick(void) {}
float rs_tuning_jump_height(void) { return 0.73f; }
void rs_tuning_refresh_core(uint64_t) {}
int rs_tuning_presets(void) { return 0; }
const char *rs_tuning_preset(int, const char **) { return ""; }
int rs_tuning_preset_on(int) { return 0; }
void rs_tuning_preset_set(int, int) {}
void rs_tuning_status(char *out, int size) { snprintf(out, static_cast<std::size_t>(size), "not in this version"); }
#endif
