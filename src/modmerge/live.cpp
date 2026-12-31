// SPDX-License-Identifier: GPL-3.0-or-later
// Mods in game (src/features/mods/live.h): the launcher's catalog and install (Launcher/src/mods.cpp, mod_order.cpp)
// and the live merge (ReSkate live_mods.cpp, here run.cpp modmerge_live). Every download, extraction and merge runs on
// a job thread of its own, never on the game's or the overlay's. mods.json is only touched under g_files.
#include "features/mods/live.h"
#include "modmerge/modmerge.h"
#include "modmerge/vfs/io.h"

#include "miniz.h"
#include "rapidjson/document.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <cstring>
#include <strings.h>
#include <filesystem>
#include <string>
#include <vector>
#include <unistd.h>

extern "C" {
void rs_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int rs_download_max(const char *url, const char *path, unsigned long max);
int rs_download_status(void);
void rs_download_cancel(void);
int rs_download_counted(const char *url, const char *path, unsigned long max, volatile unsigned long *done);
int cfg_enabled(const char *key);
int mods_patch_mounted(void); // features/mods/layer.c
bool mm_heap_init(void);
void *mm_realloc(void *p, size_t n); // modmerge/heap.cpp
void mm_free(void *p);
int sceKernelOpen(const char *path, int flags, int mode);
long sceKernelLseek(int fd, long offset, int whence);
unsigned long sceKernelPread(int fd, void *buf, unsigned long size, long offset);
long sceKernelPwrite(int fd, const void *buf, unsigned long size, long offset);
int sceKernelClose(int fd);
int sceKernelUnlink(const char *path);
int sceKernelRename(const char *from, const char *to);
int sceKernelUsleep(unsigned int us);
int scePthreadAttrInit(void **attr);
int scePthreadAttrSetstacksize(void **attr, unsigned long size);
int scePthreadAttrDestroy(void **attr);
int scePthreadCreate(void **thread, void **attr, void *(*fn)(void *), void *arg, const char *name);
int scePthreadDetach(void *thread);
}

namespace fs = std::filesystem;

namespace {
constexpr const char *kMods = "/data/ProsperoSkateMods", *kCache = "/data/ProsperoSkate/cache";
// The launcher's catalog (Launcher/src/config.h THUNDERSTORE_LISTING_URL): the plain listing, the index one is gzipped.
constexpr const char *kListing = "https://thunderstore.io/c/reskate/api/v1/package/";

class SpinLock {
public:
    explicit SpinLock(std::atomic_flag &f) : f_(f) {
        while (f_.test_and_set(std::memory_order_acquire)) sceKernelUsleep(1000);
    }
    ~SpinLock() { f_.clear(std::memory_order_release); }

private:
    std::atomic_flag &f_;
};

std::atomic_flag g_files = ATOMIC_FLAG_INIT;  // mods.json and the mods folder: install, order changes, merge
std::atomic_flag g_text = ATOMIC_FLAG_INIT;   // g_message and g_catalog
std::atomic<int> g_jobs{0}, g_applying{0}, g_reload{0}, g_catalog_state{0};
std::atomic<int> g_apply_job{0}, g_apply_want{0}; // an apply job exists; what it must do next: 0, 1 apply, 2 + reload
std::atomic<unsigned> g_listing{0};
std::atomic<bool> g_fetching{false}; // a catalog job is on its way
std::atomic<bool> g_force_fetch{false}; // REFRESH: download even when the saved list is recent
std::atomic<unsigned> g_serial{1}, g_message_serial{0};
char g_message[200];

// The install under way, for mods_status: 0 none, 1 downloading, 2 extracting.
std::atomic<int> g_stage{0};
std::atomic<bool> g_cancelled{false};
// Mods waiting for the one download job, under g_text; g_current is the one it works on.
std::vector<std::string> g_queue;
std::string g_current;
bool g_downloading = false;
volatile unsigned long g_done = 0, g_total = 0; // bytes of that stage
char g_stage_name[48]; // under g_text

void stage(int what, const std::string &name, unsigned long total) {
    SpinLock lock(g_text);
    std::snprintf(g_stage_name, sizeof g_stage_name, "%s", name.c_str());
    g_done = 0;
    g_total = total;
    g_stage.store(what);
}

void say(const char *fmt, const char *arg = "") {
    SpinLock lock(g_text);
    std::snprintf(g_message, sizeof g_message, fmt, arg);
    g_message_serial.fetch_add(1);
    rs_log("ProsperoSkate: mods: %s", g_message);
}

std::string fold(std::string s) {
    for (auto &c : s)
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return s;
}

// Launcher/src/mod_order.cpp valid_name.
bool valid_name(const std::string &n) {
    // The merge's own folders beside the mods are not mods.
    if (n.empty() || n.size() > 64 || n[0] == '.' || fold(n) == "patch" || fold(n) == "patch.new" || fold(n) == "patch.next" || fold(n) == "gameebx")
        return false;
    for (char c : n)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '_' ||
              c == '-' || c == '.'))
            return false;
    return true;
}

std::string read_text(const std::string &path) {
    try {
        const auto b = mm::read_file(path);
        return {reinterpret_cast<const char *>(b.data()), b.size()};
    } catch (const std::exception &) {
        return {};
    }
}

// --- mods.json (Launcher/src/mod_order.cpp) ---------------------------------------------------------------------
struct Row {
    std::string name;
    bool enabled;
};

std::vector<Row> read_rows() {
    std::vector<Row> listed;
    rapidjson::Document j;
    const auto t = read_text(std::string(kMods) + "/mods.json");
    if (!t.empty() && !j.Parse(t.c_str(), t.size()).HasParseError() && j.IsObject() && j.HasMember("mods") &&
        j["mods"].IsArray())
        for (const auto &r : j["mods"].GetArray()) {
            if (!r.IsObject() || !r.HasMember("name") || !r["name"].IsString()) continue;
            const std::string name = r["name"].GetString();
            const bool on = !r.HasMember("enabled") || !r["enabled"].IsBool() || r["enabled"].GetBool();
            if (valid_name(name) && std::none_of(listed.begin(), listed.end(), [&](const Row &k) { return fold(k.name) == fold(name); }))
                listed.push_back({name, on});
        }
    std::vector<std::string> disk;
    std::error_code ec;
    for (const auto &e : fs::directory_iterator(kMods, ec))
        if (valid_name(e.path().filename().string()) && e.is_directory(ec)) disk.push_back(e.path().filename().string());
    std::sort(disk.begin(), disk.end(), [](const std::string &a, const std::string &b) { return fold(a) < fold(b); });
    std::vector<Row> out;
    for (const auto &r : listed) {
        auto it = std::find_if(disk.begin(), disk.end(), [&](const std::string &d) { return fold(d) == fold(r.name); });
        if (it == disk.end()) continue;
        out.push_back({*it, r.enabled});
        disk.erase(it);
    }
    for (auto &d : disk) out.push_back({d, true}); // a new mod goes last, enabled
    return out;
}

bool write_rows(const std::vector<Row> &rows) {
    std::string o = "{\n  \"schema\": 1,\n  \"mods\": [";
    for (std::size_t i = 0; i < rows.size(); i++) {
        if (!valid_name(rows[i].name)) return false; // names go into JSON unescaped
        o += std::string(i ? "," : "") + "\n    {\"name\": \"" + rows[i].name + "\", \"enabled\": " +
             (rows[i].enabled ? "true" : "false") + "}";
    }
    o += rows.empty() ? "]\n}\n" : "\n  ]\n}\n";
    const std::string target = std::string(kMods) + "/mods.json", tmp = target + ".tmp";
    try {
        std::error_code ec;
        fs::create_directories(kMods, ec);
        mm::write_file(tmp, {reinterpret_cast<const std::byte *>(o.data()), o.size()});
    } catch (const std::exception &) {
        return false;
    }
    if (sceKernelRename(tmp.c_str(), target.c_str()) != 0) return false;
    g_serial.fetch_add(1);
    return true;
}

std::string version_of(const std::string &folder) {
    rapidjson::Document j;
    const auto t = read_text(std::string(kMods) + "/" + folder + "/manifest.json");
    if (t.empty() || j.Parse(t.c_str(), t.size()).HasParseError() || !j.IsObject() || !j.HasMember("version_number") ||
        !j["version_number"].IsString())
        return {};
    return j["version_number"].GetString();
}

// --- catalog (Launcher/src/mods.cpp fetch_listing) ----------------------------------------------------------------
struct Package {
    std::string id, title, owner, version, description, url, icon, created, updated;
    int rating = 0;
    bool pinned = false;
    unsigned long long categories = 0;
    unsigned long long size = 0, downloads = 0;
    std::vector<std::string> deps;
};
std::vector<Package> g_catalog; // under g_text
std::vector<std::string> g_categories; // under g_text: every category seen, 64 at most; a bit each

unsigned long long category_bit(const char *name) {
    SpinLock lock(g_text);
    std::size_t i = std::find(g_categories.begin(), g_categories.end(), name) - g_categories.begin();
    if (i == g_categories.size()) {
        if (i == 64) return 0;
        g_categories.emplace_back(name);
    }
    return 1ull << i;
}

const char *str(const rapidjson::Value &o, const char *key) {
    return o.IsObject() && o.HasMember(key) && o[key].IsString() ? o[key].GetString() : "";
}

void add_package(const rapidjson::Value &p, std::vector<Package> &out) {
    if (!p.IsObject() || !p.HasMember("versions") || !p["versions"].IsArray() || p["versions"].Empty()) return;
    if (p.HasMember("is_deprecated") && p["is_deprecated"].IsBool() && p["is_deprecated"].GetBool()) return;
    const auto &vs = p["versions"];
    const auto &v = vs[0]; // newest first
    Package k;
    k.id = str(p, "full_name");
    k.title = str(p, "name");
    std::replace(k.title.begin(), k.title.end(), '_', ' ');
    k.owner = str(p, "owner");
    k.version = str(v, "version_number");
    k.description = str(v, "description");
    // As the launcher (gui_mods_browse.cpp): NSFW packages are never listed.
    if (p.HasMember("has_nsfw_content") && p["has_nsfw_content"].IsBool() && p["has_nsfw_content"].GetBool()) return;
    if (p.HasMember("categories") && p["categories"].IsArray())
        for (const auto &c : p["categories"].GetArray())
            if (c.IsString() && fold(c.GetString()) == "nsfw") return;
    if (p.HasMember("categories") && p["categories"].IsArray())
        for (const auto &c : p["categories"].GetArray())
            if (c.IsString()) k.categories |= category_bit(c.GetString());
    k.created = str(p, "date_created");
    k.updated = str(p, "date_updated");
    if (p.HasMember("rating_score") && p["rating_score"].IsInt()) k.rating = p["rating_score"].GetInt();
    k.pinned = p.HasMember("is_pinned") && p["is_pinned"].IsBool() && p["is_pinned"].GetBool();
    k.url = str(v, "download_url");
    k.icon = str(v, "icon"); // Thunderstore's image CDN only
    if (k.icon.rfind("https://ccdn.thunderstore.io/", 0) != 0 && k.icon.rfind("https://gcdn.thunderstore.io/", 0) != 0) k.icon.clear();
    if (v.HasMember("file_size") && v["file_size"].IsNumber()) k.size = static_cast<unsigned long long>(v["file_size"].GetDouble());
    for (const auto &x : vs.GetArray())
        if (x.IsObject() && x.HasMember("downloads") && x["downloads"].IsNumber())
            k.downloads += static_cast<unsigned long long>(x["downloads"].GetDouble());
    if (v.HasMember("dependencies") && v["dependencies"].IsArray())
        for (const auto &d : v["dependencies"].GetArray())
            if (d.IsString()) k.deps.emplace_back(d.GetString());
    // Thunderstore's own CDN only: the download goes nowhere the catalog did not come from.
    if (valid_name(k.id) && k.url.rfind("https://thunderstore.io/", 0) == 0) out.push_back(std::move(k));
}

// A downloaded listing into g_catalog; false (nothing changed) when it holds no mod.
bool read_listing(const std::string &path) {
    std::vector<Package> out;
    {
        const auto raw = mm::read_file(path);
        const char *buf = reinterpret_cast<const char *>(raw.data());
        const std::size_t len = raw.size();
        // ~10 MB: one package at a time, as the launcher does.
        std::size_t i = 0, depth = 0, start = 0;
        while (i < len && buf[i] != '[') i++;
        for (; i < len; i++) {
            const char c = buf[i];
            if (c == '"') {
                for (i++; i < len && buf[i] != '"'; i++)
                    if (buf[i] == '\\') i++;
            } else if (c == '{') {
                if (depth++ == 0) start = i;
            } else if (c == '}' && depth && --depth == 0) {
                rapidjson::Document p;
                if (!p.Parse(buf + start, i - start + 1).HasParseError()) add_package(p, out);
            }
        }
    }
    std::sort(out.begin(), out.end(), [](const Package &a, const Package &b) { return a.downloads > b.downloads; });
    const auto n = out.size();
    if (!n) return false;
    {
        SpinLock lock(g_text);
        g_catalog.swap(out);
    }
    g_catalog_state.store(2);
    g_serial.fetch_add(1); // the menu copies the list again
    rs_log("ProsperoSkate: mods: catalog: %zu packages", n);
    return true;
}

// The last listing is kept on the console: it shows at once, and the new one replaces it when it has arrived.
bool fetch_catalog() {
    std::error_code ec;
    fs::create_directories(kCache, ec);
    const std::string saved = std::string(kCache) + "/listing.json";
    const std::string path = std::string(kCache) + "/listing-" + std::to_string(g_listing.fetch_add(1)) + ".json";
    bool have;
    {
        SpinLock lock(g_text);
        have = !g_catalog.empty();
    }
    if (!have) {
        g_catalog_state.store(1);
        try {
            have = fs::is_regular_file(saved, ec) && read_listing(saved);
        } catch (const std::exception &e) {
            rs_log("ProsperoSkate: mods: saved catalog: %.160s", e.what());
        }
    }
    const std::string stamp = std::string(kCache) + "/listing.time";
    const long long now = static_cast<long long>(std::time(nullptr));
    if (!g_force_fetch.exchange(false) && have) {
        const long long at = std::atoll(read_text(stamp).c_str());
        if (at > 0 && now >= at && now - at < 6 * 3600) { // recent enough: REFRESH asks for a new one
            g_catalog_state.store(2);
            return true;
        }
    }
    bool fresh = false;
    if (rs_download_max(kListing, path.c_str(), 64ul << 20)) {
        fresh = read_listing(path);
        if (fresh) {
            sceKernelRename(path.c_str(), saved.c_str());
            const auto text = std::to_string(now);
            try {
                mm::write_file(stamp, {reinterpret_cast<const std::byte *>(text.data()), text.size()});
            } catch (const std::exception &) { // without it the next visit downloads again
            }
        }
        else say("The catalog has no mods");
    } else {
        char why[64];
        std::snprintf(why, sizeof why, "%d", rs_download_status());
        say(have ? "Catalog not updated (HTTP %s): showing the saved one" : "Catalog download failed (HTTP %s)", why);
    }
    sceKernelUnlink(path.c_str()); // nothing left when it was renamed
    g_catalog_state.store(fresh || have ? 2 : 3);
    return fresh || have;
}

// --- icons ----------------------------------------------------------------------------------------------------------
// The menu's thumbnails: fetched one at a time on a thread of their own, kept in cache/icons. Not a job: an icon on its
// way must not grey out INSTALL.
std::atomic_flag g_icons = ATOMIC_FLAG_INIT; // the three below
std::vector<std::string> g_icon_queue, g_icon_failed;
bool g_icon_thread = false;

std::string icon_file(const std::string &id) { return std::string(kCache) + "/icons/" + id + ".png"; }

void *icon_main(void *) {
    for (;;) {
        std::string id, url;
        {
            SpinLock lock(g_icons);
            if (g_icon_queue.empty()) {
                g_icon_thread = false;
                return nullptr;
            }
            id = g_icon_queue.back(); // the newest request is the page on screen
            g_icon_queue.pop_back();
        }
        {
            SpinLock lock(g_text);
            for (const auto &k : g_catalog)
                if (k.id == id) {
                    url = k.icon;
                    break;
                }
        }
        std::error_code ec;
        fs::create_directories(std::string(kCache) + "/icons", ec);
        if (url.empty() || !rs_download_max(url.c_str(), icon_file(id).c_str(), 1ul << 20)) {
            SpinLock lock(g_icons);
            g_icon_failed.push_back(id);
        }
    }
}

// --- install (Launcher/src/mods.cpp extract / install) ------------------------------------------------------------
bool program_name(std::string n) {
    n = fold(n);
    static const char *ext[] = {".prx", ".sprx", ".elf", ".self", ".oelf", ".dll", ".exe", ".so", ".dylib", ".bat",
                                ".cmd", ".ps1", ".sh", ".pkg"};
    for (auto e : ext) {
        const std::size_t k = std::strlen(e);
        if (n.size() >= k && n.compare(n.size() - k, k, e) == 0) return true;
    }
    return false;
}

struct Out {
    int fd;
    unsigned char head[4];
    std::size_t got;
    long failed; // what the write that did not take everything returned
};

std::size_t zip_read(void *fd, mz_uint64 ofs, void *buf, std::size_t n) {
    return sceKernelPread(static_cast<int>(reinterpret_cast<intptr_t>(fd)), buf, n, static_cast<long>(ofs));
}

std::size_t zip_write(void *o, mz_uint64 ofs, const void *buf, std::size_t n) {
    auto *out = static_cast<Out *>(o);
    for (std::size_t i = 0; out->got < 4 && i < n; ++i) out->head[out->got++] = static_cast<const unsigned char *>(buf)[i];
    const long w = sceKernelPwrite(out->fd, buf, n, static_cast<long>(ofs));
    if (w > 0) g_done = g_done + static_cast<unsigned long>(w);
    if (w != static_cast<long>(n)) out->failed = w;
    return w == static_cast<long>(n) ? n : 0;
}

// Unpacked beside the folder, then renamed over it: all or nothing. Program files are never kept.
bool extract(const std::string &zip, const std::string &folder) {
    const int fd = sceKernelOpen(zip.c_str(), 0, 0);
    if (fd < 0) return false;
    const long size = sceKernelLseek(fd, 0, 2);
    mz_zip_archive z;
    std::memset(&z, 0, sizeof z);
    z.m_pRead = zip_read;
    // miniz's buffers on the plugin's heap: the game's libc heap is small and nearly full.
    mm_heap_init();
    z.m_pAlloc = [](void *, std::size_t items, std::size_t each) { return mm_realloc(nullptr, items * each); };
    z.m_pRealloc = [](void *, void *p, std::size_t items, std::size_t each) { return mm_realloc(p, items * each); };
    z.m_pFree = [](void *, void *p) { mm_free(p); };
    z.m_pIO_opaque = reinterpret_cast<void *>(static_cast<intptr_t>(fd));
    if (size <= 0 || !mz_zip_reader_init(&z, static_cast<mz_uint64>(size), 0)) {
        sceKernelClose(fd);
        say("%s: not a valid zip", folder.c_str());
        return false;
    }
    const std::string tmp = std::string(kMods) + "/.tmp-" + folder, final_dir = std::string(kMods) + "/" + folder;
    mm::remove_tree(tmp);
    std::error_code ec;
    bool ok = fs::create_directories(tmp, ec);
    std::size_t files = 0, skipped = 0;
    unsigned long unpacked = 0;
    for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&z); i++) {
        mz_zip_archive_file_stat st;
        if (mz_zip_reader_file_stat(&z, i, &st)) unpacked += st.m_uncomp_size;
    }
    stage(2, folder, unpacked);
    // A package one folder down ("Name/layout.toc") is unpacked at the mod's own root: the console refuses to make files
    // nine folders under /data (Nike Pack's cas, 2026-12-30), and the wrapper was one of them.
    std::string wrapper;
    for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&z); i++) {
        mz_zip_archive_file_stat st;
        if (!mz_zip_reader_file_stat(&z, i, &st)) continue;
        std::string n = st.m_filename;
        std::replace(n.begin(), n.end(), '\\', '/');
        if (n == "layout.toc") { wrapper.clear(); break; }
        const auto slash = n.find('/');
        if (slash != std::string::npos && n.substr(slash + 1) == "layout.toc") wrapper = n.substr(0, slash + 1);
    }
    for (mz_uint i = 0; ok && i < mz_zip_reader_get_num_files(&z); i++) {
        mz_zip_archive_file_stat st;
        if (!mz_zip_reader_file_stat(&z, i, &st)) {
            ok = false;
            break;
        }
        std::string name = st.m_filename;
        std::replace(name.begin(), name.end(), '\\', '/');
        if (!wrapper.empty() && name.rfind(wrapper, 0) == 0) name.erase(0, wrapper.size());
        if (name.empty() || name[0] == '/' || name.find("..") != std::string::npos) continue; // zip slip
        const std::string dest = tmp + "/" + name;
        if (mz_zip_reader_is_file_a_directory(&z, i)) {
            fs::create_directories(dest, ec);
            continue;
        }
        if (program_name(name)) {
            ++skipped;
            continue;
        }
        fs::create_directories(fs::path(dest).parent_path(), ec);
        int to = sceKernelOpen(dest.c_str(), 0x1 | 0x200 | 0x400, 0644);
        // Seen on the console: an open refused with EINVAL in the middle of an archive. Again, the folder made again.
        for (int again = 0; to < 0 && again < 4; ++again) {
            rs_log("ProsperoSkate: mods: %s: open %.200s refused (%d, folder: %s), again", folder.c_str(), name.c_str(), to, ec.message().c_str());
            usleep(100000);
            fs::create_directories(fs::path(dest).parent_path(), ec);
            to = sceKernelOpen(dest.c_str(), 0x1 | 0x200 | 0x400, 0644);
        }
        // Still refused (too deep): written at the archive's root and moved down once whole.
        std::string under;
        if (to < 0) {
            under = tmp + "/.w";
            to = sceKernelOpen(under.c_str(), 0x1 | 0x200 | 0x400, 0644);
            rs_log("ProsperoSkate: mods: %s: as .w at the root: %d", folder.c_str(), to);
        }
        Out out{to, {}, 0};
        ok = out.fd >= 0 && mz_zip_reader_extract_to_callback(&z, i, zip_write, &out, 0);
        if (out.fd >= 0) sceKernelClose(out.fd);
        if (ok && !under.empty()) {
            const int renamed = sceKernelRename(under.c_str(), dest.c_str());
            rs_log("ProsperoSkate: mods: %s: .w renamed to %.200s: %d", folder.c_str(), name.c_str(), renamed);
            ok = renamed == 0;
        }
        const unsigned char *b = out.head;
        if (ok && ((out.got == 4 && (!std::memcmp(b, "\x7f" "ELF", 4) || !std::memcmp(b, "\x4f\x15\x3d\x1d", 4))) ||
                   (out.got >= 2 && b[0] == 'M' && b[1] == 'Z'))) {
            sceKernelUnlink(dest.c_str());
            ++skipped;
            continue;
        }
        if (ok) ++files;
        else
            rs_log("ProsperoSkate: mods: %s: cannot extract %.200s (%s, open %d, write %ld)", folder.c_str(), name.c_str(),
                   mz_zip_get_error_string(mz_zip_get_last_error(&z)), out.fd, out.failed);
    }
    mz_zip_reader_end(&z);
    sceKernelClose(fd);
    if (ok) {
        mm::remove_tree(final_dir); // its mods.json row (order, enabled) stays
        ok = sceKernelRename(tmp.c_str(), final_dir.c_str()) == 0;
    }
    if (!ok) mm::remove_tree(tmp);
    rs_log("ProsperoSkate: mods: %s: %s, %zu files, %zu program files left out", folder.c_str(), ok ? "installed" : "FAILED",
           files, skipped);
    return ok;
}

bool install_one(const Package &p) {
    std::error_code ec;
    fs::create_directories(kCache, ec);
    fs::create_directories(kMods, ec);
    const std::string zip = std::string(kCache) + "/" + p.id + ".zip";
    say("Downloading %s...", p.id.c_str());
    // A mod runs to hundreds of MB; the catalog's own size, with room for a newer upload, else 2 GiB.
    const unsigned long max = p.size ? static_cast<unsigned long>(p.size) * 2 + (1ul << 20) : 2ul << 30;
    g_cancelled.store(false);
    stage(1, p.id, static_cast<unsigned long>(p.size));
    if (!rs_download_counted(p.url.c_str(), zip.c_str(), max, &g_done)) {
        g_stage.store(0);
        char why[96];
        std::snprintf(why, sizeof why, "%.64s (HTTP %d)", p.id.c_str(), rs_download_status());
        say(g_cancelled.load() ? "Download cancelled: %s" : "Download failed: %s", why);
        return false;
    }
    say("Extracting %s...", p.id.c_str());
    bool ok;
    {
        SpinLock lock(g_files);
        const bool had = fs::is_directory(std::string(kMods) + "/" + p.id, ec);
        ok = extract(zip, p.id);
        if (ok) { // enabled, last in the load order when new; an update keeps the player's choice
            auto rows = read_rows();
            for (auto &r : rows)
                if (!had && fold(r.name) == fold(p.id)) r.enabled = true;
            ok = write_rows(rows);
        }
    }
    sceKernelUnlink(zip.c_str());
    g_stage.store(0);
    if (!ok) say("Install failed: %s", p.id.c_str());
    return ok;
}

std::string dep_folder(const std::string &dep) {
    const auto i = dep.rfind('-');
    return i == std::string::npos ? dep : dep.substr(0, i);
}

int install(const std::string &id) {
    if (g_catalog_state.load() != 2 && !fetch_catalog()) return -1;
    std::vector<Package> catalog;
    {
        SpinLock lock(g_text);
        catalog = g_catalog;
    }
    const auto find = [&](const std::string &name) -> const Package * {
        for (const auto &k : catalog)
            if (fold(k.id) == fold(name)) return &k;
        return nullptr;
    };
    const Package *pkg = find(id);
    if (!pkg) {
        say("%s is not in the catalog", id.c_str());
        return -1;
    }
    std::vector<const Package *> order; // dependencies first
    std::vector<std::string> seen;
    const auto visit = [&](const auto &self, const Package &p) -> void {
        if (std::find(seen.begin(), seen.end(), p.id) != seen.end() || seen.size() > 64) return;
        seen.push_back(p.id);
        for (const auto &d : p.deps) {
            const auto f = dep_folder(d);
            std::error_code ec;
            if (fs::is_directory(std::string(kMods) + "/" + f, ec)) continue;
            if (const Package *k = find(f)) self(self, *k);
        }
        order.push_back(&p);
    };
    visit(visit, *pkg);
    for (const auto *p : order)
        if (!install_one(*p)) return -1;
    say("Installed %s", pkg->id.c_str());
    return 0;
}

// --- jobs -----------------------------------------------------------------------------------------------------------
struct Job {
    int kind; // 0 catalog, 1 install, 2 apply
    std::string id;
    bool reload;
};

void apply(bool reload) {
    if (!cfg_enabled("mods_live")) {
        say("Mods saved: they apply at the next start");
        return;
    }
    g_applying.store(1);
    int rc;
    {
        SpinLock lock(g_files);
        rc = modmerge_live(mods_patch_mounted());
    }
    g_applying.store(0);
    switch (rc) {
    case 0:
        say(reload ? "Mods applied: reloading the level" : "Mods applied: they show from the next level load");
        if (reload) g_reload.store(1);
        break;
    case 2: say("Mods unchanged"); break;
    case 1:
        // PS5: prosperoskate.elf watches for this file, closes the game and starts it again.
        if (reload) {
            if (FILE *f = fopen("/data/ProsperoSkate/restart.flag", "w")) fclose(f);
            say("Mods saved: restarting the game (if it does not, restart it yourself)");
        } else {
            say("Mods saved: restart the game to apply them");
        }
        break;
    default: say("Mod merge failed (see the log): the next start merges again"); break;
    }
}

void *job_main(void *arg) {
    Job *job = static_cast<Job *>(arg);
    mm_heap_init();
    try {
        if (job->kind == 0) {
            struct Done {
                ~Done() {
                    int loading = 1;
                    g_catalog_state.compare_exchange_strong(loading, 3); // TRY AGAIN, not "Loading" for good
                    g_fetching.store(false);
                }
            } done; // also when the fetch throws
            fetch_catalog();
        }
        else if (job->kind == 1) {
            bool installed = false;
            for (;;) { // the queue, one mod at a time
                std::string next;
                {
                    SpinLock lock(g_text);
                    if (g_queue.empty()) {
                        g_downloading = false;
                        g_current.clear();
                        break;
                    }
                    next = g_current = g_queue.front();
                    g_queue.erase(g_queue.begin());
                }
                try {
                    if (install(next) == 0) installed = true;
                } catch (const std::exception &e) { // one that fails does not stop the rest
                    say("Mods job failed: %.150s", e.what());
                    g_stage.store(0);
                }
            }
            if (installed) mods_request_apply(false);
        }
        else
            for (;;) {
                if (const int want = g_apply_want.exchange(0)) {
                    apply(want == 2);
                    continue;
                }
                g_apply_job.store(0);
                int idle = 0; // a request between the exchange and here found the job still there
                if (!g_apply_want.load() || !g_apply_job.compare_exchange_strong(idle, 1)) break;
            }
    } catch (const std::exception &e) {
        say("Mods job failed: %.150s", e.what());
    } catch (...) {
        say("Mods job failed");
    }
    delete job;
    g_jobs.fetch_sub(1);
    return nullptr;
}

bool start(Job *job) {
    g_jobs.fetch_add(1);
    void *attr = nullptr, *thread = nullptr;
    scePthreadAttrInit(&attr);
    scePthreadAttrSetstacksize(&attr, 512ul * 1024); // miniz's inflater is on the stack (~11 KiB)
    const int rc = scePthreadCreate(&thread, &attr, job_main, job, "orbiskate_mods");
    scePthreadAttrDestroy(&attr);
    if (rc != 0) {
        rs_log("ProsperoSkate: mods: job thread not started (0x%x)", rc);
        delete job;
        g_jobs.fetch_sub(1);
        return false;
    }
    scePthreadDetach(thread);
    return true;
}

void copy(char *out, std::size_t n, const std::string &s) {
    if (n) std::snprintf(out, n, "%s", s.c_str());
}
} // namespace

extern "C" int mods_install(const char *mod_id) {
    if (!mod_id || !valid_name(mod_id)) return -1;
    try {
        return install(mod_id);
    } catch (const std::exception &e) {
        say("Install failed: %.150s", e.what());
    } catch (...) {
        say("Install failed");
    }
    return -1;
}

extern "C" void mods_request_apply(bool reload_level) {
    // One merge at a time: a request during one makes the same job merge once more after it.
    const int want = reload_level ? 2 : 1;
    int have = g_apply_want.load();
    while (have < want && !g_apply_want.compare_exchange_weak(have, want)) {
    }
    int idle = 0;
    if (g_apply_job.compare_exchange_strong(idle, 1) && !start(new Job{2, {}, false})) g_apply_job.store(0);
}

extern "C" bool mods_busy(void) { return g_apply_job.load() || modmerge_status(nullptr, 0); }

extern "C" int mods_enabled_json(char *out, unsigned n) {
    std::string j = "[";
    try { // no lock: mods.json is replaced by a rename, and a merge holds g_files for minutes
        for (const auto &r : read_rows()) {
            if (!r.enabled) continue;
            std::string v;
            for (char c : version_of(r.name))
                if (c >= 0x20 && c != '"' && c != '\\') v += c;
            j += std::string(j.size() > 1 ? "," : "") + "{\"id\":\"" + r.name + "\",\"version\":\"" + v + "\"}";
        }
    } catch (...) {
        return -1;
    }
    j += "]";
    if (!out || j.size() + 1 > n) return -1;
    std::memcpy(out, j.c_str(), j.size() + 1);
    return static_cast<int>(j.size());
}

extern "C" int mods_status(char *out, unsigned n) {
    if (modmerge_status(out, n)) return 1;
    const int what = g_stage.load();
    if (!what) return 0;
    const unsigned long done = g_done, total = g_total;
    const unsigned long percent = total ? std::min(done * 100 / total, 100ul) : 0;
    SpinLock lock(g_text);
    if (out && n)
        std::snprintf(out, n, "%s %s: %lu%% (%lu / %lu MB)", what == 1 ? "Downloading" : "Extracting", g_stage_name, percent,
                      done >> 20, total >> 20);
    return 1;
}

extern "C" int mods_take_reload(void) { return g_reload.exchange(0); }

extern "C" int mods_job_running(void) { return g_jobs.load() > 0; }

extern "C" int mods_message(char *out, unsigned n) {
    SpinLock lock(g_text);
    if (out && n) std::snprintf(out, n, "%s", g_message);
    return static_cast<int>(g_message_serial.load());
}

extern "C" unsigned mods_serial(void) { return g_serial.load(); }

extern "C" void mods_catalog_request(void) {
    if (g_fetching.exchange(true)) return;
    if (g_catalog_state.load() != 2) g_catalog_state.store(1);
    start(new Job{0, {}, false});
}

extern "C" int mods_catalog_state(void) { return g_catalog_state.load(); }

extern "C" int mods_catalog_count(void) {
    SpinLock lock(g_text);
    return static_cast<int>(g_catalog.size());
}

extern "C" int mods_catalog_get(int i, ModsPackage *out) {
    if (!out) return -1;
    std::string id;
    {
        SpinLock lock(g_text);
        if (i < 0 || static_cast<std::size_t>(i) >= g_catalog.size()) return -1;
        const auto &k = g_catalog[static_cast<std::size_t>(i)];
        copy(out->id, sizeof out->id, k.id);
        copy(out->title, sizeof out->title, k.title);
        copy(out->owner, sizeof out->owner, k.owner);
        copy(out->version, sizeof out->version, k.version);
        copy(out->description, sizeof out->description, k.description);
        out->size = k.size;
        out->downloads = k.downloads;
        copy(out->created, sizeof out->created, k.created);
        copy(out->updated, sizeof out->updated, k.updated);
        out->rating = k.rating;
        out->pinned = k.pinned;
        out->categories = k.categories;
        id = k.id;
    }
    // The mods folder, read once per change: asking the disk for each of 6000 entries stalled the menu's frame.
    static std::vector<std::string> folders; // render thread only
    static unsigned at = ~0u;
    if (const unsigned serial = g_serial.load(); serial != at) {
        folders.clear();
        std::error_code ec;
        try {
            for (const auto &e : fs::directory_iterator(kMods, ec))
                if (e.is_directory(ec)) folders.push_back(e.path().filename().string());
            std::sort(folders.begin(), folders.end());
            at = serial;
        } catch (const std::exception &e) {
            rs_log("ProsperoSkate: mods: folder: %.160s", e.what());
        }
    }
    out->installed = std::binary_search(folders.begin(), folders.end(), id);
    return 0;
}

extern "C" int mods_icon_path(const char *id, char *out, unsigned n) {
    if (!id || !valid_name(id)) return 0;
    const std::string file = icon_file(id);
    std::error_code ec;
    if (fs::is_regular_file(file, ec)) {
        copy(out, n, file);
        return 1;
    }
    SpinLock lock(g_icons);
    if (std::find(g_icon_failed.begin(), g_icon_failed.end(), id) != g_icon_failed.end() ||
        std::find(g_icon_queue.begin(), g_icon_queue.end(), id) != g_icon_queue.end())
        return 0;
    if (g_icon_queue.size() >= 32) g_icon_queue.erase(g_icon_queue.begin());
    g_icon_queue.push_back(id);
    if (!g_icon_thread) {
        void *thread = nullptr;
        g_icon_thread = scePthreadCreate(&thread, nullptr, icon_main, nullptr, "orbiskate_icons") == 0;
        if (g_icon_thread) scePthreadDetach(thread);
    }
    return 0;
}

extern "C" void mods_refresh(void) {
    {
        SpinLock lock(g_icons);
        g_icon_failed.clear();
    }
    g_serial.fetch_add(1);
    g_force_fetch.store(true);
    mods_catalog_request();
}

extern "C" int mods_category(int i, char *out, unsigned n) {
    SpinLock lock(g_text);
    if (i < 0 || static_cast<std::size_t>(i) >= g_categories.size()) return 0;
    copy(out, n, g_categories[static_cast<std::size_t>(i)]);
    return 1;
}

extern "C" void mods_cancel(void) {
    if (g_stage.load() != 1) return;
    g_cancelled.store(true);
    rs_download_cancel();
}

// "1.2.10" is newer than "1.2.9": number by number.
static bool newer(const char *a, const char *b) {
    while (*a || *b) {
        char *ea, *eb;
        const unsigned long x = std::strtoul(a, &ea, 10), y = std::strtoul(b, &eb, 10);
        if (x != y) return x > y;
        a = *ea == '.' ? ea + 1 : "";
        b = *eb == '.' ? eb + 1 : "";
    }
    return false;
}

extern "C" int mods_update_version(const char *name, const char *have, char *out, unsigned n) {
    if (!name || !have || !have[0] || g_catalog_state.load() != 2) return 0;
    SpinLock lock(g_text);
    for (const auto &k : g_catalog)
        if (!strcasecmp(k.id.c_str(), name)) { // no copies: this runs for every row of every frame
            if (!newer(k.version.c_str(), have)) return 0;
            std::snprintf(out, n, "%s", k.version.c_str());
            return 1;
        }
    return 0;
}

// What the last merge could not take from the mods: one line per custom map (patch/not_on_ps4/<map>.txt, which a reused
// map keeps) and one for the rest (patch/report.txt). Reads a few MB: not every frame.
extern "C" int mods_left_out(char *out, unsigned n) {
    const std::string patch = std::string(kMods) + "/patch";
    std::string text;
    std::error_code ec;
    out[0] = 0;
    try {
    for (const auto &e : fs::directory_iterator(patch + "/not_on_ps4", ec)) {
        FILE *f = fopen(e.path().string().c_str(), "r");
        if (!f) continue;
        unsigned long ebx = 0, res = 0, chunks = 0;
        char line[512];
        while (fgets(line, sizeof line, f))
            line[0] == 'E' ? ++ebx : line[0] == 'r' ? ++res : line[0] == 'c' ? ++chunks : 0;
        fclose(f);
        std::string name = e.path().stem().string();
        if (name.rfind("dingolevel_reskate_", 0) == 0) name.erase(0, 19);
        char row[200];
        std::snprintf(row, sizeof row, "%.80s: %lu game files, %lu resources, %lu chunks\n", name.c_str(), ebx, res, chunks);
        text += row;
    }
    text += read_text(patch + "/report.txt");
    } catch (const std::exception &e) {
        rs_log("ProsperoSkate: mods: left out: %.160s", e.what());
    }
    std::snprintf(out, n, "%s", text.c_str());
    return static_cast<int>(text.size());
}

extern "C" void mods_install_async(const char *mod_id) {
    if (!mod_id || !valid_name(mod_id)) return;
    {
        SpinLock lock(g_text);
        if (g_current == mod_id || std::find(g_queue.begin(), g_queue.end(), mod_id) != g_queue.end()) return;
        g_queue.push_back(mod_id);
        if (g_downloading) return; // the running job takes it
        g_downloading = true;
    }
    if (!start(new Job{1, {}, false})) {
        SpinLock lock(g_text);
        g_downloading = false;
        g_queue.clear();
    }
}

extern "C" int mods_queue_count(void) {
    SpinLock lock(g_text);
    return static_cast<int>(g_queue.size());
}

extern "C" int mods_queue_get(int i, char *out, unsigned n) {
    SpinLock lock(g_text);
    if (i < 0 || static_cast<std::size_t>(i) >= g_queue.size()) return 0;
    copy(out, n, g_queue[static_cast<std::size_t>(i)]);
    return 1;
}

extern "C" int mods_queued(const char *id) { // 1 downloading or waiting
    SpinLock lock(g_text);
    return id && (g_current == id || std::find(g_queue.begin(), g_queue.end(), id) != g_queue.end());
}

extern "C" void mods_queue_remove(const char *id) {
    SpinLock lock(g_text);
    if (id) g_queue.erase(std::remove(g_queue.begin(), g_queue.end(), id), g_queue.end());
}

extern "C" int mods_installed(ModsRow *rows, int max) {
    if (!rows || max <= 0) return 0;
    if (g_files.test_and_set(std::memory_order_acquire)) return -1; // an install or a merge holds the folder
    int n = 0;
    try {
        for (const auto &r : read_rows()) {
            if (n == max) break;
            copy(rows[n].name, sizeof rows[n].name, r.name);
            copy(rows[n].version, sizeof rows[n].version, version_of(r.name));
            rows[n++].enabled = r.enabled;
        }
    } catch (...) {
        n = -1;
    }
    g_files.clear(std::memory_order_release);
    return n;
}

namespace {
template <class F> int edit_rows(const char *name, F change) {
    if (!name || g_files.test_and_set(std::memory_order_acquire)) return -1;
    int rc = -1;
    try {
        auto rows = read_rows();
        for (std::size_t i = 0; i < rows.size(); ++i)
            if (fold(rows[i].name) == fold(name)) {
                if (change(rows, i)) rc = write_rows(rows) ? 0 : -1;
                break;
            }
    } catch (...) {
    }
    g_files.clear(std::memory_order_release);
    return rc;
}
} // namespace

// The fork's own mods come inside the plugin: unpacked and switched on once, at the first start that finds them missing. From then on
// they are mods like the others: one that the player deletes or switches off stays that way.
__asm__(".section .rodata\n.balign 16\n"
        "rs_clothes_zip:\n.incbin \"assets/mods/RandomLuckyG-ProsperoSkate_Clothes_Mod.zip\"\nrs_clothes_zip_end:\n"
        "rs_deck_zip:\n.incbin \"assets/mods/RandomLuckyG-ProsperoSkate_Deck_Mod.zip\"\nrs_deck_zip_end:\n.previous\n");
extern "C" __attribute__((visibility("hidden"))) const char rs_clothes_zip[], rs_clothes_zip_end[], rs_deck_zip[], rs_deck_zip_end[];

extern "C" void mods_install_builtin(void) {
    constexpr const char *done = "/data/ProsperoSkate/builtin-mods.txt"; // the names given so far, one a line
    const struct { const char *name, *data, *end; } own[] = {
        {"RandomLuckyG-ProsperoSkate_Clothes_Mod", rs_clothes_zip, rs_clothes_zip_end},
        {"RandomLuckyG-ProsperoSkate_Deck_Mod", rs_deck_zip, rs_deck_zip_end},
    };
    try {
        mm_heap_init();
        std::string given;
        if (mm::file_exists(done)) {
            const auto b = mm::read_file(done);
            given.assign(reinterpret_cast<const char *>(b.data()), b.size());
        }
        SpinLock lock(g_files);
        std::error_code ec;
        for (const auto &m : own) {
            if (given.find(m.name) != std::string::npos) continue;
            if (!fs::is_directory(std::string(kMods) + "/" + m.name, ec)) {
                fs::create_directories(kCache, ec);
                fs::create_directories(kMods, ec);
                const std::string zip = std::string(kCache) + "/" + m.name + ".zip";
                mm::write_file(zip, {reinterpret_cast<const std::byte *>(m.data), static_cast<std::size_t>(m.end - m.data)});
                bool ok = extract(zip, m.name);
                sceKernelUnlink(zip.c_str());
                if (ok) {
                    auto rows = read_rows();
                    for (auto &r : rows)
                        if (fold(r.name) == fold(m.name)) r.enabled = true;
                    ok = write_rows(rows);
                }
                rs_log("ProsperoSkate: own mod %s: %s", m.name, ok ? "installed" : "NOT installed");
                if (!ok) continue; // the next start tries again
            }
            given += std::string(m.name) + "\n";
            mm::write_file(done, {reinterpret_cast<const std::byte *>(given.data()), given.size()});
        }
        g_stage.store(0);
    } catch (const std::exception &e) {
        rs_log("ProsperoSkate: own mods: %s", e.what());
    }
}

extern "C" int mods_delete(const char *name) {
    if (!name || !valid_name(name) || g_files.test_and_set(std::memory_order_acquire)) return -1;
    int rc = -1;
    try {
        const std::string folder = std::string(kMods) + "/" + name;
        mm::remove_tree(folder);
        std::error_code ec;
        if (!fs::exists(folder, ec)) {
            auto rows = read_rows(); // the folder is gone, so only its mods.json entry can still name it
            rows.erase(std::remove_if(rows.begin(), rows.end(), [&](const Row &r) { return fold(r.name) == fold(name); }),
                       rows.end());
            rc = write_rows(rows) ? 0 : -1;
        }
    } catch (...) {
    }
    g_files.clear(std::memory_order_release);
    say(rc == 0 ? "Deleted: %s" : "Could not delete: %s", name);
    return rc;
}

extern "C" int mods_set_enabled(const char *name, bool on) {
    return edit_rows(name, [on](std::vector<Row> &rows, std::size_t i) {
        rows[i].enabled = on;
        return true;
    });
}

extern "C" int mods_move(const char *name, int delta) {
    return edit_rows(name, [delta](std::vector<Row> &rows, std::size_t i) {
        const std::size_t j = delta < 0 ? i - 1 : i + 1;
        if ((delta < 0 && i == 0) || j >= rows.size()) return false;
        std::swap(rows[i], rows[j]);
        return true;
    });
}
