#pragma once
// Text that the game keeps in its executable (the table that turns UTF-8 text
// into font codes, and the strings converted through it: the save screen, the
// movie editor menus, Tea Time objects, e-mails...). A language pack built by
// tools/kon_langpack.py carries kon_exe_patch.txt next to its std.cpk:
//
//   # comment
//   sha256 <hash of pkon.elf the patch was made from>
//   <segment> <offset hex> <original bytes hex> <replacement bytes hex>
//
// Offsets are relative to the start of the loadable segment. Every original
// must match the loaded image and keep its length, otherwise nothing is
// applied: a pack made from another executable never writes into this one.
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace kon {
struct ExePatchEntry {
    std::uint32_t segment = 0, offset = 0;
    std::vector<std::uint8_t> original, replacement;
};
struct ExePatchFile {
    std::string sha256;
    std::vector<ExePatchEntry> entries;
};

inline bool parse_hex_bytes(const std::string& text, std::vector<std::uint8_t>& out) {
    if (text.size() % 2) return false;
    out.clear(); out.reserve(text.size() / 2);
    const auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (std::size_t n = 0; n < text.size(); n += 2) {
        const int hi = nibble(text[n]), lo = nibble(text[n + 1]);
        if (hi < 0 || lo < 0) return false;
        out.push_back(static_cast<std::uint8_t>(hi * 16 + lo));
    }
    return true;
}

// Returns an empty string on success, otherwise the reason.
inline std::string parse_exe_patch(std::istream& input, ExePatchFile& file) {
    std::string line;
    unsigned number = 0;
    while (std::getline(input, line)) {
        ++number;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line.front() == '#') continue;
        std::istringstream fields(line);
        std::string first;
        fields >> first;
        if (first == "sha256") {
            fields >> file.sha256;
            continue;
        }
        ExePatchEntry entry;
        std::string offset, original, replacement;
        fields >> offset >> original >> replacement;
        try {
            entry.segment = static_cast<std::uint32_t>(std::stoul(first));
            entry.offset = static_cast<std::uint32_t>(std::stoul(offset, nullptr, 16));
        } catch (...) {
            return "line " + std::to_string(number) + ": bad address";
        }
        if (!parse_hex_bytes(original, entry.original) || !parse_hex_bytes(replacement, entry.replacement) ||
            entry.original.empty() || entry.original.size() != entry.replacement.size())
            return "line " + std::to_string(number) + ": bad bytes";
        file.entries.push_back(std::move(entry));
    }
    return {};
}

// Image: segment_runtime_address(n); Memory: contains/load8/store8.
template <class Image, class Memory>
std::string apply_exe_patch(const ExePatchFile& file, const Image& image, Memory& memory) {
    const auto address_of = [&](const ExePatchEntry& entry, std::uint32_t& address) {
        if (entry.segment >= image.segments().size()) return false;
        const auto& segment = image.segments()[entry.segment];
        if (std::uint64_t(entry.offset) + entry.original.size() > segment.memory_size) return false;
        address = image.segment_runtime_address(entry.segment) + entry.offset;
        return memory.contains(address, entry.original.size());
    };
    for (const auto& entry : file.entries) {
        std::uint32_t address = 0;
        if (!address_of(entry, address)) return "address out of the image";
        for (std::size_t n = 0; n < entry.original.size(); ++n)
            if (memory.load8(address + std::uint32_t(n)) != entry.original[n]) return "original bytes differ";
    }
    for (const auto& entry : file.entries) {
        std::uint32_t address = 0;
        (void)address_of(entry, address);
        for (std::size_t n = 0; n < entry.replacement.size(); ++n)
            memory.store8(address + std::uint32_t(n), entry.replacement[n]);
    }
    return {};
}

// Reads and applies the pack's patch; "none" when the pack has none.
template <class Image, class Memory>
std::string apply_exe_patch_file(const std::filesystem::path& path, const std::string& elf_sha256,
                                 const Image& image, Memory& memory) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error)) return "none";
    std::ifstream input(path, std::ios::binary);
    if (!input) return "unreadable";
    ExePatchFile file;
    if (auto problem = parse_exe_patch(input, file); !problem.empty()) return "invalid (" + problem + ")";
    std::string expected = file.sha256, actual = elf_sha256;
    for (auto* text : {&expected, &actual})
        for (auto& c : *text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (expected.empty() || expected != actual) return "skipped (made for another executable)";
    if (auto problem = apply_exe_patch(file, image, memory); !problem.empty()) return "skipped (" + problem + ")";
    return "applied " + std::to_string(file.entries.size());
}
}  // namespace kon
