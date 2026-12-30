// Erzeugt Testdateien im Speicher.
#pragma once
#include <cmath>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "../src/core/inflate.h"
#include "../src/core/model_loader.h"
#include "../src/core/renderer.h"

namespace build {

using Bytes = std::vector<uint8_t>;
using Triangle = std::array<e3dt::Vec3f, 3>;

inline Bytes bytes(const std::string& s) { return Bytes(s.begin(), s.end()); }

inline std::vector<Triangle> cube(float size = 10, e3dt::Vec3f o = {}) {
    const float s = size;
    const e3dt::Vec3f v[8] = {{0, 0, 0}, {s, 0, 0}, {s, s, 0}, {0, s, 0}, {0, 0, s}, {s, 0, s}, {s, s, s}, {0, s, s}};
    const int f[12][3] = {{0, 2, 1}, {0, 3, 2}, {4, 5, 6}, {4, 6, 7}, {0, 1, 5}, {0, 5, 4},
                          {1, 2, 6}, {1, 6, 5}, {2, 3, 7}, {2, 7, 6}, {3, 0, 4}, {3, 4, 7}};
    std::vector<Triangle> t;
    for (const auto& i : f) t.push_back({v[i[0]] + o, v[i[1]] + o, v[i[2]] + o});
    return t;
}

inline std::vector<Triangle> sphere(int rings, int segments, float r = 50) {
    std::vector<Triangle> t;
    t.reserve(static_cast<size_t>(rings) * static_cast<size_t>(segments) * 2);
    auto p = [&](int i, int j) {
        const float a = 3.14159265f * static_cast<float>(i) / static_cast<float>(rings);
        const float b = 6.2831853f * static_cast<float>(j) / static_cast<float>(segments);
        return e3dt::Vec3f{r * std::sin(a) * std::cos(b), r * std::sin(a) * std::sin(b), r * std::cos(a)};
    };
    for (int i = 0; i < rings; ++i)
        for (int j = 0; j < segments; ++j) {
            t.push_back({p(i, j), p(i + 1, j), p(i + 1, j + 1)});
            t.push_back({p(i, j), p(i + 1, j + 1), p(i, j + 1)});
        }
    return t;
}

inline Bytes binaryStl(const std::vector<Triangle>& t, const char* header = "test") {
    Bytes b(84 + t.size() * 50);
    std::memcpy(b.data(), header, std::strlen(header));
    const auto n = static_cast<uint32_t>(t.size());
    std::memcpy(&b[80], &n, 4);
    for (size_t i = 0; i < t.size(); ++i) std::memcpy(&b[84 + i * 50 + 12], t[i].data(), 36);
    return b;
}

inline std::string asciiStl(const std::vector<Triangle>& t, const char* eol = "\n") {
    std::string s = std::string("solid test") + eol;
    char line[160];
    for (const auto& tri : t) {
        s += std::string("  facet normal 0 0 0") + eol + "    outer loop" + eol;
        for (const auto& v : tri) {
            std::snprintf(line, sizeof line, "      vertex %.6e %.6e %.6e%s", static_cast<double>(v.x),
                          static_cast<double>(v.y), static_cast<double>(v.z), eol);
            s += line;
        }
        s += std::string("    endloop") + eol + "  endfacet" + eol;
    }
    return s + "endsolid test" + eol;
}

inline Bytes zipStored(const std::vector<std::pair<std::string, std::string>>& files) {
    Bytes out, dir;
    auto put = [](Bytes& b, uint64_t v, int n) {
        for (int i = 0; i < n; ++i) b.push_back(static_cast<uint8_t>(v >> (8 * i)));
    };
    for (const auto& [name, data] : files) {
        const auto offset = out.size();
        const uint32_t crc = e3dt::crc32(0, data.data(), data.size());
        put(out, 0x04034b50, 4); put(out, 20, 2); put(out, 0, 2); put(out, 0, 2); put(out, 0, 4);
        put(out, crc, 4); put(out, data.size(), 4); put(out, data.size(), 4); put(out, name.size(), 2); put(out, 0, 2);
        out.insert(out.end(), name.begin(), name.end());
        out.insert(out.end(), data.begin(), data.end());
        put(dir, 0x02014b50, 4); put(dir, 20, 2); put(dir, 20, 2); put(dir, 0, 2); put(dir, 0, 2); put(dir, 0, 4);
        put(dir, crc, 4); put(dir, data.size(), 4); put(dir, data.size(), 4); put(dir, name.size(), 2);
        put(dir, 0, 2); put(dir, 0, 2); put(dir, 0, 2); put(dir, 0, 2); put(dir, 0, 4); put(dir, offset, 4);
        dir.insert(dir.end(), name.begin(), name.end());
    }
    const auto dirOffset = out.size();
    out.insert(out.end(), dir.begin(), dir.end());
    put(out, 0x06054b50, 4); put(out, 0, 4); put(out, files.size(), 2); put(out, files.size(), 2);
    put(out, dir.size(), 4); put(out, dirOffset, 4); put(out, 0, 2);
    return out;
}

inline const char* kCubeMesh =
    "<mesh><vertices><vertex x='0' y='0' z='0'/><vertex x='10' y='0' z='0'/><vertex x='10' y='10' z='0'/>"
    "<vertex x='0' y='10' z='0'/><vertex x='0' y='0' z='10'/><vertex x='10' y='0' z='10'/><vertex x='10' y='10' z='10'/>"
    "<vertex x='0' y='10' z='10'/></vertices><triangles><triangle v1='0' v2='2' v3='1'/><triangle v1='0' v2='3' v3='2'/>"
    "<triangle v1='4' v2='5' v3='6'/><triangle v1='4' v2='6' v3='7'/><triangle v1='0' v2='1' v3='5'/>"
    "<triangle v1='0' v2='5' v3='4'/><triangle v1='1' v2='2' v3='6'/><triangle v1='1' v2='6' v3='5'/>"
    "<triangle v1='2' v2='3' v3='7'/><triangle v1='2' v2='7' v3='6'/><triangle v1='3' v2='0' v3='4'/>"
    "<triangle v1='3' v2='4' v3='7'/></triangles></mesh>";

inline std::string modelXml(const std::string& resources, const std::string& build) {
    return "<?xml version='1.0' encoding='UTF-8'?>\n<!-- Test --><model unit='millimeter' "
           "xmlns='http://schemas.microsoft.com/3dmanufacturing/core/2015/02'><resources>" +
           resources + "</resources><build>" + build + "</build></model>";
}
inline Bytes threeMf(const std::string& xml) { return zipStored({{"3D/3dmodel.model", xml}}); }
inline Bytes cube3mf() {
    return threeMf(modelXml(std::string("<object id='1'>") + kCubeMesh + "</object>", "<item objectid='1'/>"));
}

inline e3dt::Scene load(Bytes data, const e3dt::LoadOptions& opt = {}, std::chrono::milliseconds limit = std::chrono::seconds(30)) {
    e3dt::MemorySource src(std::move(data));
    const e3dt::Budget budget(limit);
    return e3dt::loadModel(src, opt, budget);
}

inline e3dt::Bounds bounds(const e3dt::Scene& s) {
    e3dt::Bounds b;
    for (const auto& i : s.instances) {
        const auto& m = *i.mesh;
        for (size_t k = 0; k < m.triangleCount() * 3; ++k) b.add(i.transform.apply(m.vertices[m.indices.empty() ? k : m.indices[k]]));
    }
    return b;
}

}  // namespace build
