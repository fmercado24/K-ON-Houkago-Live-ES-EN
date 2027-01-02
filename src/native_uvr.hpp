#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <span>
#include <stdexcept>
#include <vector>

// GBIX/UVRT textures of the disc (PSP_GAME/USRDIR/**/*.uvr), decoded to
// 0xAABBGGRR as NativeTexture decodes them and tools/kon_texture_text.py
// (decode) does offline.
//
// Header: "GBIX" at 0, "UVRT" at 16, palette or colour type at 0x18, image
// type at 0x19, width and height (u16) at 0x1C, data at 0x20. Colour types:
// 0 ABGR1555, 1 BGR565, 2 ABGR4444, 3 ABGR8888 (for indexed images, the type
// of the palette that comes first), 10 DXT1. Image types: 0x80 direct colour
// swizzled, 0x81 direct colour linear, 0x86 and 0x88 4-bit indexed, 0x8A and
// 0x8C 8-bit indexed (indexed data is always swizzled).
//
// The HD Ver. for PS3 keeps larger copies (2x or 4x) of many textures with
// 0x20 set in both type bytes. Their layout is the PSP one (swizzled rows,
// PSP order in DXT1 blocks), so this decoder reads them too.
namespace kon::uvr {

struct Info {
    unsigned width = 0;
    unsigned height = 0;
    unsigned colour_type = 0;  // without the HD flag
    unsigned image_type = 0;   // without the HD flag
};

inline constexpr unsigned kHdFlag = 0x20;
inline constexpr unsigned kMaxSide = 4096;

inline std::optional<Info> info(std::span<const std::uint8_t> data) {
    if (data.size() < 0x20) return std::nullopt;
    if (std::memcmp(data.data(), "GBIX", 4) != 0 || std::memcmp(data.data() + 16, "UVRT", 4) != 0) return std::nullopt;
    Info result;
    result.colour_type = data[0x18] & ~kHdFlag;
    result.image_type = data[0x19] & ~kHdFlag;
    result.width = unsigned(data[0x1C]) | unsigned(data[0x1D]) << 8;
    result.height = unsigned(data[0x1E]) | unsigned(data[0x1F]) << 8;
    if (!result.width || !result.height || result.width > kMaxSide || result.height > kMaxSide) return std::nullopt;
    return result;
}

namespace detail {

// UVR colour type -> GE colour format (0 BGR565, 1 ABGR1555, 2 ABGR4444, 3 ABGR8888).
inline unsigned ge_format(unsigned colour_type) {
    switch (colour_type) {
    case 0: return 1;
    case 1: return 0;
    case 2: return 2;
    case 3: return 3;
    default: throw std::runtime_error("unsupported UVR colour type");
    }
}

inline std::uint32_t colour(std::uint32_t raw, unsigned format) {
    if (format == 3) return raw;
    const auto five = [](unsigned v) { return (v << 3u) | (v >> 2u); };
    const auto six = [](unsigned v) { return (v << 2u) | (v >> 4u); };
    if (format == 0) return five(raw & 31u) | (six((raw >> 5u) & 63u) << 8u) | (five((raw >> 11u) & 31u) << 16u) | 0xFF000000u;
    if (format == 1) {
        const std::uint32_t alpha = (raw & 0x8000u) ? 0xFF000000u : 0u;
        return five(raw & 31u) | (five((raw >> 5u) & 31u) << 8u) | (five((raw >> 10u) & 31u) << 16u) | alpha;
    }
    return (raw & 15u) * 17u | (((raw >> 4u) & 15u) * 17u << 8u) | (((raw >> 8u) & 15u) * 17u << 16u)
        | (((raw >> 12u) & 15u) * 17u << 24u);
}

inline std::uint32_t read_le(const std::uint8_t* at, unsigned bytes) {
    std::uint32_t value = 0;
    for (unsigned i = 0; i < bytes; ++i) value |= std::uint32_t(at[i]) << (8u * i);
    return value;
}

// Rows in 16-byte by 8-row blocks, as the GE stores swizzled textures.
// Rows past the last whole block stay zero, as in kon_text.unswizzle.
inline std::vector<std::uint8_t> unswizzle(std::span<const std::uint8_t> raw, std::size_t row_bytes, unsigned height) {
    std::vector<std::uint8_t> out(row_bytes * height);
    const std::size_t blocks = row_bytes / 16u;
    std::size_t source = 0;
    for (unsigned block_row = 0; block_row < height / 8u; ++block_row) {
        for (std::size_t block = 0; block < blocks; ++block) {
            for (unsigned y = 0; y < 8u; ++y) {
                const std::size_t target = (std::size_t(block_row) * 8u + y) * row_bytes + block * 16u;
                std::memcpy(out.data() + target, raw.data() + source, 16);
                source += 16;
            }
        }
    }
    return out;
}

inline std::span<const std::uint8_t> need(std::span<const std::uint8_t> data, std::size_t offset, std::size_t size) {
    if (offset > data.size() || size > data.size() - offset) throw std::runtime_error("UVR texture data is truncated");
    return data.subspan(offset, size);
}

// PSP DXT1: 4 selector bytes, then the two RGB565 end points (NativeTexture::decode_block).
inline std::vector<std::uint32_t> dxt1(std::span<const std::uint8_t> data, unsigned width, unsigned height) {
    const unsigned blocks_wide = (width + 3u) / 4u;
    const unsigned blocks_high = (height + 3u) / 4u;
    const auto blocks = need(data, 0x20, std::size_t(blocks_wide) * blocks_high * 8u);
    std::vector<std::uint32_t> pixels(std::size_t(width) * height);
    const auto unpack = [](unsigned word) {
        return std::array<unsigned, 3>{(word >> 8u) & 248u, (word >> 3u) & 252u, (word << 3u) & 248u};
    };
    for (unsigned by = 0; by < blocks_high; ++by) {
        for (unsigned bx = 0; bx < blocks_wide; ++bx) {
            const std::uint8_t* block = blocks.data() + (std::size_t(by) * blocks_wide + bx) * 8u;
            const unsigned first = read_le(block + 4, 2);
            const unsigned second = read_le(block + 6, 2);
            const bool three_colour = first <= second;
            const auto a = unpack(first);
            const auto b = unpack(second);
            std::array<std::uint32_t, 4> colours{};
            for (unsigned channel = 0; channel < 3; ++channel) {
                const unsigned shift = channel * 8u;
                colours[0] |= a[channel] << shift;
                colours[1] |= b[channel] << shift;
                const unsigned third = three_colour ? (a[channel] + b[channel]) / 2u : (2u * a[channel] + b[channel]) / 3u;
                colours[2] |= third << shift;
                if (!three_colour) colours[3] |= ((a[channel] + 2u * b[channel]) / 3u) << shift;
            }
            for (unsigned n = 0; n < 16; ++n) {
                const unsigned x = bx * 4u + (n & 3u);
                const unsigned y = by * 4u + n / 4u;
                if (x >= width || y >= height) continue;
                const unsigned selector = (block[n / 4u] >> ((n & 3u) * 2u)) & 3u;
                const bool transparent = selector == 3u && three_colour;
                pixels[std::size_t(y) * width + x] = transparent ? 0u : colours[selector] | 0xFF000000u;
            }
        }
    }
    return pixels;
}

}  // namespace detail

// Throws std::runtime_error when the data is not a texture this decoder knows.
inline std::vector<std::uint32_t> decode(std::span<const std::uint8_t> data, unsigned& width, unsigned& height) {
    const auto header = info(data);
    if (!header) throw std::runtime_error("not a GBIX/UVRT texture");
    width = header->width;
    height = header->height;
    if (header->colour_type == 10) return detail::dxt1(data, width, height);
    const unsigned format = detail::ge_format(header->colour_type);
    const unsigned colour_bytes = format == 3 ? 4u : 2u;
    std::vector<std::uint32_t> pixels(std::size_t(width) * height);
    if (header->image_type == 0x80 || header->image_type == 0x81) {
        const std::size_t row = std::size_t(width) * colour_bytes;
        const auto raw = detail::need(data, 0x20, row * height);
        const bool swizzled = header->image_type == 0x80;
        if (swizzled && row % 16u) throw std::runtime_error("UVR swizzled row is not a multiple of 16 bytes");
        const auto linear = swizzled ? detail::unswizzle(raw, row, height) : std::vector<std::uint8_t>(raw.begin(), raw.end());
        for (std::size_t i = 0; i < pixels.size(); ++i)
            pixels[i] = detail::colour(detail::read_le(linear.data() + i * colour_bytes, colour_bytes), format);
        return pixels;
    }
    unsigned bits = 0;
    if (header->image_type == 0x86 || header->image_type == 0x88) bits = 4;
    else if (header->image_type == 0x8A || header->image_type == 0x8C) bits = 8;
    else throw std::runtime_error("unsupported UVR image type");
    const unsigned colours = 1u << bits;
    const auto table = detail::need(data, 0x20, std::size_t(colours) * colour_bytes);
    std::vector<std::uint32_t> palette(colours);
    for (unsigned i = 0; i < colours; ++i) palette[i] = detail::colour(detail::read_le(table.data() + i * colour_bytes, colour_bytes), format);
    const std::size_t row = std::size_t(width) * bits / 8u;
    if (row % 16u) throw std::runtime_error("UVR indexed row is not a multiple of 16 bytes");
    const auto raw = detail::need(data, 0x20 + std::size_t(colours) * colour_bytes, row * height);
    const auto linear = detail::unswizzle(raw, row, height);
    if (bits == 8) {
        for (std::size_t i = 0; i < pixels.size(); ++i) pixels[i] = palette[linear[i]];
        return pixels;
    }
    for (std::size_t i = 0; i < linear.size(); ++i) {
        pixels[2 * i] = palette[linear[i] & 15u];
        pixels[2 * i + 1] = palette[linear[i] >> 4u];
    }
    return pixels;
}

inline std::vector<std::uint32_t> decode_file(const std::filesystem::path& file, unsigned& width, unsigned& height) {
    std::ifstream input(file, std::ios::binary);
    if (!input) throw std::runtime_error("cannot open UVR texture");
    const std::vector<std::uint8_t> data{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    return decode(data, width, height);
}

}  // namespace kon::uvr
