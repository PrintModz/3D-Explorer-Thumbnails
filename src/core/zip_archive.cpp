#include "zip_archive.h"

#include <algorithm>

#include "inflate.h"

namespace e3dt {
namespace {

constexpr uint64_t kMaxDirectorySize = 64ull << 20;
constexpr uint64_t kMaxEntries = 100000;
constexpr uint64_t kMaxEntrySize = 8ull << 30;

[[noreturn]] void corrupt(const char* what) { throw ModelError(LoadError::Corrupt, what); }

uint16_t u16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | p[1] << 8); }
uint32_t u32(const uint8_t* p) { return u16(p) | static_cast<uint32_t>(u16(p + 2)) << 16; }
uint64_t u64(const uint8_t* p) { return u32(p) | static_cast<uint64_t>(u32(p + 4)) << 32; }

void readExact(IByteSource& s, uint64_t offset, void* dst, size_t n) {
    if (s.readAt(offset, dst, n) != n) corrupt("zip: unexpected end of file");
}

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }

class RangeReader final : public IByteReader {
public:
    RangeReader(IByteSource& s, uint64_t offset, uint64_t size) : source_(s), offset_(offset), left_(size) {}
    size_t read(void* dst, size_t n) override {
        n = static_cast<size_t>(std::min<uint64_t>(n, left_));
        if (n == 0) return 0;
        const size_t got = source_.readAt(offset_, dst, n);
        offset_ += got;
        left_ -= got;
        return got;
    }

private:
    IByteSource& source_;
    uint64_t offset_, left_;
};

// Entpackt und prüft dabei Größe und CRC-32.
class EntryReader final : public IByteReader {
public:
    EntryReader(IByteSource& s, uint64_t dataOffset, const ZipArchive::Entry& e)
        : raw_(s, dataOffset, e.compressedSize), expectedSize_(e.uncompressedSize), expectedCrc_(e.crc) {
        if (e.method == 8) inflate_ = std::make_unique<InflateReader>(raw_);
    }
    size_t read(void* dst, size_t n) override {
        if (n == 0) return 0;
        const size_t got = inflate_ ? inflate_->read(dst, n) : raw_.read(dst, n);
        total_ += got;
        if (total_ > expectedSize_) corrupt("zip: entry larger than declared");
        crc_ = crc32(crc_, dst, got);
        if (got == 0 && (total_ != expectedSize_ || crc_ != expectedCrc_)) corrupt("zip: checksum mismatch");
        return got;
    }

private:
    RangeReader raw_;
    std::unique_ptr<InflateReader> inflate_;
    uint64_t expectedSize_, total_ = 0;
    uint32_t expectedCrc_, crc_ = 0;
};

}  // namespace

ZipArchive::ZipArchive(IByteSource& source) : source_(source) {
    const uint64_t size = source.size();
    if (size < 22) corrupt("zip: file too small");

    // "End of central directory" am Dateiende suchen.
    std::vector<uint8_t> tail(static_cast<size_t>(std::min<uint64_t>(size, 22 + 65535)));
    const uint64_t tailOffset = size - tail.size();
    readExact(source, tailOffset, tail.data(), tail.size());
    ptrdiff_t pos = static_cast<ptrdiff_t>(tail.size()) - 22;
    while (pos >= 0 && u32(&tail[static_cast<size_t>(pos)]) != 0x06054b50) --pos;
    if (pos < 0) corrupt("zip: end of central directory not found");
    const uint8_t* eocd = &tail[static_cast<size_t>(pos)];
    uint64_t count = u16(eocd + 10), dirSize = u32(eocd + 12), dirOffset = u32(eocd + 16);

    const uint64_t eocdOffset = tailOffset + static_cast<uint64_t>(pos);
    if ((count == 0xFFFF || dirSize == 0xFFFFFFFF || dirOffset == 0xFFFFFFFF) && eocdOffset >= 20) {
        uint8_t loc[20];
        readExact(source, eocdOffset - 20, loc, sizeof loc);
        if (u32(loc) == 0x07064b50) {
            uint8_t e64[56];
            readExact(source, u64(loc + 8), e64, sizeof e64);
            if (u32(e64) != 0x06064b50) corrupt("zip64: bad record");
            count = u64(e64 + 32);
            dirSize = u64(e64 + 40);
            dirOffset = u64(e64 + 48);
        }
    }
    if (dirOffset > size || dirSize > size - dirOffset) corrupt("zip: central directory out of range");
    if (dirSize > kMaxDirectorySize || count > kMaxEntries)
        throw ModelError(LoadError::TooLarge, "zip: directory too large");

    std::vector<uint8_t> dir(static_cast<size_t>(dirSize));
    readExact(source, dirOffset, dir.data(), dir.size());
    size_t p = 0;
    for (uint64_t i = 0; i < count; ++i) {
        if (dir.size() - p < 46 || u32(&dir[p]) != 0x02014b50) corrupt("zip: bad central directory");
        const uint8_t* h = &dir[p];
        const size_t nameLen = u16(h + 28), extraLen = u16(h + 30), commentLen = u16(h + 32);
        if (dir.size() - p - 46 < nameLen + extraLen + commentLen) corrupt("zip: bad central directory");
        Entry e;
        e.flags = u16(h + 8);
        e.method = u16(h + 10);
        e.crc = u32(h + 16);
        e.compressedSize = u32(h + 20);
        e.uncompressedSize = u32(h + 24);
        e.headerOffset = u32(h + 42);
        e.name.assign(reinterpret_cast<const char*>(h + 46), nameLen);
        std::replace(e.name.begin(), e.name.end(), '\\', '/');
        e.name.erase(0, std::min(e.name.find_first_not_of('/'), e.name.size()));

        const uint8_t* x = h + 46 + nameLen;
        const uint8_t* xEnd = x + extraLen;
        while (xEnd - x >= 4) {
            const size_t fieldLen = u16(x + 2);
            if (static_cast<size_t>(xEnd - x - 4) < fieldLen) break;
            if (u16(x) == 1) {  // ZIP64-Erweiterung
                const uint8_t* f = x + 4;
                const uint8_t* fEnd = f + fieldLen;
                for (uint64_t* v : {&e.uncompressedSize, &e.compressedSize, &e.headerOffset})
                    if (*v == 0xFFFFFFFF && fEnd - f >= 8) {
                        *v = u64(f);
                        f += 8;
                    }
            }
            x += 4 + fieldLen;
        }
        entries_.push_back(std::move(e));
        p += 46 + nameLen + extraLen + commentLen;
    }
}

const ZipArchive::Entry* ZipArchive::find(std::string_view name) const {
    while (!name.empty() && name.front() == '/') name.remove_prefix(1);
    for (const Entry& e : entries_)
        if (e.name.size() == name.size() &&
            std::equal(name.begin(), name.end(), e.name.begin(), [](char a, char b) { return lower(a) == lower(b); }))
            return &e;
    return nullptr;
}

std::unique_ptr<IByteReader> ZipArchive::open(const Entry& e) const {
    if (e.flags & 1) throw ModelError(LoadError::Unsupported, "zip: encrypted entry");
    if (e.method != 0 && e.method != 8) throw ModelError(LoadError::Unsupported, "zip: unsupported method");
    if (e.uncompressedSize > kMaxEntrySize) throw ModelError(LoadError::TooLarge, "zip: entry too large");
    uint8_t h[30];
    readExact(source_, e.headerOffset, h, sizeof h);
    if (u32(h) != 0x04034b50) corrupt("zip: bad local header");
    const uint64_t data = e.headerOffset + 30 + u16(h + 26) + u16(h + 28);
    if (data > source_.size() || e.compressedSize > source_.size() - data) corrupt("zip: entry out of range");
    return std::make_unique<EntryReader>(source_, data, e);
}

std::vector<uint8_t> ZipArchive::readAll(const Entry& e, size_t maxSize) const {
    if (e.uncompressedSize > maxSize) throw ModelError(LoadError::TooLarge, "zip: entry too large");
    auto reader = open(e);
    std::vector<uint8_t> data;
    uint8_t buf[16384];
    while (const size_t n = reader->read(buf, sizeof buf)) data.insert(data.end(), buf, buf + n);
    return data;
}

}  // namespace e3dt
