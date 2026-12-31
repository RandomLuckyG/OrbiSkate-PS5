// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from ReSkate Engine/Resource/cas_codec.cpp: block framing as is; Oodle through the eboot's function, no
// thread_local scratch (a PRX's TLS would land in the game's), raw blocks only when encoding.
#include "cas_codec.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>

namespace dingosdk::frostbite {
namespace {

std::atomic<OodleDecompress> g_oodle{};

class Cursor final {
public:
    explicit Cursor(std::span<const std::byte> bytes) : bytes_(bytes) {}
    [[nodiscard]] std::size_t remaining() const noexcept { return bytes_.size() - position_; }
    [[nodiscard]] std::span<const std::byte> rest() const { return bytes_.subspan(position_); }
    [[nodiscard]] std::uint16_t u16_be() {
        const auto value = take(2);
        return static_cast<std::uint16_t>((std::to_integer<std::uint8_t>(value[0]) << 8) |
                                          std::to_integer<std::uint8_t>(value[1]));
    }
    [[nodiscard]] std::uint16_t u16_le() {
        const auto value = take(2);
        return static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(value[0]) |
                                          (std::to_integer<std::uint8_t>(value[1]) << 8));
    }
    [[nodiscard]] std::uint32_t u32_be() {
        std::uint32_t result{};
        for (const auto byte : take(4)) result = (result << 8) | std::to_integer<std::uint8_t>(byte);
        return result;
    }
    [[nodiscard]] std::span<const std::byte> take(std::size_t size) {
        if (size > remaining()) throw std::runtime_error("Truncated CAS stream");
        const auto result = bytes_.subspan(position_, size);
        position_ += size;
        return result;
    }

private:
    std::span<const std::byte> bytes_;
    std::size_t position_{};
};

// A block can be corrupt, or not a block at all, and its size is only what its header says: Oodle may write past it.
// The eboot has no OodleLZ_GetDecodeBufferSize the plugin uses, so the padding is ReSkate's floor, size + one Oodle
// block (0x40000), the same as game_textures.c. `scratch` is the caller's, kept from block to block.
void oodle_decode(std::span<const std::byte> input, std::span<std::byte> output, std::vector<std::byte>& scratch) {
    const auto decode = g_oodle.load(std::memory_order_relaxed);
    if (!decode) throw std::runtime_error("Oodle CAS block, but the game's Oodle is not available");
    constexpr std::size_t block = 0x40000; // OODLELZ_BLOCK_LEN
    const auto size = output.size();
    if (scratch.size() < size + block) scratch.resize(size + block);
    if (decode(input.data(), static_cast<std::int64_t>(input.size()), scratch.data(),
               static_cast<std::int64_t>(size), 1, 0, 0, nullptr, 0, nullptr, nullptr,
               nullptr, 0, 3) != static_cast<std::int64_t>(size))
        throw std::runtime_error("Oodle CAS block failed to decode");
    std::copy_n(scratch.begin(), size, output.begin());
}

// Decodes the next block onto the end of `output`.
void read_block(Cursor& cursor, const CasDecodeOptions& options, std::vector<std::byte>& output,
                std::vector<std::byte>& scratch) {
    if (cursor.remaining() < 8) throw std::runtime_error("Truncated CAS block header");
    auto decodedSize = cursor.u32_be();
    auto compression = cursor.u16_le();
    std::size_t encodedSize = cursor.u16_be();
    const auto flags = static_cast<std::uint8_t>(compression >> 8);
    encodedSize += static_cast<std::size_t>(flags & 0x0F) << 16;
    decodedSize &= 0x00FFFFFFU;
    compression &= 0x7F;
    if (decodedSize > options.maximumOutputSize) throw std::runtime_error("CAS block is too large");
    const auto input = cursor.take(encodedSize);
    if (compression == 0x00 && input.size() != decodedSize)
        throw std::runtime_error("Raw CAS block size does not match its header");
    // ponytail: zlib (0x02), LZ4 (0x09) and Zstandard (0x0F) come from PC tools, not the game's own data. Link
    // miniz/lz4/zstd (reference/ReSkate/External) here if a mod ever ships them.
    if (compression != 0x00 && compression != 0x11 && compression != 0x15 && compression != 0x19)
        throw std::runtime_error("Unsupported CAS compression type " +
                                 std::to_string(static_cast<unsigned>(compression)));
    if (decodedSize > options.maximumOutputSize - output.size())
        throw std::runtime_error("CAS output exceeds the safety limit");
    const auto start = output.size();
    output.resize(start + decodedSize);
    const auto block = std::span(output).subspan(start);
    if (compression == 0x00) std::copy(input.begin(), input.end(), block.begin());
    else oodle_decode(input, block, scratch);
}

} // namespace

void set_oodle_decompress(const OodleDecompress function) noexcept {
    g_oodle.store(function, std::memory_order_relaxed);
}

std::size_t decoded_cas_size(const std::span<const std::byte> encoded) {
    std::size_t total = 0;
    for (Cursor ahead(encoded); ahead.remaining() >= 8;) {
        total += ahead.u32_be() & 0x00FFFFFFU;
        const auto compression = ahead.u16_le();
        const std::size_t size = ahead.u16_be() + (static_cast<std::size_t>((compression >> 8) & 0x0F) << 16);
        if (size > ahead.remaining()) break;
        static_cast<void>(ahead.take(size));
    }
    return total;
}

std::span<const std::byte> CasStream::at(const std::size_t from, const std::size_t size) {
    if (from < start_) throw std::logic_error("CAS stream read backwards");
    while (start_ + held_.size() < from + size) {
        const auto drop = std::min(from - start_, held_.size());
        held_.erase(held_.begin(), held_.begin() + static_cast<std::ptrdiff_t>(drop));
        start_ += drop;
        Cursor cursor(encoded_);
        read_block(cursor, {}, held_, scratch_); // throws at the end
        encoded_ = cursor.rest();
    }
    return std::span<const std::byte>(held_).subspan(from - start_, size);
}

void encode_cas_in_place(std::vector<std::byte>& bytes) {
    const auto size = bytes.size(), count = size ? (size + 0xFFFF) / 0x10000 : std::size_t{1};
    bytes.resize(encoded_cas_size(size));
    for (auto index = count; index-- > 0;) { // from the last block: each moves up over what is already moved
        const auto begin = index * 0x10000, length = std::min<std::size_t>(0x10000, size - begin);
        auto* const to = bytes.data() + begin + index * 8;
        std::memmove(to + 8, bytes.data() + begin, length);
        const auto packed = (static_cast<std::uint64_t>(length) << 32U) | (static_cast<std::uint64_t>(CasCompression::raw) << 24U) |
                            (0x7ULL << 20U) | static_cast<std::uint64_t>(length);
        for (int k = 0; k < 8; ++k) to[k] = static_cast<std::byte>((packed >> (56 - 8 * k)) & 0xFFU);
    }
}

std::vector<std::byte> decode_cas(const std::span<const std::byte> encoded,
                                  const CasDecodeOptions& options) {
    Cursor cursor(encoded);
    std::vector<std::byte> output;
    std::vector<std::byte> scratch;
    // The size the block headers add up to, reserved at once: grown block by block an 11 MiB chunk went through an 8 MiB
    // buffer to a 16 MiB one, and the console's merge ran out of memory there (2026-12-30). A bad header is left for
    // read_block to report.
    std::size_t total = 0;
    for (Cursor ahead = cursor; ahead.remaining() >= 8;) {
        const std::size_t decoded = ahead.u32_be() & 0x00FFFFFFU;
        const auto compression = ahead.u16_le();
        const std::size_t encoded_size = ahead.u16_be() + (static_cast<std::size_t>((compression >> 8) & 0x0F) << 16);
        if (encoded_size > ahead.remaining() || decoded > options.maximumOutputSize - total) break;
        total += decoded;
        static_cast<void>(ahead.take(encoded_size));
    }
    output.reserve(total);
    while (cursor.remaining() != 0) read_block(cursor, options, output, scratch);
    return output;
}

std::vector<std::byte> encode_cas(const std::span<const std::byte> decoded,
                                  const CasEncodeOptions& options) {
    if (options.compression != CasCompression::raw)
        throw std::invalid_argument("PS4 CAS encoding writes raw blocks only");
    if (!options.blockSize || options.blockSize > 0x10000)
        throw std::invalid_argument("CAS block size must be between 1 and 65536 bytes");
    const auto count = std::max<std::size_t>(1, (decoded.size() + options.blockSize - 1) / options.blockSize);
    std::vector<std::byte> output;
    output.reserve(decoded.size() + count * 8);
    for (std::size_t index = 0; index < count; ++index) {
        const auto begin = std::min(decoded.size(), index * options.blockSize);
        const auto input = decoded.subspan(begin, std::min(options.blockSize, decoded.size() - begin));
        const auto packed = (static_cast<std::uint64_t>(input.size() & 0xFFFFFFU) << 32U) |
                            (static_cast<std::uint64_t>(CasCompression::raw) << 24U) |
                            (0x7ULL << 20U) | static_cast<std::uint64_t>(input.size());
        for (int shift = 56; shift >= 0; shift -= 8)
            output.push_back(static_cast<std::byte>((packed >> shift) & 0xFFU));
        output.insert(output.end(), input.begin(), input.end());
    }
    return output;
}

} // namespace dingosdk::frostbite
