// SPDX-License-Identifier: GPL-3.0-or-later
// The names of the physics tuning's values with their offsets and defaults, read from a local copy of the PS4 game's own
// Data folder: `tuning_dump <Data>`. The walk is ReSkate's (Extension/Skater/physics_tuning_model.cpp).
// The table for the plugin (src/build/ps4-1.29/tuning_table.h) is made from its output.
#include "modmerge/resource/binary_bundle.h"
#include "modmerge/resource/cas_codec.h"
#include "modmerge/resource/ebx_document.h"
#include "modmerge/resource/toc.h"
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <fstream>
#include <stdexcept>
namespace fb = dingosdk::frostbite;
namespace ebx = fb::ebx;
using Bytes = std::vector<std::byte>;
namespace mm { void log(const char *f, ...) { va_list a; va_start(a, f); std::vfprintf(stderr, f, a); va_end(a); std::fputc('\n', stderr); } }

static Bytes read(const std::string &path, std::uint64_t at = 0, std::size_t size = 0) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("no " + path);
    if (!size) in.seekg(0, std::ios::end), size = static_cast<std::size_t>(in.tellg());
    Bytes out(size);
    in.seekg(static_cast<std::streamoff>(at));
    in.read(reinterpret_cast<char *>(out.data()), static_cast<std::streamsize>(size));
    if (!in) throw std::runtime_error("short read of " + path);
    return out;
}
static int size_of(ebx::FieldType t) {
    using T = ebx::FieldType;
    switch (t) {
    case T::boolean: case T::int8: case T::uint8: return 1;
    case T::int16: case T::uint16: return 2;
    case T::int32: case T::uint32: case T::enumeration: case T::float32: return 4;
    case T::int64: case T::uint64: case T::float64: return 8;
    default: return 0;
    }
}
// The points of the FloatCurve a pointer of the asset leads to, -1 when it is something else (physics_tuning_model.cpp read_curve).
static Bytes g_file;
static int curve_points(const ebx::Document &d, std::uint32_t slot) {
    const auto at = [](std::size_t p, void *v) { if (p + 4 > g_file.size()) throw std::runtime_error("curve cut short"); std::memcpy(v, g_file.data() + p, 4); };
    const auto *root = d.root();
    std::int32_t to = 0, points = 0;
    std::uint32_t count = 0;
    at(d.dataStart + root->dataOffset + slot, &to);
    if (!to || (to & 1)) return -1;
    for (const auto &i : d.instances) {
        if (static_cast<std::int64_t>(i.dataOffset) != static_cast<std::int64_t>(root->dataOffset) + slot + to) continue;
        if (i.descriptor < 0 || d.types.at(static_cast<std::size_t>(i.descriptor)).name != "FloatCurve") return -1;
        const auto field = d.dataStart + i.dataOffset + 0x18;
        at(field, &points);
        at(field + points - 4, &count);
        return static_cast<int>(count);
    }
    return -1;
}
static void walk(const ebx::Document &d, const ebx::TypeDescriptor &type, std::uint32_t start, const Bytes &image, const std::string &path, int depth) {
    if (depth > 16) throw std::runtime_error("too deep");
    for (std::size_t i = 0; i < type.fieldCount; ++i) {
        const auto &f = d.fields.at(static_cast<std::size_t>(type.fieldIndex) + i);
        const auto kind = f.type();
        const auto name = path.empty() ? f.name : path + "." + f.name;
        if (kind == ebx::FieldType::inherited) { walk(d, d.types.at(f.classRef), start, image, path, depth + 1); continue; }
        if (f.category() == ebx::FieldCategory::array) continue;
        if (kind == ebx::FieldType::structure) { walk(d, d.types.at(f.classRef), start + f.dataOffset, image, name, depth + 1); continue; }
        const auto at = start + f.dataOffset;
        const int n = size_of(kind);
        if (at < 0x20 || (!n && kind != ebx::FieldType::pointer) || at + (n ? n : 8) > image.size()) continue;
        const int points = n ? 0 : curve_points(d, at);
        if (points < 0) continue;
        std::printf("%s\t0x%x\t", name.c_str(), at);
        if (!n) { std::printf("curve\t%d\n", points); continue; }
        if (kind == ebx::FieldType::float32) { float v; std::memcpy(&v, image.data() + at, 4); std::printf("real\t%.9g\n", v); continue; }
        long long v = 0;
        std::memcpy(&v, image.data() + at, static_cast<std::size_t>(n));
        std::printf("%s\t%lld\n", kind == ebx::FieldType::boolean ? "flag" : n == 1 ? "int8" : n == 2 ? "int16" : n == 4 ? "int32" : "int64", v);
    }
}
using Ooz = int (*)(const void *, int, void *, std::size_t, int, int, int, void *, std::size_t, void *, void *, void *, std::size_t, int);
static Ooz g_ooz;
static std::int64_t ooz(const void *a, std::int64_t b, void *c, std::int64_t d, int e, int f, int g, void *h, std::int64_t i, void *j, void *k,
                        void *l, std::int64_t m, int n) {
    return g_ooz(a, static_cast<int>(b), c, static_cast<std::size_t>(d), e, f, g, h, static_cast<std::size_t>(i), j, k, l, static_cast<std::size_t>(m), n);
}
int main(int argc, char **argv) try {
    if (argc < 2) return 2;
    void *lib = dlopen("tools/ooz/libooz.so", RTLD_NOW);
    if (!lib || !(g_ooz = reinterpret_cast<Ooz>(dlsym(lib, "Ooz_Decompress")))) return std::fputs("no libooz\n", stderr), 1;
    fb::set_oodle_decompress(ooz);
    const std::string gen = std::string(argv[1]) + "/Gen4b";
    const auto toc = fb::read_toc(read(gen + "/levels/game/bam_levelroot/bam_levelroot.toc"));
    const auto payload = [&](const fb::BundleFileInfo &f) {
        // The two install chunks of 1.29's layout.toc that this bundle's files are in.
        const char *folder = f.location.installChunk == 2016875820u ? "defaultinstallpackage" : f.location.installChunk == 3162564249u ? "initialinstallpackage" : nullptr;
        if (!folder) throw std::runtime_error("install chunk " + std::to_string(f.location.installChunk) + " is not known");
        char name[32];
        std::snprintf(name, sizeof name, "/cas_%02u.cas", static_cast<unsigned>(f.location.archive));
        return read(gen + "/configurations/layout/" + folder + name, f.offset, f.size);
    };
    for (const auto &b : toc.bundles) try {
        if (b.name.find("bam_levelroot/bam_levelroot") == std::string::npos) continue;
        const auto region = fb::read_bundle_region(b.region);
        std::fprintf(stderr, "bundle %s: %zu files, inline %zu\n", b.name.c_str(), region.files.size(), region.inlineManifest.size());
        const bool inl = !region.inlineManifest.empty();
        Bytes raw = inl ? region.inlineManifest : payload(region.files.at(0));
        fb::BinaryBundle m;
        try { m = fb::read_binary_bundle(raw); } catch (const std::exception &) { m = fb::read_binary_bundle(fb::decode_cas(raw)); }
        for (std::size_t i = 0; i < m.ebx.size(); ++i) {
            std::string n = m.ebx[i].name;
            for (auto &c : n) c = static_cast<char>(std::tolower(c));
            if (n != "gameplay/skatephysicstuning") continue;
            g_file = fb::decode_cas(payload(region.files.at(i + (inl ? 0 : 1))));
            const auto d = ebx::read_document(g_file);
            const auto *root = d.root();
            if (!root || root->descriptor < 0) throw std::runtime_error("no root");
            std::fprintf(stderr, "%s, image 0x%zx bytes\n", d.rootType.c_str(), root->rawImage.size());
            walk(d, d.types.at(static_cast<std::size_t>(root->descriptor)), 0, root->rawImage, {}, 0);
            return 0;
        }
    } catch (const std::exception &e) {
        std::fprintf(stderr, "%s\n", e.what());
    }
    throw std::runtime_error("Gameplay/SkatePhysicsTuning not found");
} catch (const std::exception &e) {
    return std::fprintf(stderr, "error: %s\n", e.what()), 1;
}
