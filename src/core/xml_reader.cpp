#include "xml_reader.h"

#include <algorithm>

#include "numparse.h"

namespace e3dt {
namespace {

constexpr size_t kChunk = 256 * 1024;
constexpr size_t kMaxToken = 32u << 20;
constexpr size_t kMaxDepth = 256;

[[noreturn]] void corrupt(const char* what) { throw ModelError(LoadError::Corrupt, what); }

std::string_view localName(std::string_view s) {
    const size_t c = s.rfind(':');
    return c == std::string_view::npos ? s : s.substr(c + 1);
}

size_t putUtf8(char* d, uint32_t c) {
    if (c < 0x80) {
        d[0] = static_cast<char>(c);
        return 1;
    }
    if (c < 0x800) {
        d[0] = static_cast<char>(0xC0 | c >> 6);
        d[1] = static_cast<char>(0x80 | (c & 63));
        return 2;
    }
    if (c < 0x10000) {
        d[0] = static_cast<char>(0xE0 | c >> 12);
        d[1] = static_cast<char>(0x80 | (c >> 6 & 63));
        d[2] = static_cast<char>(0x80 | (c & 63));
        return 3;
    }
    d[0] = static_cast<char>(0xF0 | c >> 18);
    d[1] = static_cast<char>(0x80 | (c >> 12 & 63));
    d[2] = static_cast<char>(0x80 | (c >> 6 & 63));
    d[3] = static_cast<char>(0x80 | (c & 63));
    return 4;
}

}  // namespace

XmlReader::XmlReader(IByteReader& in, const Budget& budget) : in_(in), budget_(budget), buf_(kChunk) {
    detectEncoding();
}

void XmlReader::detectEncoding() {
    raw_.resize(kChunk / 2);
    while (rawLeft_ < 3) {
        const size_t n = in_.read(raw_.data() + rawLeft_, 3 - rawLeft_);
        if (n == 0) break;
        rawLeft_ += n;
    }
    if (rawLeft_ >= 2 && raw_[0] == 0xFF && raw_[1] == 0xFE) utf16_ = 1;
    else if (rawLeft_ >= 2 && raw_[0] == 0xFE && raw_[1] == 0xFF) utf16_ = 2;
    size_t skip = utf16_ ? 2 : 0;
    if (rawLeft_ >= 3 && raw_[0] == 0xEF && raw_[1] == 0xBB && raw_[2] == 0xBF) skip = 3;
    rawLeft_ -= skip;
    std::memmove(raw_.data(), raw_.data() + skip, rawLeft_);
    if (!utf16_) {
        std::memcpy(buf_.data(), raw_.data(), rawLeft_);
        end_ = rawLeft_;
        raw_ = {};
    }
}

// Lädt nach. Alles vor pos_ wird verworfen, pos_ steht danach bei 0.
bool XmlReader::more() {
    if (eof_) return false;
    budget_.check();
    if (pos_ > 0) {
        std::memmove(buf_.data(), buf_.data() + pos_, end_ - pos_);
        end_ -= pos_;
        pos_ = 0;
    }
    if (buf_.size() - end_ < kChunk / 2) {
        if (buf_.size() >= kMaxToken) throw ModelError(LoadError::TooLarge, "xml: token too long");
        buf_.resize(buf_.size() * 2);
    }
    if (!utf16_) {
        const size_t n = in_.read(buf_.data() + end_, buf_.size() - end_);
        end_ += n;
        eof_ = n == 0;
        return n != 0;
    }
    // UTF-16 blockweise nach UTF-8 wandeln (höchstens 3 Bytes je Codeeinheit).
    const size_t room = std::min(raw_.size(), (buf_.size() - end_) / 3 * 2);
    const size_t n = in_.read(raw_.data() + rawLeft_, room - rawLeft_);
    const size_t have = rawLeft_ + n;
    size_t i = 0;
    auto unit = [&](size_t at) {
        return static_cast<uint32_t>(utf16_ == 1 ? raw_[at] | raw_[at + 1] << 8 : raw_[at + 1] | raw_[at] << 8);
    };
    while (i + 2 <= have) {
        uint32_t c = unit(i);
        if (c >= 0xD800 && c < 0xDC00) {
            if (i + 4 > have) break;
            const uint32_t d = unit(i + 2);
            if (d < 0xDC00 || d > 0xDFFF) corrupt("xml: bad surrogate");
            c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00);
            i += 2;
        }
        i += 2;
        end_ += putUtf8(buf_.data() + end_, c);
    }
    rawLeft_ = have - i;
    std::memmove(raw_.data(), raw_.data() + i, rawLeft_);
    eof_ = n == 0;
    return n != 0;
}

bool XmlReader::ensure(size_t n) {
    while (end_ - pos_ < n)
        if (!more()) return false;
    return true;
}

// Sucht needle ab pos_+from, lädt bei Bedarf nach; Rückgabe relativ zu pos_.
size_t XmlReader::findFromToken(std::string_view needle, size_t from) {
    for (;;) {
        const std::string_view hay(buf_.data() + pos_, end_ - pos_);
        const size_t f = hay.find(needle, from);
        if (f != std::string_view::npos) return f;
        if (hay.size() >= needle.size()) from = std::max(from, hay.size() - needle.size() + 1);
        if (!more()) corrupt("xml: unexpected end of file");
    }
}

// Ende des Start-Tags ('>') unter Beachtung von Anführungszeichen, relativ zu pos_.
size_t XmlReader::findTagEnd() {
    char quote = 0;
    size_t i = 1;
    for (;;) {
        const char* p = buf_.data() + pos_;
        const size_t n = end_ - pos_;
        for (; i < n; ++i) {
            const char c = p[i];
            if (quote) {
                if (c == quote) quote = 0;
            } else if (c == '"' || c == '\'') {
                quote = c;
            } else if (c == '>') {
                return i;
            } else if (c == '<') {
                corrupt("xml: '<' inside tag");
            }
        }
        if (!more()) corrupt("xml: unexpected end of file");
    }
}

void XmlReader::parseStart(std::string_view tag) {
    size_t i = 0;
    while (i < tag.size() && !isSpace(tag[i])) ++i;
    const std::string_view full = tag.substr(0, i);
    if (full.empty()) corrupt("xml: empty element name");
    name_ = localName(full);
    if (stackOffsets_.size() >= kMaxDepth) corrupt("xml: nesting too deep");
    stackOffsets_.push_back(stack_.size());
    stack_.append(full);

    attrs_.clear();
    for (;;) {
        while (i < tag.size() && isSpace(tag[i])) ++i;
        if (i == tag.size()) break;
        const size_t nameStart = i;
        while (i < tag.size() && tag[i] != '=' && !isSpace(tag[i])) ++i;
        const std::string_view attrName = tag.substr(nameStart, i - nameStart);
        while (i < tag.size() && isSpace(tag[i])) ++i;
        if (i == tag.size() || tag[i] != '=' || attrName.empty()) corrupt("xml: malformed attribute");
        ++i;
        while (i < tag.size() && isSpace(tag[i])) ++i;
        if (i == tag.size() || (tag[i] != '"' && tag[i] != '\'')) corrupt("xml: attribute value not quoted");
        const size_t close = tag.find(tag[i], i + 1);
        if (close == std::string_view::npos) corrupt("xml: malformed attribute");
        attrs_.push_back({localName(attrName), tag.substr(i + 1, close - i - 1)});
        i = close + 1;
    }
}

XmlReader::Event XmlReader::popEnd(std::string_view expected) {
    if (stackOffsets_.empty()) corrupt("xml: unexpected end tag");
    const size_t off = stackOffsets_.back();
    const std::string_view open(stack_.data() + off, stack_.size() - off);
    if (!expected.empty() && expected != open) corrupt("xml: mismatched end tag");
    endName_.assign(localName(open));
    name_ = endName_;
    stack_.resize(off);
    stackOffsets_.pop_back();
    attrs_.clear();
    return Event::End;
}

XmlReader::Event XmlReader::next() {
    if ((++tick_ & 0x3FFF) == 0) budget_.check();
    if (pendingEnd_) {
        pendingEnd_ = false;
        return popEnd({});
    }
    for (;;) {
        // Text bis zum nächsten '<' überspringen.
        for (;;) {
            const auto* p = static_cast<const char*>(std::memchr(buf_.data() + pos_, '<', end_ - pos_));
            const size_t stop = p ? static_cast<size_t>(p - buf_.data()) : end_;
            if (stackOffsets_.empty())
                for (size_t i = pos_; i < stop; ++i)
                    if (!isSpace(buf_[i])) corrupt("xml: text outside root element");
            pos_ = stop;
            if (p) break;
            if (!more()) {
                if (!stackOffsets_.empty() || !sawRoot_) corrupt("xml: unexpected end of file");
                return Event::Eof;
            }
        }
        if (!ensure(2)) corrupt("xml: unexpected end of file");
        const char c = buf_[pos_ + 1];
        if (c == '?') {
            pos_ += findFromToken("?>", 2) + 2;
        } else if (c == '!') {
            if (!ensure(9)) corrupt("xml: unexpected end of file");
            const std::string_view head(buf_.data() + pos_, 9);
            if (head.starts_with("<!--")) {
                const size_t e = findFromToken("-->", 4);
                pos_ += e + 3;
            } else if (head == "<![CDATA[") {
                const size_t e = findFromToken("]]>", 9);
                pos_ += e + 3;
            } else {
                corrupt("xml: DTD not allowed");
            }
        } else if (c == '/') {
            const size_t e = findTagEnd();
            const std::string_view n = trim(std::string_view(buf_.data() + pos_ + 2, e - 2));
            if (n.empty()) corrupt("xml: empty end tag");
            const Event ev = popEnd(n);
            pos_ += e + 1;
            return ev;
        } else {
            const size_t e = findTagEnd();
            if (stackOffsets_.empty() && sawRoot_) corrupt("xml: multiple root elements");
            std::string_view tag(buf_.data() + pos_ + 1, e - 1);
            if (!tag.empty() && tag.back() == '/') {
                tag.remove_suffix(1);
                pendingEnd_ = true;
            }
            parseStart(tag);
            sawRoot_ = true;
            pos_ += e + 1;
            return Event::Start;
        }
    }
}

std::string_view XmlReader::attr(std::string_view n) const {
    for (const Attr& a : attrs_)
        if (a.name == n) return a.value;
    return {};
}

bool XmlReader::hasAttr(std::string_view n) const {
    return std::any_of(attrs_.begin(), attrs_.end(), [&](const Attr& a) { return a.name == n; });
}

std::string XmlReader::decode(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) {
        const size_t semi = raw[i] == '&' ? raw.find(';', i) : std::string_view::npos;
        if (semi == std::string_view::npos) {
            out += raw[i];
            continue;
        }
        const std::string_view e = raw.substr(i + 1, semi - i - 1);
        if (e == "amp") out += '&';
        else if (e == "lt") out += '<';
        else if (e == "gt") out += '>';
        else if (e == "quot") out += '"';
        else if (e == "apos") out += '\'';
        else if (e.size() > 1 && e[0] == '#') {
            const bool hex = e[1] == 'x';
            uint32_t c = 0;
            for (char ch : e.substr(hex ? 2 : 1)) {
                const int d = ch >= '0' && ch <= '9'          ? ch - '0'
                              : hex && ch >= 'a' && ch <= 'f' ? ch - 'a' + 10
                              : hex && ch >= 'A' && ch <= 'F' ? ch - 'A' + 10
                                                              : -1;
                if (d < 0 || c > 0x10FFFF) corrupt("xml: bad character reference");
                c = c * (hex ? 16 : 10) + static_cast<uint32_t>(d);
            }
            if (c > 0x10FFFF) corrupt("xml: bad character reference");
            char tmp[4];
            out.append(tmp, putUtf8(tmp, c));
        } else {
            corrupt("xml: unknown entity");
        }
        i = semi;
    }
    return out;
}

}  // namespace e3dt
