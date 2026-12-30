// Eigenständiger DEFLATE-Dekomprimierer (RFC 1951) mit konstantem Speicherbedarf.
#pragma once
#include <memory>
#include <vector>

#include "io.h"

namespace e3dt {

uint32_t crc32(uint32_t crc, const void* data, size_t n);

class InflateReader final : public IByteReader {
public:
    explicit InflateReader(IByteReader& compressed);
    size_t read(void* dst, size_t n) override;

private:
    struct Huffman {
        static constexpr int kFastBits = 10;
        uint16_t fast[1 << kFastBits];  // (Symbol << 4) | Länge, 0 = langsamer Pfad
        uint16_t count[16];
        uint16_t symbol[288];
        void build(const uint8_t* lengths, int n);
    };

    void refill();
    uint32_t bits(int n);
    int decode(const Huffman& h);
    void beginBlock();
    void readDynamicTables();
    void produce();

    IByteReader& in_;
    std::vector<uint8_t> inBuf_;
    size_t inPos_ = 0, inEnd_ = 0;
    uint64_t bitBuf_ = 0;
    int bitCount_ = 0;
    int overrun_ = 0;

    std::vector<uint8_t> out_;  // 32 KiB Verlauf + Arbeitsbereich
    size_t outPos_ = 0, outEnd_ = 0;
    enum class State { Header, Stored, Compressed, Done } state_ = State::Header;
    bool lastBlock_ = false;
    uint32_t storedLeft_ = 0;
    Huffman lit_, dist_;
};

}  // namespace e3dt
