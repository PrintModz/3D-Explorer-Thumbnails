// Lesender ZIP-Zugriff (Stored/Deflate, ZIP64) für 3MF-Container.
#pragma once
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "io.h"

namespace e3dt {

class ZipArchive {
public:
    struct Entry {
        std::string name;  // normalisiert: "/"-getrennt, ohne führenden Schrägstrich
        uint64_t compressedSize = 0;
        uint64_t uncompressedSize = 0;
        uint64_t headerOffset = 0;
        uint32_t crc = 0;
        uint16_t method = 0;
        uint16_t flags = 0;
    };

    explicit ZipArchive(IByteSource& source);

    // Vergleich ohne Beachtung der Groß-/Kleinschreibung, wie von OPC gefordert.
    const Entry* find(std::string_view name) const;
    std::unique_ptr<IByteReader> open(const Entry& entry) const;
    // Liest einen kleinen Eintrag vollständig; wirft TooLarge oberhalb von maxSize.
    std::vector<uint8_t> readAll(const Entry& entry, size_t maxSize) const;
    const std::vector<Entry>& entries() const { return entries_; }

private:
    IByteSource& source_;
    std::vector<Entry> entries_;
};

}  // namespace e3dt
