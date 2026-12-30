// Kleine Vektor-/Matrixtypen für Parser und Renderer.
#pragma once
#include <algorithm>
#include <cmath>
#include <limits>

namespace e3dt {

struct Vec3f {
    float x = 0, y = 0, z = 0;
};

struct Vec3d {
    double x = 0, y = 0, z = 0;
};

inline Vec3f operator+(Vec3f a, Vec3f b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3f operator-(Vec3f a, Vec3f b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3f operator*(Vec3f a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float dot(Vec3f a, Vec3f b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3f cross(Vec3f a, Vec3f b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float length(Vec3f a) { return std::sqrt(dot(a, a)); }
inline Vec3f normalize(Vec3f a) {
    const float l = length(a);
    return l > 0 ? a * (1.0f / l) : Vec3f{0, 0, 1};
}
inline bool isFinite(Vec3f a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z); }

// Affine Transformation. Zeilenvektor-Konvention wie in der 3MF-Spezifikation:
// p' = p * M, m[3] enthält die Verschiebung.
struct Affine {
    double m[4][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 0}};

    Vec3d apply(Vec3f p) const {
        return {p.x * m[0][0] + p.y * m[1][0] + p.z * m[2][0] + m[3][0],
                p.x * m[0][1] + p.y * m[1][1] + p.z * m[2][1] + m[3][1],
                p.x * m[0][2] + p.y * m[1][2] + p.z * m[2][2] + m[3][2]};
    }

    // Ergebnis: zuerst *this, danach "outer".
    Affine then(const Affine& outer) const {
        Affine r;
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 3; ++j) {
                r.m[i][j] = m[i][0] * outer.m[0][j] + m[i][1] * outer.m[1][j] + m[i][2] * outer.m[2][j];
                if (i == 3) r.m[i][j] += outer.m[3][j];
            }
        return r;
    }

    bool finite() const {
        for (const auto& row : m)
            for (double v : row)
                if (!std::isfinite(v)) return false;
        return true;
    }
};

struct Bounds {
    Vec3d lo{std::numeric_limits<double>::max(), std::numeric_limits<double>::max(), std::numeric_limits<double>::max()};
    Vec3d hi{std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest(),
             std::numeric_limits<double>::lowest()};

    void add(Vec3d p) {
        lo.x = std::min(lo.x, p.x); lo.y = std::min(lo.y, p.y); lo.z = std::min(lo.z, p.z);
        hi.x = std::max(hi.x, p.x); hi.y = std::max(hi.y, p.y); hi.z = std::max(hi.z, p.z);
    }
    void add(Vec3f p) { add(Vec3d{p.x, p.y, p.z}); }
    bool valid() const { return lo.x <= hi.x && lo.y <= hi.y && lo.z <= hi.z; }
    Vec3d center() const { return {(lo.x + hi.x) / 2, (lo.y + hi.y) / 2, (lo.z + hi.z) / 2}; }
    double diagonal() const {
        const double dx = hi.x - lo.x, dy = hi.y - lo.y, dz = hi.z - lo.z;
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    }
};

}  // namespace e3dt
