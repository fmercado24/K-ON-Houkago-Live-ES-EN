// Disc textures (native_uvr.hpp) and enlarged texture replacements keyed by
// the original pixels (native_mods.hpp), as the PS3 HD textures use them.
#include "native_mods.hpp"
#include "native_uvr.hpp"
#include "test_directory.hpp"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

void put16(std::vector<std::uint8_t>& out, std::size_t at, unsigned value) {
    out[at] = std::uint8_t(value);
    out[at + 1] = std::uint8_t(value >> 8);
}

void put32(std::vector<std::uint8_t>& out, std::size_t at, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) out[at + i] = std::uint8_t(value >> (8u * i));
}

std::vector<std::uint8_t> header(unsigned colour_type, unsigned image_type, unsigned width, unsigned height) {
    std::vector<std::uint8_t> out(0x20);
    std::memcpy(out.data(), "GBIX", 4);
    std::memcpy(out.data() + 16, "UVRT", 4);
    out[0x18] = std::uint8_t(colour_type);
    out[0x19] = std::uint8_t(image_type);
    put16(out, 0x1C, width);
    put16(out, 0x1E, height);
    return out;
}

// GE swizzle: 16-byte by 8-row blocks, as kon_text.swizzle writes them.
std::vector<std::uint8_t> swizzle(const std::vector<std::uint8_t>& linear, std::size_t row_bytes, unsigned height) {
    std::vector<std::uint8_t> out;
    for (unsigned block_row = 0; block_row < height / 8u; ++block_row) {
        for (std::size_t block = 0; block < row_bytes / 16u; ++block) {
            for (unsigned y = 0; y < 8u; ++y) {
                const std::size_t from = (std::size_t(block_row) * 8u + y) * row_bytes + block * 16u;
                out.insert(out.end(), linear.begin() + std::ptrdiff_t(from), linear.begin() + std::ptrdiff_t(from + 16));
            }
        }
    }
    return out;
}

std::uint32_t palette_colour(unsigned index, unsigned tint) {
    return 0xFF000000u | ((index * 0x010203u + tint) & 0x00FFFFFFu);
}

// 8-bit indexed, ABGR8888 palette, swizzled: index (x + 7y) & 255.
std::vector<std::uint8_t> indexed8(unsigned width, unsigned height, unsigned tint, bool hd) {
    auto out = header(hd ? 0x23 : 0x03, hd ? 0xAC : 0x8C, width, height);
    for (unsigned i = 0; i < 256; ++i) {
        out.resize(out.size() + 4);
        put32(out, out.size() - 4, palette_colour(i, tint));
    }
    std::vector<std::uint8_t> linear(std::size_t(width) * height);
    for (unsigned y = 0; y < height; ++y)
        for (unsigned x = 0; x < width; ++x) linear[std::size_t(y) * width + x] = std::uint8_t((x + 7u * y) & 255u);
    const auto data = swizzle(linear, width, height);
    out.insert(out.end(), data.begin(), data.end());
    return out;
}

// FNV-1a of the decoded pixels, as native_glyphs.hpp texture_hash.
std::uint64_t pixel_hash(const std::vector<std::uint32_t>& pixels, unsigned width, unsigned height) {
    std::uint64_t hash = 1469598103934665603ull ^ (std::uint64_t(width) << 32) ^ height;
    for (const auto p : pixels) {
        hash ^= p;
        hash *= 1099511628211ull;
    }
    return hash;
}

void write(const std::filesystem::path& file, const std::vector<std::uint8_t>& data) {
    std::filesystem::create_directories(file.parent_path());
    std::ofstream out(file, std::ios::binary);
    out.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
}

// Only the 54-byte header: the test decoder below never reads the pixels.
std::vector<std::uint8_t> bmp_header(unsigned width, unsigned height) {
    std::vector<std::uint8_t> out(54);
    out[0] = 'B';
    out[1] = 'M';
    put32(out, 18, width);
    put32(out, 22, std::uint32_t(-std::int32_t(height)));
    return out;
}

std::vector<std::uint32_t> flat_green(const std::filesystem::path& file, unsigned& width, unsigned& height) {
    const auto size = kon::TextureMods::image_size(file);
    width = size.first;
    height = size.second;
    return std::vector<std::uint32_t>(std::size_t(width) * height, 0xFF00FF00u);
}

void decoding() {
    unsigned width = 0;
    unsigned height = 0;

    const auto eight = indexed8(32, 8, 0, false);
    auto pixels = kon::uvr::decode(eight, width, height);
    require(width == 32 && height == 8 && pixels.size() == 256, "8-bit size");
    require(pixels[0] == palette_colour(0, 0) && pixels[17] == palette_colour(17, 0), "8-bit first row (unswizzled)");
    require(pixels[3 * 32 + 20] == palette_colour(41, 0), "8-bit second block");
    // Shared with tools/tests/test_ps3_hd.py: the same texture hashes the same there.
    require(pixel_hash(pixels, width, height) == 0x98cead6be371fc4bull, "8-bit pixel hash");
    require(kon::uvr::decode(indexed8(32, 8, 0, true), width, height) == pixels, "PS3 HD flag changes the decoding");

    auto four = header(0x02, 0x86, 64, 8);
    for (unsigned i = 0; i < 16; ++i) {
        four.resize(four.size() + 2);
        put16(four, four.size() - 2, 0xF000u | i * 0x111u);
    }
    std::vector<std::uint8_t> nibbles(32 * 8);
    for (std::size_t i = 0; i < nibbles.size(); ++i) nibbles[i] = std::uint8_t((i & 15u) | ((i + 1u) & 15u) << 4u);
    const auto swizzled = swizzle(nibbles, 32, 8);
    four.insert(four.end(), swizzled.begin(), swizzled.end());
    pixels = kon::uvr::decode(four, width, height);
    require(width == 64 && pixels.size() == 512, "4-bit size");
    require(pixels[0] == 0xFF000000u && pixels[1] == 0xFF111111u && pixels[3 * 64 + 2] == 0xFF111111u,
            "4-bit palette and nibble order");

    auto direct = header(0x01, 0x81, 4, 2);
    const unsigned words[8]{0xF800, 0x07E0, 0x001F, 0xFFFF, 0, 0x8410, 0xF800, 0x001F};
    for (const unsigned word : words) {
        direct.resize(direct.size() + 2);
        put16(direct, direct.size() - 2, word);
    }
    pixels = kon::uvr::decode(direct, width, height);
    require(pixels.size() == 8 && pixels[0] == 0xFFFF0000u && pixels[1] == 0xFF00FF00u && pixels[2] == 0xFF0000FFu
            && pixels[3] == 0xFFFFFFFFu && pixels[4] == 0xFF000000u, "BGR565 linear");

    auto block = header(0x0A, 0x80, 4, 4);
    const std::uint8_t four_colour[8]{0xE4, 0, 0, 0, 0x00, 0xF8, 0x1F, 0x00};
    block.insert(block.end(), four_colour, four_colour + 8);
    pixels = kon::uvr::decode(block, width, height);
    require(pixels[0] == 0xFF0000F8u && pixels[1] == 0xFFF80000u && pixels[2] == 0xFF5200A5u && pixels[3] == 0xFFA50052u
            && pixels[4] == 0xFF0000F8u, "DXT1 four colours");
    block[0x24] = 0x1F;
    block[0x25] = 0x00;
    block[0x26] = 0x00;
    block[0x27] = 0xF8;
    pixels = kon::uvr::decode(block, width, height);
    require(pixels[3] == 0u && pixels[2] == 0xFF7C007Cu, "DXT1 three colours and transparency");

    auto truncated = eight;
    truncated.resize(truncated.size() - 1);
    bool rejected = false;
    try {
        (void)kon::uvr::decode(truncated, width, height);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    require(rejected, "Truncated texture accepted");
    require(!kon::uvr::info(std::vector<std::uint8_t>(0x20, 0)), "Texture without header accepted");
}

void replacements() {
    const kon::test::TestDirectory sandbox;
    const auto root = sandbox.path();
    unsigned width = 0;
    unsigned height = 0;
    const auto original = kon::uvr::decode(indexed8(32, 8, 0, false), width, height);
    const auto hash = pixel_hash(original, 32, 8);
    char name[32];
    std::snprintf(name, sizeof name, "%016llx", static_cast<unsigned long long>(hash));
    const std::string stem = name;

    write(root / "language/textures" / (stem + ".bmp"), bmp_header(32, 8));
    write(root / "hd/textures" / (stem + ".uvr"), indexed8(64, 16, 1, true));
    write(root / "newer/textures" / (stem + ".uvr"), indexed8(64, 16, 2, true));
    auto broken = indexed8(64, 16, 3, true);
    broken.resize(0x20 + 1024 + 100);
    write(root / "broken/textures" / (stem + ".uvr"), broken);
    std::vector<std::uint8_t> png{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n', 0, 0, 0, 13, 'I', 'H', 'D', 'R', 0, 0, 0, 64, 0, 0, 0, 16};
    write(root / "size.png", png);
    require(kon::TextureMods::image_size(root / "size.png") == std::pair<unsigned, unsigned>(64, 16), "PNG size");
    require(kon::TextureMods::image_size(root / "language/textures" / (stem + ".bmp")) == std::pair<unsigned, unsigned>(32, 8),
            "BMP size");

    auto& mods = kon::TextureMods::instance();
    require(mods.load({{"language", root / "language", true}, {"hd", root / "hd", true}}, &flat_green) == 2, "Index of both copies");
    const auto same = mods.find(hash, 32, 8);
    require(same && (*same)[0] == 0xFF00FF00u, "The translated (same-size) copy comes first");
    require(!mods.find(hash, 64, 16), "An enlarged copy is not a same-size replacement");

    auto key = mods.enlargement(hash, 32, 8);
    require(key.id == hash && key.by_pixels, "Enlarged copy by the original pixels");
    unsigned factor = 0;
    auto pixels = mods.enlarged(key, 32, 8, factor);
    require(pixels && factor == 2 && pixels->size() == 64u * 16u && (*pixels)[0] == palette_colour(0, 1), "2x copy pixels");
    require(mods.enlargement(hash, 16, 4).id && !mods.enlargement(hash, 16, 16).id && !mods.enlargement(hash + 1, 32, 8).id,
            "4x, other sizes and other hashes");

    mods.load({{"hd", root / "hd", true}, {"newer", root / "newer", true}, {"broken", root / "broken", true}}, &flat_green);
    require(!mods.find(hash, 32, 8), "No same-size copy left");
    key = mods.enlargement(hash, 32, 8);
    require(!mods.enlarged(key, 32, 8, factor), "A broken copy must not be drawn");
    key = mods.enlargement(hash, 32, 8);
    pixels = mods.enlarged(key, 32, 8, factor);
    require(pixels && (*pixels)[0] == palette_colour(0, 2), "After a broken copy, the next newest folder wins");
    mods.load({}, &flat_green);
}

}  // namespace

int main() {
    try {
        decoding();
        replacements();
        std::cout << "PASS native_uvr_test: disc and PS3 HD textures, enlarged replacements by pixels\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL native_uvr_test: " << error.what() << '\n';
        return 1;
    }
}
