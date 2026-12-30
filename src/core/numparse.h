// Schneller, gebietsschemaunabhängiger Zahlenparser für ASCII-STL und 3MF-XML.
#pragma once
#include <cmath>
#include <cstdint>
#include <string_view>

namespace e3dt {

inline bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f'; }

// Liest eine Zahl ab p; gibt die Position dahinter zurück oder nullptr bei Syntaxfehler.
inline const char* parseDouble(const char* p, const char* end, double& out) {
    static constexpr double kPow10[] = {1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10, 1e11,
                                        1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22};
    if (p == end) return nullptr;
    bool neg = false;
    if (*p == '-' || *p == '+') neg = *p++ == '-';
    uint64_t mant = 0;
    int exp10 = 0;
    bool any = false;
    for (; p != end && *p >= '0' && *p <= '9'; ++p) {
        any = true;
        if (mant < 100000000000000000ull) mant = mant * 10 + static_cast<unsigned>(*p - '0');
        else ++exp10;
    }
    if (p != end && *p == '.') {
        for (++p; p != end && *p >= '0' && *p <= '9'; ++p) {
            any = true;
            if (mant < 100000000000000000ull) {
                mant = mant * 10 + static_cast<unsigned>(*p - '0');
                --exp10;
            }
        }
    }
    if (!any) return nullptr;
    if (p != end && (*p == 'e' || *p == 'E')) {
        ++p;
        bool eneg = false;
        if (p != end && (*p == '-' || *p == '+')) eneg = *p++ == '-';
        if (p == end || *p < '0' || *p > '9') return nullptr;
        int e = 0;
        for (; p != end && *p >= '0' && *p <= '9'; ++p)
            if (e < 10000) e = e * 10 + (*p - '0');
        exp10 += eneg ? -e : e;
    }
    double v = static_cast<double>(mant);
    if (exp10 < 0) v = exp10 >= -22 ? v / kPow10[-exp10] : v * std::pow(10.0, exp10);
    else if (exp10 > 0) v = exp10 <= 22 ? v * kPow10[exp10] : v * std::pow(10.0, exp10);
    out = neg ? -v : v;
    return p;
}

inline std::string_view trim(std::string_view s) {
    while (!s.empty() && isSpace(s.front())) s.remove_prefix(1);
    while (!s.empty() && isSpace(s.back())) s.remove_suffix(1);
    return s;
}

inline bool parseDouble(std::string_view s, double& out) {
    s = trim(s);
    const char* e = parseDouble(s.data(), s.data() + s.size(), out);
    return e && e == s.data() + s.size() && std::isfinite(out);
}

inline bool parseUint(std::string_view s, uint32_t& out) {
    s = trim(s);
    if (s.empty() || s.size() > 10) return false;
    uint64_t v = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        v = v * 10 + static_cast<unsigned>(c - '0');
    }
    if (v > 0xFFFFFFFFull) return false;
    out = static_cast<uint32_t>(v);
    return true;
}

}  // namespace e3dt
