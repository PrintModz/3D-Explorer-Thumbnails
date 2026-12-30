// Streamender, nicht validierender XML-Leser. Prüft Verschachtelung, lehnt DTDs ab
// (keine Entity-Expansion) und hält immer nur das aktuelle Tag im Speicher.
#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "io.h"

namespace e3dt {

class XmlReader {
public:
    enum class Event { Start, End, Eof };

    XmlReader(IByteReader& in, const Budget& budget);

    Event next();
    // Lokaler Elementname ohne Namensraumpräfix. Gültig bis zum nächsten next().
    std::string_view name() const { return name_; }
    // Attributwert (Rohtext) über den lokalen Namen; leer, falls nicht vorhanden.
    std::string_view attr(std::string_view localName) const;
    bool hasAttr(std::string_view localName) const;
    size_t depth() const { return stackOffsets_.size(); }

    static std::string decode(std::string_view raw);

private:
    struct Attr {
        std::string_view name, value;
    };

    bool more();
    bool ensure(size_t n);
    size_t findFromToken(std::string_view needle, size_t from);
    size_t findTagEnd();
    void parseStart(std::string_view tag);
    Event popEnd(std::string_view expected);
    void detectEncoding();

    IByteReader& in_;
    const Budget& budget_;
    std::vector<char> buf_;
    size_t pos_ = 0, end_ = 0;
    bool eof_ = false;
    int utf16_ = 0;  // 0 = UTF-8, 1 = LE, 2 = BE
    std::vector<uint8_t> raw_;
    size_t rawLeft_ = 0;

    std::string_view name_;
    std::string endName_;
    std::vector<Attr> attrs_;
    std::string stack_;
    std::vector<size_t> stackOffsets_;
    bool pendingEnd_ = false;
    bool sawRoot_ = false;
    unsigned tick_ = 0;
};

}  // namespace e3dt
