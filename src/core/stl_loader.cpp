// STL (binär und ASCII). Sehr große Dateien werden in einem zweiten Durchlauf per
// Vertex-Clustering vereinfacht, damit der Speicherbedarf begrenzt bleibt.
#include <algorithm>
#include <string>

#include "model_loader.h"
#include "numparse.h"

namespace e3dt {
namespace {

constexpr size_t kIoChunk = 1u << 20;
constexpr size_t kBinHeader = 84;
constexpr size_t kBinTriangle = 50;

[[noreturn]] void corrupt(const char* what) { throw ModelError(LoadError::Corrupt, what); }

bool startsWithSolid(std::span<const uint8_t> h) {
    size_t i = 0;
    if (h.size() >= 3 && h[0] == 0xEF && h[1] == 0xBB && h[2] == 0xBF) i = 3;
    while (i < h.size() && isSpace(static_cast<char>(h[i]))) ++i;
    static constexpr char kWord[] = "solid";
    for (size_t k = 0; k < 5; ++k)
        if (i + k >= h.size() || (h[i + k] | 0x20) != kWord[k]) return false;
    return true;
}

uint32_t declaredCount(std::span<const uint8_t> h) {
    return h.size() < kBinHeader ? 0
                                 : h[80] | static_cast<uint32_t>(h[81]) << 8 | static_cast<uint32_t>(h[82]) << 16 |
                                       static_cast<uint32_t>(h[83]) << 24;
}

// ASCII oder binär? Das Wort "solid" allein genügt nicht: viele Binärdateien beginnen ebenfalls damit.
bool isBinary(std::span<const uint8_t> head, uint64_t size) {
    if (size >= kBinHeader && size == kBinHeader + static_cast<uint64_t>(declaredCount(head)) * kBinTriangle)
        return true;
    if (!startsWithSolid(head)) return true;
    return std::find(head.begin(), head.end(), uint8_t{0}) != head.end();
}

// Ruft fn(a, b, c) für jedes Dreieck auf; Rückgabe: Anzahl verworfener Dreiecke.
template <class Fn>
uint64_t readBinary(IByteSource& src, const Budget& budget, Fn&& fn) {
    uint8_t head[kBinHeader];
    if (src.readAt(0, head, sizeof head) != sizeof head) corrupt("stl: file too small");
    const uint64_t available = (src.size() - kBinHeader) / kBinTriangle;
    uint64_t count = declaredCount(head);
    if (count == 0 || count == 0xFFFFFFFF) {
        // Streamende Exporter tragen die Anzahl nicht nach; dann muss die Dateigröße exakt passen.
        if ((src.size() - kBinHeader) % kBinTriangle != 0) corrupt("stl: missing triangle count");
        count = available;
    }
    if (count > available) corrupt("stl: file is truncated");
    if (count == 0) throw ModelError(LoadError::Empty, "stl: no triangles");

    std::vector<uint8_t> buf(kIoChunk / kBinTriangle * kBinTriangle);
    uint64_t offset = kBinHeader, skipped = 0;
    for (uint64_t left = count; left > 0;) {
        budget.check();
        const size_t want = static_cast<size_t>(std::min<uint64_t>(left * kBinTriangle, buf.size()));
        if (src.readAt(offset, buf.data(), want) != want) throw ModelError(LoadError::Io, "stl: short read");
        for (size_t i = 0; i < want; i += kBinTriangle) {
            Vec3f v[3];
            std::memcpy(v, &buf[i + 12], sizeof v);
            if (isFinite(v[0]) && isFinite(v[1]) && isFinite(v[2])) fn(v[0], v[1], v[2]);
            else ++skipped;
        }
        offset += want;
        left -= want / kBinTriangle;
    }
    if (skipped * 2 > count) corrupt("stl: mostly invalid coordinates");
    return skipped;
}

class AsciiTokenizer {
public:
    AsciiTokenizer(IByteSource& src, const Budget& budget) : src_(src), budget_(budget), buf_(kIoChunk) {}

    // Nächstes Wort; leer am Dateiende.
    std::string_view token() {
        for (;;) {
            while (pos_ < end_ && isSpace(buf_[pos_])) ++pos_;
            if (pos_ < end_) break;
            if (!fill(pos_)) return {};
        }
        size_t i = pos_;
        for (;;) {
            while (i < end_ && !isSpace(buf_[i])) ++i;
            if (i < end_) break;
            const size_t len = i - pos_;
            if (len > 4096) corrupt("stl: token too long");
            const bool got = fill(pos_);
            i = pos_ + len;
            if (!got) break;
        }
        const std::string_view t(&buf_[pos_], i - pos_);
        pos_ = i;
        return t;
    }

    void skipLine() {
        for (;;) {
            while (pos_ < end_ && buf_[pos_] != '\n' && buf_[pos_] != '\r') ++pos_;
            if (pos_ < end_ || !fill(pos_)) return;
        }
    }

private:
    bool fill(size_t keepFrom) {
        budget_.check();
        std::memmove(buf_.data(), buf_.data() + keepFrom, end_ - keepFrom);
        end_ -= keepFrom;
        pos_ = 0;
        const size_t n = src_.readAt(offset_, buf_.data() + end_, buf_.size() - end_);
        offset_ += n;
        end_ += n;
        return n > 0;
    }

    IByteSource& src_;
    const Budget& budget_;
    std::vector<char> buf_;
    size_t pos_ = 0, end_ = 0;
    uint64_t offset_ = 0;
};

bool equalsNoCase(std::string_view a, std::string_view lowerB) {
    return a.size() == lowerB.size() &&
           std::equal(a.begin(), a.end(), lowerB.begin(), [](char x, char y) { return (x | 0x20) == y; });
}

template <class Fn>
void readAscii(IByteSource& src, const Budget& budget, Fn&& fn) {
    AsciiTokenizer in(src, budget);
    auto number = [&] {
        double d;
        if (!parseDouble(in.token(), d) || std::abs(d) > 1e37) corrupt("stl: invalid number");
        return static_cast<float>(d);
    };
    Vec3f v[3];
    int corner = 0;
    bool inFacet = false;
    uint64_t triangles = 0;
    bool first = true;
    for (std::string_view t = in.token(); !t.empty(); t = in.token()) {
        if (first && t.starts_with("\xEF\xBB\xBF")) t.remove_prefix(3);
        first = false;
        if (equalsNoCase(t, "vertex")) {
            Vec3f p;
            p.x = number();
            p.y = number();
            p.z = number();
            if (corner == 3) corrupt("stl: more than three vertices in facet");
            v[corner++] = p;
        } else if (equalsNoCase(t, "endfacet")) {
            if (corner != 3) corrupt("stl: incomplete facet");
            fn(v[0], v[1], v[2]);
            corner = 0;
            inFacet = false;
            ++triangles;
        } else if (equalsNoCase(t, "normal")) {
            // Normalen werden aus der Geometrie berechnet; Exporter liefern hier oft unbrauchbare Werte.
            for (int i = 0; i < 3; ++i)
                if (in.token().empty()) corrupt("stl: truncated normal");
        } else if (equalsNoCase(t, "solid") || equalsNoCase(t, "endsolid")) {
            if (inFacet) corrupt("stl: incomplete facet");
            in.skipLine();
        } else if (equalsNoCase(t, "facet")) {
            if (inFacet) corrupt("stl: incomplete facet");
            inFacet = true;
        } else if (!equalsNoCase(t, "outer") && !equalsNoCase(t, "loop") &&
                   !equalsNoCase(t, "endloop")) {
            corrupt("stl: unexpected token");
        }
    }
    if (inFacet || corner != 0) corrupt("stl: truncated facet");
    if (triangles == 0) throw ModelError(LoadError::Empty, "stl: no triangles");
}

// Fasst Eckpunkte auf einem Raster zusammen; der erste Punkt je Zelle bleibt unverändert erhalten.
class ClusterBuilder {
public:
    ClusterBuilder(const Bounds& b, uint32_t grid, size_t maxTriangles)
        : grid_(grid), maxTriangles_(maxTriangles), lo_(b.lo), slots_(1u << 20, Slot{kEmpty, 0}) {
        const double extent = std::max({b.hi.x - b.lo.x, b.hi.y - b.lo.y, b.hi.z - b.lo.z, 1e-30});
        scale_ = (grid - 1) / extent;
    }

    bool add(Vec3f a, Vec3f b, Vec3f c) {
        if (overflow_) return false;
        const uint32_t ka = key(a), kb = key(b), kc = key(c);
        if (ka == kb || kb == kc || ka == kc) return true;
        if (mesh.indices.size() / 3 >= maxTriangles_) {
            overflow_ = true;
            return false;
        }
        mesh.indices.insert(mesh.indices.end(), {vertex(ka, a), vertex(kb, b), vertex(kc, c)});
        return true;
    }
    bool overflow() const { return overflow_; }

    Mesh mesh;

private:
    static constexpr uint32_t kEmpty = 0xFFFFFFFF;
    struct Slot {
        uint32_t key, index;
    };

    uint32_t key(Vec3f p) const {
        auto q = [&](double v, double lo) {
            return std::min(static_cast<uint32_t>(std::max((v - lo) * scale_, 0.0)), grid_ - 1);
        };
        return q(p.x, lo_.x) | q(p.y, lo_.y) << 10 | q(p.z, lo_.z) << 20;
    }

    static size_t hash(uint32_t k) { return static_cast<size_t>((k * 0x9E3779B97F4A7C15ull) >> 24); }

    uint32_t vertex(uint32_t k, Vec3f p) {
        size_t mask = slots_.size() - 1;
        size_t i = hash(k) & mask;
        for (; slots_[i].key != kEmpty; i = (i + 1) & mask)
            if (slots_[i].key == k) return slots_[i].index;
        const auto index = static_cast<uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back(p);
        slots_[i] = {k, index};
        if (mesh.vertices.size() * 2 > slots_.size()) grow();
        return index;
    }

    void grow() {
        std::vector<Slot> old(slots_.size() * 2, Slot{kEmpty, 0});
        old.swap(slots_);
        const size_t mask = slots_.size() - 1;
        for (const Slot& s : old) {
            if (s.key == kEmpty) continue;
            size_t i = hash(s.key) & mask;
            while (slots_[i].key != kEmpty) i = (i + 1) & mask;
            slots_[i] = s;
        }
    }

    uint32_t grid_;
    size_t maxTriangles_;
    Vec3d lo_;
    double scale_;
    std::vector<Slot> slots_;
    bool overflow_ = false;
};

class StlFormat final : public IModelFormat {
public:
    std::string_view name() const override { return "STL"; }

    bool probe(std::span<const uint8_t> head, uint64_t size) const override {
        return startsWithSolid(head) || size >= kBinHeader;
    }

    Scene load(IByteSource& src, const LoadOptions& opt, const Budget& budget) const override {
        uint8_t head[1024];
        const size_t n = src.readAt(0, head, sizeof head);
        const bool binary = isBinary({head, n}, src.size());
        auto pass = [&](auto&& fn) {
            if (binary) readBinary(src, budget, fn);
            else readAscii(src, budget, fn);
        };

        auto mesh = std::make_shared<Mesh>();
        Bounds bounds;
        bool simplify = false;
        if (binary && src.size() / kBinTriangle <= opt.meshTriangleSoftLimit)
            mesh->vertices.reserve(static_cast<size_t>(src.size() / kBinTriangle) * 3);
        pass([&](Vec3f a, Vec3f b, Vec3f c) {
            bounds.add(a);
            bounds.add(b);
            bounds.add(c);
            if (simplify) return;
            if (mesh->vertices.size() / 3 >= opt.meshTriangleSoftLimit) {
                simplify = true;
                std::vector<Vec3f>().swap(mesh->vertices);
                return;
            }
            mesh->vertices.insert(mesh->vertices.end(), {a, b, c});
        });

        for (uint32_t grid = 1024; simplify; grid /= 2) {
            ClusterBuilder cluster(bounds, grid, opt.meshTriangleHardLimit);
            pass([&](Vec3f a, Vec3f b, Vec3f c) { cluster.add(a, b, c); });
            if (cluster.overflow()) {
                if (grid <= 128) throw ModelError(LoadError::TooLarge, "stl: too many triangles");
                continue;
            }
            *mesh = std::move(cluster.mesh);
            break;
        }

        Scene scene;
        scene.instances.push_back({std::move(mesh), Affine{}, kNoColor});
        return scene;
    }
};

}  // namespace

const IModelFormat& stlFormat() {
    static const StlFormat f;
    return f;
}

}  // namespace e3dt
