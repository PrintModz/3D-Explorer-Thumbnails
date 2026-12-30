#include "inflate.h"

#include <algorithm>
#include <array>

namespace e3dt {
namespace {

constexpr size_t kWindow = 32768;
constexpr size_t kOutSize = kWindow + 131072;
constexpr size_t kInSize = 65536;

[[noreturn]] void corrupt(const char* what) { throw ModelError(LoadError::Corrupt, what); }

constexpr uint16_t kLenBase[] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr uint8_t kLenExtra[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr uint16_t kDistBase[] = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                                  193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr uint8_t kDistExtra[] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                  6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

constexpr std::array<uint32_t, 256> makeCrcTable() {
    std::array<uint32_t, 256> t{};
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t c = i;
        for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        t[i] = c;
    }
    return t;
}
constexpr auto kCrcTable = makeCrcTable();

}  // namespace

uint32_t crc32(uint32_t crc, const void* data, size_t n) {
    const auto* p = static_cast<const uint8_t*>(data);
    crc = ~crc;
    while (n--) crc = kCrcTable[(crc ^ *p++) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

InflateReader::InflateReader(IByteReader& compressed) : in_(compressed), inBuf_(kInSize), out_(kOutSize) {}

void InflateReader::Huffman::build(const uint8_t* lengths, int n) {
    std::fill(std::begin(count), std::end(count), uint16_t{0});
    std::fill(std::begin(fast), std::end(fast), uint16_t{0});
    for (int i = 0; i < n; ++i) ++count[lengths[i]];
    count[0] = 0;
    int left = 1;
    for (int len = 1; len < 16; ++len) {
        left = (left << 1) - count[len];
        if (left < 0) corrupt("inflate: over-subscribed code");
    }
    uint16_t offs[16] = {};
    for (int len = 1; len < 15; ++len) offs[len + 1] = static_cast<uint16_t>(offs[len] + count[len]);
    for (int i = 0; i < n; ++i)
        if (lengths[i]) symbol[offs[lengths[i]]++] = static_cast<uint16_t>(i);

    // Schnelltabelle: Codes bis kFastBits werden mit einem Zugriff aufgelöst.
    int code = 0, index = 0;
    for (int len = 1; len <= kFastBits; ++len) {
        for (int k = 0; k < count[len]; ++k, ++code, ++index) {
            int rev = 0;
            for (int b = 0; b < len; ++b)
                if (code & (1 << b)) rev |= 1 << (len - 1 - b);
            for (int f = rev; f < (1 << kFastBits); f += 1 << len)
                fast[f] = static_cast<uint16_t>((symbol[index] << 4) | len);
        }
        code <<= 1;
    }
}

void InflateReader::refill() {
    while (bitCount_ <= 56) {
        if (inPos_ == inEnd_) {
            inEnd_ = overrun_ ? 0 : in_.read(inBuf_.data(), inBuf_.size());
            inPos_ = 0;
            if (inEnd_ == 0) {
                // Hinter dem Ende werden Nullbits geliefert; ein echter Überlauf wird erkannt.
                overrun_ += 1;
                if (overrun_ > 8) corrupt("inflate: unexpected end of data");
                bitCount_ += 8;
                continue;
            }
        }
        bitBuf_ |= static_cast<uint64_t>(inBuf_[inPos_++]) << bitCount_;
        bitCount_ += 8;
    }
}

uint32_t InflateReader::bits(int n) {
    if (n == 0) return 0;
    if (bitCount_ < n) refill();
    const auto v = static_cast<uint32_t>(bitBuf_ & ((1ull << n) - 1));
    bitBuf_ >>= n;
    bitCount_ -= n;
    return v;
}

int InflateReader::decode(const Huffman& h) {
    if (bitCount_ < 15) refill();
    if (const uint16_t e = h.fast[bitBuf_ & ((1 << Huffman::kFastBits) - 1)]) {
        const int len = e & 15;
        bitBuf_ >>= len;
        bitCount_ -= len;
        return e >> 4;
    }
    int code = 0, first = 0, index = 0;
    for (int len = 1; len < 16; ++len) {
        code |= static_cast<int>((bitBuf_ >> (len - 1)) & 1);
        const int count = h.count[len];
        if (code - count < first) {
            bitBuf_ >>= len;
            bitCount_ -= len;
            return h.symbol[index + (code - first)];
        }
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    corrupt("inflate: invalid code");
}

void InflateReader::readDynamicTables() {
    static constexpr uint8_t kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    const int nlen = static_cast<int>(bits(5)) + 257;
    const int ndist = static_cast<int>(bits(5)) + 1;
    const int ncode = static_cast<int>(bits(4)) + 4;
    if (nlen > 286 || ndist > 30) corrupt("inflate: bad table size");
    uint8_t lengths[320] = {};
    for (int i = 0; i < ncode; ++i) lengths[kOrder[i]] = static_cast<uint8_t>(bits(3));
    lit_.build(lengths, 19);
    uint8_t all[320] = {};
    for (int i = 0; i < nlen + ndist;) {
        const int sym = decode(lit_);
        if (sym < 16) {
            all[i++] = static_cast<uint8_t>(sym);
            continue;
        }
        uint8_t value = 0;
        int repeat;
        if (sym == 16) {
            if (i == 0) corrupt("inflate: repeat without previous length");
            value = all[i - 1];
            repeat = 3 + static_cast<int>(bits(2));
        } else if (sym == 17) {
            repeat = 3 + static_cast<int>(bits(3));
        } else {
            repeat = 11 + static_cast<int>(bits(7));
        }
        if (i + repeat > nlen + ndist) corrupt("inflate: too many lengths");
        while (repeat--) all[i++] = value;
    }
    if (all[256] == 0) corrupt("inflate: missing end-of-block code");
    lit_.build(all, nlen);
    dist_.build(all + nlen, ndist);
}

void InflateReader::beginBlock() {
    if (lastBlock_) {
        state_ = State::Done;
        return;
    }
    lastBlock_ = bits(1) != 0;
    switch (bits(2)) {
        case 0: {
            bits(bitCount_ & 7);
            const uint32_t len = bits(16);
            const uint32_t inv = bits(16);
            if (len != (~inv & 0xFFFF)) corrupt("inflate: stored length mismatch");
            storedLeft_ = len;
            state_ = State::Stored;
            break;
        }
        case 1: {
            uint8_t l[288];
            for (int i = 0; i < 288; ++i) l[i] = static_cast<uint8_t>(i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8);
            lit_.build(l, 288);
            std::fill(l, l + 30, uint8_t{5});
            dist_.build(l, 30);
            state_ = State::Compressed;
            break;
        }
        case 2:
            readDynamicTables();
            state_ = State::Compressed;
            break;
        default: corrupt("inflate: invalid block type");
    }
}

void InflateReader::produce() {
    if (outEnd_ > kWindow) {
        // Die letzten 32 KiB als Wörterbuch an den Anfang schieben.
        std::memmove(out_.data(), out_.data() + outEnd_ - kWindow, kWindow);
        outEnd_ = kWindow;
    }
    outPos_ = outEnd_;
    while (state_ != State::Done && outEnd_ + 258 <= kOutSize) {
        if (state_ == State::Header) {
            beginBlock();
        } else if (state_ == State::Stored) {
            if (storedLeft_ == 0) {
                state_ = State::Header;
                continue;
            }
            out_[outEnd_++] = static_cast<uint8_t>(bits(8));
            --storedLeft_;
        } else {
            while (outEnd_ + 258 <= kOutSize) {
                const int sym = decode(lit_);
                if (sym < 256) {
                    out_[outEnd_++] = static_cast<uint8_t>(sym);
                    continue;
                }
                if (sym == 256) {
                    state_ = State::Header;
                    break;
                }
                if (sym > 285) corrupt("inflate: invalid length symbol");
                size_t len = kLenBase[sym - 257] + bits(kLenExtra[sym - 257]);
                const int ds = decode(dist_);
                if (ds > 29) corrupt("inflate: invalid distance symbol");
                const size_t dist = kDistBase[ds] + bits(kDistExtra[ds]);
                if (dist > outEnd_) corrupt("inflate: distance too far back");
                uint8_t* d = out_.data() + outEnd_;
                const uint8_t* s = d - dist;
                outEnd_ += len;
                while (len--) *d++ = *s++;
            }
        }
    }
    // Wurden Nullbits hinter dem Dateiende tatsächlich verbraucht, ist der Strom abgeschnitten.
    if (overrun_ * 8 > bitCount_) corrupt("inflate: truncated stream");
}

size_t InflateReader::read(void* dst, size_t n) {
    if (outPos_ == outEnd_) {
        if (state_ == State::Done) return 0;
        produce();
    }
    n = std::min(n, outEnd_ - outPos_);
    std::memcpy(dst, out_.data() + outPos_, n);
    outPos_ += n;
    return n;
}

}  // namespace e3dt
