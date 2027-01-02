// Takes PSP_GAME/USRDIR/std.cpk out of the player's PS3 disc of
// K-On! Houkago Live!! HD Ver., so tools/kon_ps3_hd.py can pair
// its HD textures with the PSP ones. Nothing of the game is in this file.
//
//   kon-ps3-extract <PS3 disc image (.iso)> <output std.cpk>
//
// The disc holds the game as a package, PS3_EXTRA/D000/DATA000.PKG (over
// 1 GB, so the ISO 9660 directory splits it in several extents). Its items
// are ciphered with AES-128-CTR under one of the two keys of retail packages
// (PSP content has its own). One item is a PSP EBOOT.PBP with an NPUMDIMG: the whole PSP disc image with
// the HD textures, in LZR-compressed and AMCTRL-ciphered blocks. It is read
// the way PPSSPP reads these images (NPDRMDemoBlockDevice): the version key
// comes from the header's MAC. libkirk and libLZR come from pspdecrypt 1.0
// (GPLv3), fetched by tools/build_ps3_extract.py.
//
// This file is MIT like the rest of the repository; the program linked with
// libkirk and libLZR is distributed under the GPLv3.
//
// Prints "progress <0-1>" lines while copying. Exit codes: 0 done, 3 the image
// is not that PS3 disc (reason on the last line), 1 any other failure.
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

extern "C" {
#include "libkirk/AES.h"
#include "libkirk/amctrl.h"
#include "libkirk/kirk_engine.h"
#include "libLZR.h"
}

namespace {

constexpr std::uint32_t kSector = 2048;

// The image given is not the PS3 disc (exit code 3).
struct WrongDisc : std::runtime_error {
    using std::runtime_error::runtime_error;
};

std::uint32_t le32(const std::uint8_t* p) {
    return std::uint32_t(p[0]) | std::uint32_t(p[1]) << 8 | std::uint32_t(p[2]) << 16 | std::uint32_t(p[3]) << 24;
}

std::uint32_t be32(const std::uint8_t* p) {
    return std::uint32_t(p[0]) << 24 | std::uint32_t(p[1]) << 16 | std::uint32_t(p[2]) << 8 | std::uint32_t(p[3]);
}

std::uint64_t be64(const std::uint8_t* p) {
    return std::uint64_t(be32(p)) << 32 | be32(p + 4);
}

class File {
public:
    File(const std::string& path, const char* mode) : file_(std::fopen(path.c_str(), mode)) {
        if (!file_) throw std::runtime_error("cannot open " + path + ": " + std::strerror(errno));
    }
    ~File() {
        if (file_) std::fclose(file_);
    }
    File(const File&) = delete;
    File& operator=(const File&) = delete;

    void read_at(std::uint64_t offset, void* out, std::size_t size) {
#ifdef _WIN32
        const bool moved = _fseeki64(file_, static_cast<__int64>(offset), SEEK_SET) == 0;
#else
        const bool moved = fseeko(file_, static_cast<off_t>(offset), SEEK_SET) == 0;
#endif
        if (!moved || std::fread(out, 1, size, file_) != size) throw WrongDisc("the disc image is shorter than its directory says");
    }
    void write(const void* data, std::size_t size) {
        if (std::fwrite(data, 1, size, file_) != size) throw std::runtime_error(std::string("cannot write: ") + std::strerror(errno));
    }
    void close() {
        const bool failed = std::fclose(file_) != 0;
        file_ = nullptr;
        if (failed) throw std::runtime_error("cannot finish writing the output");
    }

private:
    std::FILE* file_;
};

// Sectors of 2048 bytes, from the PS3 disc image or from the PSP image inside it.
class Sectors {
public:
    virtual ~Sectors() = default;
    virtual void read(std::uint32_t lba, std::uint32_t count, std::uint8_t* out) = 0;
};

class ImageSectors : public Sectors {
public:
    explicit ImageSectors(File& file) : file_(file) {}
    void read(std::uint32_t lba, std::uint32_t count, std::uint8_t* out) override {
        file_.read_at(std::uint64_t(lba) * kSector, out, std::size_t(count) * kSector);
    }

private:
    File& file_;
};

struct Extent {
    std::uint32_t lba = 0;
    std::uint32_t size = 0;
};

// ISO 9660 directories (the primary volume descriptor's tree). A file over
// 4 GB-1 or split by the mastering tool has one record per extent, each but
// the last with the multi-extent flag (0x80).
class Iso9660 {
public:
    explicit Iso9660(Sectors& sectors) : sectors_(sectors) {
        std::uint8_t volume[kSector];
        sectors_.read(16, 1, volume);
        if (volume[0] != 1 || std::memcmp(volume + 1, "CD001", 5) != 0) throw WrongDisc("not an ISO 9660 disc image");
        root_ = {le32(volume + 156 + 2), le32(volume + 156 + 10)};
    }

    // Extents of a file such as "PS3_EXTRA/D000/DATA000.PKG" (any case); empty if missing.
    std::vector<Extent> find(const std::string& path) {
        Extent directory = root_;
        std::size_t start = 0;
        for (;;) {
            const auto slash = path.find('/', start);
            const auto name = path.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
            const auto found = entries(directory, name);
            if (found.empty()) return {};
            if (slash == std::string::npos) return found;
            directory = found.front();
            start = slash + 1;
        }
    }

private:
    static bool same_name(const std::uint8_t* record_name, std::size_t length, const std::string& wanted) {
        std::size_t end = 0;
        while (end < length && record_name[end] != ';') ++end;
        if (end != wanted.size()) return false;
        for (std::size_t i = 0; i < end; ++i) {
            const auto a = static_cast<unsigned char>(record_name[i]);
            const auto b = static_cast<unsigned char>(wanted[i]);
            if (std::toupper(a) != std::toupper(b)) return false;
        }
        return true;
    }

    std::vector<Extent> entries(const Extent& directory, const std::string& name) {
        if (directory.size > 64u * 1024u * 1024u) throw WrongDisc("a directory of the disc image is too large");
        const std::uint32_t count = (directory.size + kSector - 1) / kSector;
        std::vector<std::uint8_t> data(std::size_t(count) * kSector);
        sectors_.read(directory.lba, count, data.data());
        std::vector<Extent> found;
        std::size_t at = 0;
        while (at < directory.size) {
            const std::uint8_t length = data[at];
            if (length == 0) {
                at = (at / kSector + 1) * kSector;
                continue;
            }
            if (length < 34 || at + length > data.size()) throw WrongDisc("a directory of the disc image is damaged");
            const std::uint8_t* record = data.data() + at;
            const std::uint8_t name_length = record[32];
            if (33u + name_length <= length && same_name(record + 33, name_length, name)) {
                found.push_back({le32(record + 2), le32(record + 10)});
                if (!(record[25] & 0x80)) return found;
            }
            at += length;
        }
        return found;
    }

    Sectors& sectors_;
    Extent root_;
};

// The package as one run of bytes over its extents in the disc image.
class ExtentBytes {
public:
    ExtentBytes(File& file, std::vector<Extent> extents) : file_(file), extents_(std::move(extents)) {
        for (const auto& extent : extents_) size_ += extent.size;
    }
    std::uint64_t size() const { return size_; }
    void read(std::uint64_t offset, std::uint8_t* out, std::size_t size) {
        if (offset > size_ || size > size_ - offset) throw WrongDisc("the package is shorter than it says");
        std::uint64_t base = 0;
        for (const auto& extent : extents_) {
            if (size == 0) return;
            const std::uint64_t end = base + extent.size;
            if (offset < end) {
                const std::uint64_t inside = offset - base;
                const std::size_t piece = static_cast<std::size_t>(std::min<std::uint64_t>(size, extent.size - inside));
                file_.read_at(std::uint64_t(extent.lba) * kSector + inside, out, piece);
                out += piece;
                offset += piece;
                size -= piece;
            }
            base = end;
        }
    }

private:
    File& file_;
    std::vector<Extent> extents_;
    std::uint64_t size_ = 0;
};

// A retail PS3 package: header, then the item table and the items, all
// ciphered with AES-128-CTR (counter = the header's IV + 16-byte block number
// from the start of the data). The table and PS3 items use the PS3 key;
// items flagged as PSP content (0x10000000), the PSP key.
class Package {
public:
    struct Item {
        std::uint64_t offset = 0;  // from the start of the data
        std::uint64_t size = 0;
        bool psp = false;
    };

    explicit Package(ExtentBytes& bytes) : bytes_(bytes) {
        std::uint8_t header[0x80];
        bytes_.read(0, header, sizeof header);
        if (be32(header) != 0x7F504B47u) throw WrongDisc("the disc has no game package");
        if ((header[4] & 0x80) == 0) throw WrongDisc("the game package is not a retail one");
        item_count_ = be32(header + 0x14);
        data_offset_ = be64(header + 0x20);
        data_size_ = be64(header + 0x28);
        std::memcpy(iv_, header + 0x70, 16);
        if (item_count_ == 0 || item_count_ > 4096 || data_offset_ > bytes_.size() || data_size_ > bytes_.size() - data_offset_)
            throw WrongDisc("the game package header is damaged");
        // The keys of retail packages (public: RPCS3, pkg2zip and psdevwiki list them).
        static const std::uint8_t ps3_key[16]{0x2E, 0x7B, 0x71, 0xD7, 0xC9, 0xC9, 0xA1, 0x4E,
                                              0xA3, 0x22, 0x1F, 0x18, 0x88, 0x28, 0xB8, 0xF8};
        static const std::uint8_t psp_key[16]{0x07, 0xF2, 0xC6, 0x82, 0x90, 0xB5, 0x0D, 0x2C,
                                              0x33, 0x81, 0x8D, 0x70, 0x9B, 0x60, 0xE6, 0x2B};
        AES_set_key(&ps3_, ps3_key, 128);
        AES_set_key(&psp_, psp_key, 128);
    }

    std::vector<Item> items() {
        std::vector<std::uint8_t> table(std::size_t(item_count_) * 32);
        read_data(0, table.data(), table.size(), ps3_);
        std::vector<Item> result;
        for (std::uint32_t i = 0; i < item_count_; ++i) {
            const std::uint8_t* entry = table.data() + std::size_t(i) * 32;
            const Item item{be64(entry + 8), be64(entry + 16), (be32(entry + 24) & 0x10000000u) != 0};
            if (item.offset > data_size_ || item.size > data_size_ - item.offset) throw WrongDisc("an item of the game package is damaged");
            result.push_back(item);
        }
        return result;
    }

    void read(const Item& item, std::uint64_t offset, std::uint8_t* out, std::size_t size) {
        if (offset > item.size || size > item.size - offset) throw WrongDisc("read past an item of the game package");
        read_data(item.offset + offset, out, size, item.psp ? psp_ : ps3_);
    }

private:
    void read_data(std::uint64_t offset, std::uint8_t* out, std::size_t size, AES_ctx& aes) {
        bytes_.read(data_offset_ + offset, out, size);
        std::uint64_t block = offset / 16;
        std::size_t skip = static_cast<std::size_t>(offset % 16);
        std::size_t done = 0;
        while (done < size) {
            std::uint8_t counter[16];
            std::memcpy(counter, iv_, 16);
            std::uint64_t carry = block;
            for (int i = 15; i >= 0 && carry; --i) {
                const unsigned sum = counter[i] + unsigned(carry & 0xFF);
                counter[i] = std::uint8_t(sum);
                carry = (carry >> 8) + (sum >> 8);
            }
            std::uint8_t stream[16];
            AES_encrypt(&aes, counter, stream);
            for (std::size_t i = skip; i < 16 && done < size; ++i) out[done++] ^= stream[i];
            skip = 0;
            ++block;
        }
    }

    ExtentBytes& bytes_;
    AES_ctx ps3_{};
    AES_ctx psp_{};
    std::uint32_t item_count_ = 0;
    std::uint64_t data_offset_ = 0;
    std::uint64_t data_size_ = 0;
    std::uint8_t iv_[16]{};
};

// The PSP disc image of an EBOOT.PBP's NPUMDIMG, sector by sector.
class NpumdImage : public Sectors {
public:
    NpumdImage(Package& package, Package::Item item) : package_(package), item_(item) {
        std::uint8_t pbp[0x28];
        package_.read(item_, 0, pbp, sizeof pbp);
        psar_ = le32(pbp + 0x24);
        std::uint8_t header[0x100];
        if (psar_ >= item_.size) throw WrongDisc("the PSP game of the package is damaged");
        package_.read(item_, psar_, header, sizeof header);
        if (std::memcmp(header, "NPUMDIMG", 8) != 0) throw WrongDisc("the package has no PSP disc image");
        MAC_KEY mac;
        sceDrmBBMacInit(&mac, 3);
        sceDrmBBMacUpdate(&mac, header, 0xC0);
        bbmac_getkey(&mac, header + 0xC0, version_key_);
        std::memcpy(header_key_, header + 0xA0, 16);
        CIPHER_KEY cipher;
        sceDrmBBCipherInit(&cipher, 1, 2, header_key_, version_key_, 0);
        sceDrmBBCipherUpdate(&cipher, header + 0x40, 0x60);
        sceDrmBBCipherFinal(&cipher);
        const std::uint32_t lba_start = le32(header + 0x54);
        const std::uint32_t lba_end = le32(header + 0x64);
        block_lbas_ = le32(header + 0x0C);
        if (lba_end < lba_start || block_lbas_ == 0 || block_lbas_ > 64) throw WrongDisc("the PSP disc image header is damaged");
        lba_count_ = lba_end - lba_start + 1;
        const std::uint32_t blocks = (lba_count_ + block_lbas_ - 1) / block_lbas_;
        table_.resize(blocks);
        std::vector<std::uint8_t> raw(std::size_t(blocks) * 32);
        package_.read(item_, std::uint64_t(psar_) + le32(header + 0x6C), raw.data(), raw.size());
        for (std::uint32_t i = 0; i < blocks; ++i) {
            std::uint32_t w[8];
            for (int k = 0; k < 8; ++k) w[k] = le32(raw.data() + std::size_t(i) * 32 + std::size_t(k) * 4);
            // The last four words are XORed with the MAC words.
            table_[i].offset = w[4] ^ (w[2] ^ w[3]);
            table_[i].size = w[5] ^ (w[1] ^ w[2]);
            table_[i].flags = w[6] ^ (w[0] ^ w[3]);
        }
        packed_.resize(std::size_t(block_lbas_) * kSector);
        plain_.resize(packed_.size());
    }

    std::uint32_t sectors() const { return lba_count_; }

    void read(std::uint32_t lba, std::uint32_t count, std::uint8_t* out) override {
        while (count) {
            if (lba >= lba_count_) throw WrongDisc("read past the PSP disc image");
            const std::uint32_t block = lba / block_lbas_;
            load(block);
            const std::uint32_t inside = lba % block_lbas_;
            const std::uint32_t piece = std::min(count, block_lbas_ - inside);
            std::memcpy(out, plain_.data() + std::size_t(inside) * kSector, std::size_t(piece) * kSector);
            out += std::size_t(piece) * kSector;
            lba += piece;
            count -= piece;
        }
    }

private:
    struct Block {
        std::uint32_t offset = 0;
        std::uint32_t size = 0;
        std::uint32_t flags = 0;
    };

    void load(std::uint32_t block) {
        if (block == loaded_) return;
        const Block& entry = table_[block];
        const std::uint32_t block_size = static_cast<std::uint32_t>(packed_.size());
        if (entry.size == 0 || entry.size > block_size) throw WrongDisc("a block of the PSP disc image is damaged");
        package_.read(item_, std::uint64_t(psar_) + entry.offset, packed_.data(), entry.size);
        if ((entry.flags & 4) == 0) {
            CIPHER_KEY cipher;
            sceDrmBBCipherInit(&cipher, 1, 2, header_key_, version_key_, entry.offset >> 4);
            sceDrmBBCipherUpdate(&cipher, packed_.data(), static_cast<int>(entry.size));
            sceDrmBBCipherFinal(&cipher);
        }
        if (entry.size < block_size) {
            const int size = LZRDecompress(plain_.data(), block_size, packed_.data(), packed_.data() + entry.size);
            if (size != static_cast<int>(block_size)) throw WrongDisc("a block of the PSP disc image does not decompress");
        } else {
            std::memcpy(plain_.data(), packed_.data(), block_size);
        }
        loaded_ = block;
    }

    Package& package_;
    Package::Item item_;
    std::uint32_t psar_ = 0;
    std::uint8_t version_key_[16]{};
    std::uint8_t header_key_[16]{};
    std::uint32_t block_lbas_ = 0;
    std::uint32_t lba_count_ = 0;
    std::vector<Block> table_;
    std::vector<std::uint8_t> packed_;
    std::vector<std::uint8_t> plain_;
    std::uint32_t loaded_ = 0xFFFFFFFFu;
};

// The package item that holds a PSP EBOOT.PBP ("\0PBP") with an NPUMDIMG.
Package::Item find_psp_game(Package& package) {
    for (const auto& item : package.items()) {
        if (item.size < 0x28) continue;
        std::uint8_t magic[4];
        package.read(item, 0, magic, 4);
        if (std::memcmp(magic, "\0PBP", 4) == 0) return item;
    }
    throw WrongDisc("the game package has no PSP game: is this the PS3 disc of K-On! Houkago Live!! HD Ver.?");
}

void extract(const std::string& disc_path, const std::string& out_path) {
    File disc(disc_path, "rb");
    ImageSectors disc_sectors(disc);
    Iso9660 disc_tree(disc_sectors);
    auto extents = disc_tree.find("PS3_EXTRA/D000/DATA000.PKG");
    if (extents.empty()) throw WrongDisc("PS3_EXTRA/D000/DATA000.PKG is missing: is this the PS3 disc of K-On! Houkago Live!! HD Ver.?");
    ExtentBytes package_bytes(disc, std::move(extents));
    Package package(package_bytes);
    kirk_init();
    NpumdImage psp(package, find_psp_game(package));
    Iso9660 psp_tree(psp);
    const auto found = psp_tree.find("PSP_GAME/USRDIR/std.cpk");
    if (found.size() != 1) throw WrongDisc("the PSP game of the package has no std.cpk");
    const Extent cpk = found.front();
    const std::string partial = out_path + ".partial";
    {
        File out(partial, "wb");
        std::vector<std::uint8_t> buffer(std::size_t(256) * kSector);
        std::uint64_t left = cpk.size;
        std::uint32_t lba = cpk.lba;
        int last_percent = -1;
        while (left) {
            const std::uint32_t sectors = static_cast<std::uint32_t>(std::min<std::uint64_t>(256, (left + kSector - 1) / kSector));
            psp.read(lba, sectors, buffer.data());
            const std::size_t bytes = static_cast<std::size_t>(std::min<std::uint64_t>(left, std::uint64_t(sectors) * kSector));
            if (lba == cpk.lba && std::memcmp(buffer.data(), "CPK ", 4) != 0) throw WrongDisc("the std.cpk of the PS3 disc is not a CPK archive");
            out.write(buffer.data(), bytes);
            left -= bytes;
            lba += sectors;
            const int percent = static_cast<int>(100 - left * 100 / cpk.size);
            if (percent != last_percent) {
                std::printf("progress %.2f\n", percent / 100.0);
                std::fflush(stdout);
                last_percent = percent;
            }
        }
        out.close();
    }
    std::remove(out_path.c_str());
    if (std::rename(partial.c_str(), out_path.c_str()) != 0) throw std::runtime_error("cannot rename the output into place");
    std::printf("std.cpk %u bytes\n", cpk.size);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::fprintf(stderr, "usage: kon-ps3-extract <PS3 disc image> <output std.cpk>\n");
        return 2;
    }
    try {
        extract(argv[1], argv[2]);
        return 0;
    } catch (const WrongDisc& error) {
        std::printf("wrong-input ps3 %s\n", error.what());
        return 3;
    } catch (const std::exception& error) {
        std::printf("error %s\n", error.what());
        return 1;
    }
}
