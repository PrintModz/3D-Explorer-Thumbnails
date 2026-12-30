#include "renderer.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace e3dt {
namespace {

constexpr float kPi = 3.14159265358979f;
constexpr float kTanHalfFov = 0.2493f;  // 28° Bildwinkel: leichte Perspektive ohne Verzerrung
constexpr float kMargin = 0.86f;        // Anteil des Bildes, den das Modell höchstens füllt

struct Rgb {
    float r = 0, g = 0, b = 0;
};
Rgb operator*(Rgb a, float s) { return {a.r * s, a.g * s, a.b * s}; }
Rgb operator+(Rgb a, Rgb b) { return {a.r + b.r, a.g + b.g, a.b + b.b}; }
Rgb mix(Rgb a, Rgb b, float t) { return a * (1 - t) + b * t; }

const std::array<float, 256>& srgbTable() {
    static const std::array<float, 256> t = [] {
        std::array<float, 256> a{};
        for (int i = 0; i < 256; ++i) {
            const float c = static_cast<float>(i) / 255.0f;
            a[static_cast<size_t>(i)] = c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
        }
        return a;
    }();
    return t;
}

Rgb toLinear(Color c) {
    const auto& t = srgbTable();
    return {t[c >> 16 & 255], t[c >> 8 & 255], t[c & 255]};
}

float toSrgb(float c) {
    // Tabelle über sqrt(c): dort ist die Kurve fast linear, 1024 Stützstellen genügen.
    static const std::array<float, 1026> table = [] {
        std::array<float, 1026> a{};
        for (size_t i = 0; i < a.size(); ++i) {
            const float x = static_cast<float>(i) / 1024.0f, v = x * x;
            a[i] = v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
        }
        return a;
    }();
    const float x = std::sqrt(std::clamp(c, 0.0f, 1.0f)) * 1024.0f;
    const auto i = static_cast<size_t>(x);
    return table[i] + (table[i + 1] - table[i]) * (x - static_cast<float>(i));
}

// Lineare, vormultiplizierte Farbe -> vormultipliziertes sRGB-BGRA.
uint32_t pack(Rgb c, float alpha) {
    alpha = std::clamp(alpha, 0.0f, 1.0f);
    if (alpha <= 0.002f) return 0;
    const float inv = 1.0f / alpha;
    auto q = [&](float v) { return static_cast<uint32_t>(toSrgb(v * inv) * alpha * 255.0f + 0.5f); };
    return static_cast<uint32_t>(alpha * 255.0f + 0.5f) << 24 | q(c.r) << 16 | q(c.g) << 8 | q(c.b);
}

uint32_t packNormal(Vec3f n) {
    auto q = [](float v) { return static_cast<uint32_t>((std::clamp(v, -1.0f, 1.0f) * 0.5f + 0.5f) * 1023.0f + 0.5f); };
    return q(n.x) | q(n.y) << 10 | q(n.z) << 20;
}
Vec3f unpackNormal(uint32_t v) {
    auto u = [](uint32_t q) { return static_cast<float>(q & 1023) / 1023.0f * 2.0f - 1.0f; };
    return normalize({u(v), u(v >> 10), u(v >> 20)});
}

// Blickrichtung als Orthonormalbasis im Weltkoordinatensystem (Z zeigt nach oben).
struct Basis {
    Vec3f right, up, back;  // back: vom Ziel zur Kamera

    explicit Basis(ViewAngles v) {
        const float az = v.azimuth * kPi / 180.0f;
        const float el = std::clamp(v.elevation, -89.0f, 89.0f) * kPi / 180.0f;
        back = {std::sin(az) * std::cos(el), -std::cos(az) * std::cos(el), std::sin(el)};
        right = {std::cos(az), std::sin(az), 0};
        up = cross(back, right);
    }
    Vec3f toView(Vec3f p) const { return {dot(p, right), dot(p, up), dot(p, back)}; }
    Vec3f toWorld(Vec3f v) const { return right * v.x + up * v.y + back * v.z; }
};

// Exakte Einpassung: kleinster Kameraabstand, bei dem alle Punkte im Bild liegen.
struct Fit {
    float tx, ty;
    float a1 = -1e30f, a2 = -1e30f, b1 = -1e30f, b2 = -1e30f, zMax = -1e30f;
    float cx = 0, cy = 0, dist = 0;

    Fit(float tanX, float tanY) : tx(tanX * kMargin), ty(tanY * kMargin) {}
    void add(Vec3f v) {
        a1 = std::max(a1, v.x + tx * v.z);
        a2 = std::max(a2, -v.x + tx * v.z);
        b1 = std::max(b1, v.y + ty * v.z);
        b2 = std::max(b2, -v.y + ty * v.z);
        zMax = std::max(zMax, v.z);
    }
    void solve() {
        dist = std::max({(a1 + a2) / (2 * tx), (b1 + b2) / (2 * ty), zMax + 0.02f});
        cx = (a1 - a2) / 2;
        cy = (b1 - b2) / 2;
    }
};

struct ScreenVertex {
    float x, y, w;  // w = 1 / Abstand, im Bild linear interpolierbar
};

// Ruft plot(index, w) für jedes überdeckte Pixelzentrum auf.
template <class Plot>
void rasterize(const ScreenVertex& a, const ScreenVertex& b, const ScreenVertex& c, int w, int h, Plot&& plot) {
    const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    if (!(std::abs(area) > 1e-12f)) return;
    const int x0 = std::max(0, static_cast<int>(std::ceil(std::min({a.x, b.x, c.x}) - 0.5f)));
    const int x1 = std::min(w - 1, static_cast<int>(std::floor(std::max({a.x, b.x, c.x}) - 0.5f)));
    const int y0 = std::max(0, static_cast<int>(std::ceil(std::min({a.y, b.y, c.y}) - 0.5f)));
    const int y1 = std::min(h - 1, static_cast<int>(std::floor(std::max({a.y, b.y, c.y}) - 0.5f)));
    if (x0 > x1 || y0 > y1) return;
    const float inv = 1.0f / area;
    // Baryzentrische Koordinaten als lineare Funktionen von (x, y)
    const float dbx = (c.y - a.y) * inv, dby = -(c.x - a.x) * inv;
    const float dcx = -(b.y - a.y) * inv, dcy = (b.x - a.x) * inv;
    constexpr float eps = -1e-5f;
    for (int y = y0; y <= y1; ++y) {
        const float py = static_cast<float>(y) + 0.5f - a.y;
        for (int x = x0; x <= x1; ++x) {
            const float px = static_cast<float>(x) + 0.5f - a.x;
            const float wb = px * dbx + py * dby;
            const float wc = px * dcx + py * dcy;
            const float wa = 1.0f - wb - wc;
            if (wa >= eps && wb >= eps && wc >= eps)
                plot(static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x),
                     wa * a.w + wb * b.w + wc * c.w);
        }
    }
}

struct Target {
    int w, h;
    std::vector<float> depth;  // 1 / Abstand; 0 = Hintergrund
    std::vector<uint32_t> normal;
    std::vector<Color> color;

    Target(int width, int height, bool withColor) : w(width), h(height) {
        const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
        depth.assign(n, 0.0f);
        normal.resize(n);
        if (withColor) color.resize(n);
    }
};

struct Projection {
    float cx, cy, dist, sx, sy, hw, hh;

    Projection(const Fit& f, float tanX, float tanY, int w, int h)
        : cx(f.cx), cy(f.cy), dist(f.dist), sx(static_cast<float>(w) * 0.5f / tanX),
          sy(static_cast<float>(h) * 0.5f / tanY), hw(static_cast<float>(w) * 0.5f), hh(static_cast<float>(h) * 0.5f) {}

    ScreenVertex project(Vec3f v) const {
        const float w = 1.0f / std::max(dist - v.z, 1e-4f);
        return {hw + (v.x - cx) * w * sx, hh - (v.y - cy) * w * sy, w};
    }
    // Richtung durch ein Pixel, skaliert auf Tiefe 1 (Betrachtungskoordinaten).
    Vec3f ray(float px, float py) const { return {(px - hw) / sx, (hh - py) / sy, -1.0f}; }
    Vec3f eye() const { return {cx, cy, dist}; }
    Vec3f unproject(float px, float py, float w) const { return eye() + ray(px, py) * (1.0f / w); }
};

// Schattenkarte: orthografische Tiefe aus Sicht des Hauptlichts.
struct ShadowMap {
    int size;
    std::vector<float> depth;
    Vec3f right, up, dir;  // dir zeigt zum Licht
    float scale;
    float used[4] = {1e30f, -1e30f, 1e30f, -1e30f};  // belegter Bereich: x von/bis, y von/bis

    void extend(Vec3f m) {
        used[0] = std::min(used[0], m.x);
        used[1] = std::max(used[1], m.x);
        used[2] = std::min(used[2], m.y);
        used[3] = std::max(used[3], m.y);
    }

    ShadowMap(int s, Vec3f toLight) : size(s), depth(static_cast<size_t>(s) * static_cast<size_t>(s), -1e30f), dir(toLight) {
        right = normalize(cross(std::abs(dir.z) < 0.95f ? Vec3f{0, 0, 1} : Vec3f{1, 0, 0}, dir));
        up = cross(dir, right);
        scale = static_cast<float>(size) * 0.5f / 1.05f;
    }
    Vec3f map(Vec3f p) const {
        const float half = static_cast<float>(size) * 0.5f;
        return {half + dot(p, right) * scale, half + dot(p, up) * scale, dot(p, dir)};
    }
    // Anteil des Lichts, der den Punkt erreicht; radius in Texeln.
    float visibility(Vec3f p, int radius, float step, float bias) const {
        const Vec3f m = map(p);
        const float reach = static_cast<float>(radius) * step + 1;
        if (m.x + reach < used[0] || m.x - reach > used[1] || m.y + reach < used[2] || m.y - reach > used[3]) return 1.0f;
        int lit = 0, total = 0;
        for (int j = -radius; j <= radius; ++j)
            for (int i = -radius; i <= radius; ++i) {
                if (radius > 2 && i * i + j * j > radius * radius + 1) continue;
                ++total;
                const int x = static_cast<int>(std::floor(m.x + static_cast<float>(i) * step));
                const int y = static_cast<int>(std::floor(m.y + static_cast<float>(j) * step));
                if (x < 0 || y < 0 || x >= size || y >= size ||
                    depth[static_cast<size_t>(y) * static_cast<size_t>(size) + static_cast<size_t>(x)] <= m.z + bias)
                    ++lit;
            }
        return static_cast<float>(lit) / static_cast<float>(total);
    }
};

// Umgebungsverdeckung in Ausgabeauflösung, danach tiefenbewusst geglättet.
std::vector<float> ambientOcclusion(const Target& t, const Projection& proj, int ss, int w, int h, int samples,
                                    const Budget& budget) {
    const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
    std::vector<float> depth(n), ao(n, 1.0f);
    auto at = [&](int x, int y) { return static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x); };
    auto full = [&](int x, int y) {
        return static_cast<size_t>(y * ss + ss / 2) * static_cast<size_t>(t.w) + static_cast<size_t>(x * ss + ss / 2);
    };
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) depth[at(x, y)] = t.depth[full(x, y)];

    constexpr float radius = 0.22f;  // relativ zur normierten Modellgröße
    const auto fss = static_cast<float>(ss);
    auto position = [&](int x, int y, float d) {
        return proj.unproject((static_cast<float>(x) + 0.5f) * fss, (static_cast<float>(y) + 0.5f) * fss, d);
    };
    // Spiralförmiges Abtastmuster, in 16 Drehungen vorberechnet
    std::vector<ScreenVertex> pattern(static_cast<size_t>(samples) * 16);
    for (size_t r = 0; r < 16; ++r)
        for (size_t s = 0; s < static_cast<size_t>(samples); ++s) {
            const float f = (static_cast<float>(s) + 0.5f) / static_cast<float>(samples);
            const float ang = static_cast<float>(r) * (2.0f * kPi / 16.0f) + static_cast<float>(s) * 2.39996f;
            pattern[r * static_cast<size_t>(samples) + s] = {std::cos(ang) * f, std::sin(ang) * f, 0};
        }
    for (int y = 0; y < h; ++y) {
        budget.check();
        for (int x = 0; x < w; ++x) {
            const float d = depth[at(x, y)];
            if (d <= 0) continue;
            const Vec3f p = position(x, y, d);
            const Vec3f nrm = unpackNormal(t.normal[full(x, y)]);
            const float rPix = radius * d * proj.sx / fss;
            const ScreenVertex* offsets = &pattern[static_cast<size_t>((x & 3) * 4 + (y & 3)) * static_cast<size_t>(samples)];
            float sum = 0;
            for (int s = 0; s < samples; ++s) {
                const int sx = static_cast<int>(static_cast<float>(x) + 0.5f + offsets[s].x * rPix);
                const int sy = static_cast<int>(static_cast<float>(y) + 0.5f + offsets[s].y * rPix);
                if (sx < 0 || sy < 0 || sx >= w || sy >= h || (sx == x && sy == y)) continue;
                const float sd = depth[at(sx, sy)];
                if (sd <= 0) continue;
                const Vec3f v = position(sx, sy, sd) - p;
                const float vv = dot(v, v);
                if (vv > radius * radius * 2) continue;
                sum += std::max(0.0f, dot(v, nrm) - 0.008f) / (vv + 0.0015f) * (1.0f - vv / (radius * radius * 2));
            }
            ao[at(x, y)] = std::clamp(1.0f - 0.24f * sum / static_cast<float>(samples), 0.25f, 1.0f);
        }
    }
    std::vector<float> out(n, 1.0f);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const float d = depth[at(x, y)];
            if (d <= 0) continue;
            float sum = 0, weight = 0;
            for (int j = std::max(0, y - 2); j <= std::min(h - 1, y + 1); ++j)
                for (int i = std::max(0, x - 2); i <= std::min(w - 1, x + 1); ++i)
                    if (std::abs(depth[at(i, j)] - d) < 0.02f * d) {
                        sum += ao[at(i, j)];
                        weight += 1;
                    }
            out[at(x, y)] = weight > 0 ? sum / weight : ao[at(x, y)];
        }
    return out;
}

// Hintergrund: sanfter vertikaler Verlauf um die gewählte Farbe.
Rgb backgroundAt(Rgb base, float v) {
    return mix(mix(base, {1, 1, 1}, 0.22f), base * 0.80f, std::clamp(v, 0.0f, 1.0f));
}

int supersampling(const RenderOptions& o) {
    if (o.fastPreview) return 1;
    const int m = std::max(o.width, o.height);
    switch (o.quality) {
        case Quality::Low: return m <= 384 ? 2 : 1;
        case Quality::High: return m <= 256 ? 4 : m <= 512 ? 3 : 2;
        default: return m <= 256 ? 3 : 2;
    }
}

}  // namespace

template <class Fn>
void Renderer::forEachTriangle(size_t stride, Fn&& fn) const {
    size_t tick = 0;
    for (size_t k = 0; k < scene_.instances.size(); ++k) {
        const Mesh& mesh = *scene_.instances[k].mesh;
        const Affine& m = normalized_[k];
        auto vertex = [&](size_t i) {
            const Vec3d d = m.apply(mesh.vertices[mesh.indices.empty() ? i : mesh.indices[i]]);
            return Vec3f{static_cast<float>(d.x), static_cast<float>(d.y), static_cast<float>(d.z)};
        };
        const size_t count = mesh.triangleCount();
        const Color inst = scene_.instances[k].color;
        for (size_t t = 0; t < count; t += stride) {
            if ((++tick & 0x3FFF) == 0) budget_.check();
            const Color own = mesh.triangleColors.empty() ? kNoColor : mesh.triangleColors[t];
            fn(vertex(t * 3), vertex(t * 3 + 1), vertex(t * 3 + 2), own != kNoColor ? own : inst);
        }
    }
}

Renderer::Renderer(const Scene& scene, const Budget& budget) : scene_(scene), budget_(budget) {
    Bounds bounds;
    for (const Instance& inst : scene.instances) {
        budget.check();
        const Mesh& m = *inst.mesh;
        const size_t n = m.triangleCount() * 3;
        for (size_t i = 0; i < n; ++i) bounds.add(inst.transform.apply(m.vertices[m.indices.empty() ? i : m.indices[i]]));
    }
    const double diagonal = bounds.valid() ? bounds.diagonal() : 0;
    if (!(diagonal > 0) || !std::isfinite(diagonal)) throw ModelError(LoadError::Empty, "no visible geometry");

    const double s = 2.0 / diagonal;
    const Vec3d c = bounds.center();
    Affine norm;
    norm.m[0][0] = norm.m[1][1] = norm.m[2][2] = s;
    norm.m[3][0] = -c.x * s;
    norm.m[3][1] = -c.y * s;
    norm.m[3][2] = -c.z * s;
    for (const Instance& inst : scene.instances) normalized_.push_back(inst.transform.then(norm));
    groundZ_ = static_cast<float>((bounds.lo.z - c.z) * s);
    triangles_ = scene.triangleCount();
}

// Bewertet mehrere Blickwinkel anhand eines kleinen Tiefenbilds: Bildausnutzung,
// Vielfalt der sichtbaren Flächenrichtungen und innere Kanten sprechen für eine Ansicht.
ViewAngles Renderer::bestView() const {
    struct Candidate {
        ViewAngles v;
        float bias;
    };
    static constexpr Candidate kCandidates[] = {
        {{32, 28}, 1.00f},  {{-32, 28}, 0.97f}, {{32, 48}, 0.97f},   {{-32, 48}, 0.94f}, {{60, 28}, 0.93f},
        {{-60, 28}, 0.91f}, {{0, 66}, 0.90f},   {{148, 28}, 0.86f}, {{-148, 28}, 0.85f}, {{12, 20}, 0.92f},
    };
    constexpr int kSize = 56;
    const size_t stride = static_cast<size_t>(triangles_ / 120000 + 1);

    ViewAngles best = kCandidates[0].v;
    float bestScore = -1;
    for (const Candidate& cand : kCandidates) {
        const Basis basis(cand.v);
        Fit fit(kTanHalfFov, kTanHalfFov);
        forEachTriangle(stride, [&](Vec3f a, Vec3f b, Vec3f c, Color) {
            fit.add(basis.toView(a));
            fit.add(basis.toView(b));
            fit.add(basis.toView(c));
        });
        fit.solve();
        const Projection proj(fit, kTanHalfFov, kTanHalfFov, kSize, kSize);
        Target t(kSize, kSize, false);
        forEachTriangle(stride, [&](Vec3f a, Vec3f b, Vec3f c, Color) {
            const Vec3f va = basis.toView(a), vb = basis.toView(b), vc = basis.toView(c);
            Vec3f n = normalize(cross(vb - va, vc - va));
            if (dot(n, proj.eye() - va) < 0) n = n * -1.0f;
            const uint32_t pn = packNormal(n);
            rasterize(proj.project(va), proj.project(vb), proj.project(vc), kSize, kSize, [&](size_t i, float w) {
                if (w > t.depth[i]) {
                    t.depth[i] = w;
                    t.normal[i] = pn;
                }
            });
        });

        int covered = 0, edges = 0;
        std::array<int, 26> bins{};
        for (int y = 0; y < kSize; ++y)
            for (int x = 0; x < kSize; ++x) {
                const size_t i = static_cast<size_t>(y * kSize + x);
                if (t.depth[i] <= 0) continue;
                ++covered;
                const Vec3f n = basis.toWorld(unpackNormal(t.normal[i]));
                auto axis = [](float v) { return v > 0.4f ? 2 : v < -0.4f ? 0 : 1; };
                int bin = axis(n.x) * 9 + axis(n.y) * 3 + axis(n.z);
                ++bins[static_cast<size_t>(std::min(bin, 25))];
                if (x + 1 < kSize && y + 1 < kSize)
                    for (size_t j : {i + 1, i + kSize})
                        if (t.depth[j] > 0 && std::abs(1 / t.depth[j] - 1 / t.depth[i]) > 0.09f) {
                            ++edges;
                            break;
                        }
            }
        if (covered == 0) continue;
        float entropy = 0;
        for (int b : bins)
            if (b) {
                const float p = static_cast<float>(b) / static_cast<float>(covered);
                entropy -= p * std::log2(p);
            }
        const float coverage = static_cast<float>(covered) / (kSize * kSize);
        const float detail = std::min(1.0f, static_cast<float>(edges) / static_cast<float>(covered) * 3.0f);
        const float score = cand.bias * (1.45f * std::sqrt(coverage) + 0.16f * entropy + 0.22f * detail);
        if (score > bestScore) {
            bestScore = score;
            best = cand.v;
        }
    }
    return best;
}

Image Renderer::render(const RenderOptions& o) const {
    const int w = std::clamp(o.width, 8, 2048), h = std::clamp(o.height, 8, 2048);
    const int ss = supersampling(o);
    const bool shadows = !o.fastPreview;
    const bool selfShadows = shadows && o.quality != Quality::Low;
    const Basis basis(o.view ? *o.view : bestView());

    const float aspect = static_cast<float>(w) / static_cast<float>(h);
    const float tanX = kTanHalfFov * std::max(1.0f, aspect), tanY = kTanHalfFov * std::max(1.0f, 1.0f / aspect);
    Fit fit(tanX, tanY);
    forEachTriangle(1, [&](Vec3f a, Vec3f b, Vec3f c, Color) {
        fit.add(basis.toView(a));
        fit.add(basis.toView(b));
        fit.add(basis.toView(c));
    });
    fit.solve();
    const Projection proj(fit, tanX, tanY, w * ss, h * ss);

    // 1. Geometrie in den G-Buffer
    Target t(w * ss, h * ss, true);
    forEachTriangle(1, [&](Vec3f a, Vec3f b, Vec3f c, Color color) {
        const Vec3f va = basis.toView(a), vb = basis.toView(b), vc = basis.toView(c);
        const ScreenVertex pa = proj.project(va), pb = proj.project(vb), pc = proj.project(vc);
        Vec3f n = normalize(cross(vb - va, vc - va));
        // Beidseitig: falsch orientierte Flächen erscheinen trotzdem korrekt beleuchtet.
        if (dot(n, proj.eye() - va) < 0) n = n * -1.0f;
        const uint32_t pn = packNormal(n);
        rasterize(pa, pb, pc, t.w, t.h, [&](size_t i, float iw) {
            if (iw > t.depth[i]) {
                t.depth[i] = iw;
                t.normal[i] = pn;
                t.color[i] = color;
            }
        });
    });

    // 2. Beleuchtung: Hauptlicht links oben hinter der Kamera, Aufhellung von rechts
    const Vec3f viewUp = basis.toView({0, 0, 1});
    const Vec3f key = normalize(Vec3f{-0.42f, 0.0f, 0.55f} + viewUp * 0.78f);
    const Vec3f fill = normalize({0.75f, 0.10f, 0.55f});
    const Vec3f half = normalize(key + Vec3f{0, 0, 1});
    ShadowMap shadow(shadows ? (w > 512 ? 768 : 448) : 1, normalize(basis.toWorld(key)));
    if (shadows)
        forEachTriangle(1, [&](Vec3f a, Vec3f b, Vec3f c, Color) {
            const Vec3f ma = shadow.map(a), mb = shadow.map(b), mc = shadow.map(c);
            for (const Vec3f& m : {ma, mb, mc}) shadow.extend(m);
            rasterize({ma.x, ma.y, ma.z}, {mb.x, mb.y, mb.z}, {mc.x, mc.y, mc.z}, shadow.size, shadow.size,
                      [&](size_t i, float d) { shadow.depth[i] = std::max(shadow.depth[i], d); });
        });
    std::vector<float> ao;
    if (!o.fastPreview)
        ao = ambientOcclusion(t, proj, ss, w, h, o.quality == Quality::High ? 24 : o.quality == Quality::Low ? 8 : 14,
                              budget_);

    // 3. Auflösen: Farbe je Teilpixel linear mitteln, dann nach sRGB wandeln
    const Rgb base = toLinear(o.background);
    const Vec3f eyeWorld = basis.toWorld(proj.eye());
    const auto fss = static_cast<float>(ss);
    Image img{w, h, std::vector<uint32_t>(static_cast<size_t>(w) * static_cast<size_t>(h))};
    for (int y = 0; y < h; ++y) {
        budget_.check();
        for (int x = 0; x < w; ++x) {
            Rgb sum, shaded;
            int covered = 0;
            // Teilpixel derselben Fläche teilen sich eine Beleuchtungsberechnung.
            uint32_t lastNormal = 0;
            Color lastColor = 0;
            const size_t out = static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x);
            for (int sy = y * ss; sy < (y + 1) * ss; ++sy)
                for (int sx = x * ss; sx < (x + 1) * ss; ++sx) {
                    const size_t i = static_cast<size_t>(sy) * static_cast<size_t>(t.w) + static_cast<size_t>(sx);
                    const float d = t.depth[i];
                    if (d <= 0) continue;
                    const bool reuse = covered > 0 && t.normal[i] == lastNormal && t.color[i] == lastColor;
                    ++covered;
                    if (!reuse) {
                        lastNormal = t.normal[i];
                        lastColor = t.color[i];
                        const Vec3f n = unpackNormal(lastNormal);
                        // Sehr dunkle Farben leicht anheben, damit die Form erkennbar bleibt.
                        const Rgb albedo = toLinear(t.color[i] != kNoColor ? t.color[i] : o.modelColor) * 0.95f +
                                           Rgb{0.022f, 0.022f, 0.022f};
                        float keyLight = std::max(0.0f, dot(n, key));
                        if (selfShadows && keyLight > 0) {
                            const Vec3f p = proj.unproject(static_cast<float>(sx) + 0.5f, static_cast<float>(sy) + 0.5f, d);
                            keyLight *= 0.25f + 0.75f * shadow.visibility(basis.toWorld(p + n * 0.012f), 1, 1.0f, 0.006f);
                    }
                    const float occlusion = ao.empty() ? 1.0f : ao[out];
                    const float sky = 0.5f + 0.5f * dot(n, viewUp);
                    const float light = (0.16f + 0.26f * sky) * occlusion + 0.74f * keyLight * (0.5f + 0.5f * occlusion) +
                                        0.13f * std::max(0.0f, dot(n, fill)) * occlusion;
                    const float s2 = std::max(0.0f, dot(n, half));
                    const float s8 = s2 * s2 * s2 * s2 * s2 * s2 * s2 * s2;
                    const float spec = 0.045f * s8 * s8 * keyLight;
                    shaded = albedo * light + Rgb{spec, spec, spec};
                    }

                    // Dezente Konturen an Tiefensprüngen und Knicken
                    float edge = 1.0f;
                    if (sx >= ss && sy >= ss && sx + ss < t.w && sy + ss < t.h) {
                        const size_t dy = static_cast<size_t>(ss) * static_cast<size_t>(t.w), dx = static_cast<size_t>(ss);
                        for (size_t j : {i - dx, i + dx, i - dy, i + dy}) {
                            const float e = t.depth[j];
                            if (e <= 0 || 1 / e - 1 / d > 0.06f) edge = std::min(edge, 0.72f);
                            else if (t.normal[j] != lastNormal && dot(unpackNormal(t.normal[j]), unpackNormal(lastNormal)) < 0.72f)
                                edge = std::min(edge, 0.88f);
                        }
                    }
                    sum = sum + shaded * edge;
                }
            const float inv = 1.0f / static_cast<float>(ss * ss);
            const float coverage = static_cast<float>(covered) * inv;

            float shade = 0;
            const float px = static_cast<float>(x) + 0.5f, py = static_cast<float>(y) + 0.5f;
            if (shadows && covered < ss * ss) {
                const Vec3f ray = basis.toWorld(proj.ray(px * fss, py * fss));
                if (ray.z < -1e-3f && eyeWorld.z > groundZ_) {
                    const Vec3f g = eyeWorld + ray * ((groundZ_ - eyeWorld.z) / ray.z);
                    if (dot(g, g) < 9.0f)
                        shade = 0.34f * (1.0f - shadow.visibility(g, 3, 0.018f * static_cast<float>(shadow.size), 0.004f));
                }
            }
            if (o.transparentBackground) {
                img.pixels[out] = pack(sum * inv, coverage + (1 - coverage) * shade);
            } else {
                const Rgb bg = backgroundAt(base, py / static_cast<float>(h)) * (1 - shade);
                img.pixels[out] = pack(sum * inv + bg * (1 - coverage), 1.0f);
            }
        }
    }
    return img;
}

Image renderPlaceholder(const RenderOptions& o) {
    const int w = std::clamp(o.width, 8, 2048), h = std::clamp(o.height, 8, 2048);
    Image img{w, h, std::vector<uint32_t>(static_cast<size_t>(w) * static_cast<size_t>(h))};
    const Rgb base = toLinear(o.background);
    const bool darkBg = base.r * 0.3f + base.g * 0.6f + base.b * 0.1f < 0.18f;
    const Rgb ink = o.transparentBackground ? Rgb{0.25f, 0.27f, 0.30f}
                    : darkBg                ? Rgb{0.42f, 0.45f, 0.48f}
                                            : Rgb{0.24f, 0.27f, 0.30f};
    // Umriss eines isometrischen Würfels als Liniensegmente im Einheitsquadrat
    struct Seg {
        float ax, ay, bx, by;
    };
    constexpr float q = 0.2338f;
    static constexpr Seg kCube[] = {{0.5f, 0.23f, 0.5f + q, 0.365f}, {0.5f + q, 0.365f, 0.5f + q, 0.635f},
                                    {0.5f + q, 0.635f, 0.5f, 0.77f}, {0.5f, 0.77f, 0.5f - q, 0.635f},
                                    {0.5f - q, 0.635f, 0.5f - q, 0.365f}, {0.5f - q, 0.365f, 0.5f, 0.23f},
                                    {0.5f, 0.5f, 0.5f - q, 0.365f}, {0.5f, 0.5f, 0.5f + q, 0.365f},
                                    {0.5f, 0.5f, 0.5f, 0.77f}};
    const auto size = static_cast<float>(std::min(w, h));
    const float ox = (static_cast<float>(w) - size) / 2, oy = (static_cast<float>(h) - size) / 2;
    const float halfWidth = std::max(0.6f, size * 0.011f);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const float px = static_cast<float>(x) + 0.5f, py = static_cast<float>(y) + 0.5f;
            float d = 1e9f;
            for (const Seg& s : kCube) {
                const float ax = s.ax * size + ox, ay = s.ay * size + oy;
                const float bx = s.bx * size + ox - ax, by = s.by * size + oy - ay;
                const float k = std::clamp(((px - ax) * bx + (py - ay) * by) / (bx * bx + by * by), 0.0f, 1.0f);
                d = std::min(d, std::hypot(px - ax - k * bx, py - ay - k * by));
            }
            const float line = std::clamp(halfWidth - d + 0.5f, 0.0f, 1.0f) * 0.7f;
            const size_t i = static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x);
            if (o.transparentBackground) img.pixels[i] = pack(ink * line, line);
            else img.pixels[i] = pack(mix(backgroundAt(base, py / static_cast<float>(h)), ink, line), 1.0f);
        }
    return img;
}

Scene makeSampleScene() {
    // Sechskantmutter auf einer abgestuften Grundplatte, rein rechnerisch erzeugt.
    auto mesh = std::make_shared<Mesh>();
    auto quad = [&](Vec3f a, Vec3f b, Vec3f c, Vec3f d) {
        mesh->vertices.insert(mesh->vertices.end(), {a, b, c, a, c, d});
    };
    auto ring = [&](int n, auto outer, float inner, float z0, float z1) {
        for (int i = 0; i < n; ++i) {
            const float a0 = 2 * kPi * static_cast<float>(i) / static_cast<float>(n);
            const float a1 = 2 * kPi * static_cast<float>(i + 1) / static_cast<float>(n);
            auto pt = [](float a, float r, float z) { return Vec3f{std::cos(a) * r, std::sin(a) * r, z}; };
            const float r0 = outer(a0), r1 = outer(a1);
            quad(pt(a0, r0, z0), pt(a1, r1, z0), pt(a1, r1, z1), pt(a0, r0, z1));
            quad(pt(a0, r0, z1), pt(a1, r1, z1), pt(a1, inner, z1), pt(a0, inner, z1));
            quad(pt(a0, r0, z0), pt(a0, inner, z0), pt(a1, inner, z0), pt(a1, r1, z0));
            if (inner > 0) quad(pt(a0, inner, z0), pt(a0, inner, z1), pt(a1, inner, z1), pt(a1, inner, z0));
        }
    };
    auto hexagon = [](float r) {
        return [r](float a) {
            const float seg = kPi / 3;
            const float rest = std::fmod(a + 1e-4f, seg) - 1e-4f - seg / 2;
            return r * std::cos(seg / 2) / std::cos(rest);
        };
    };
    ring(96, [](float) { return 20.0f; }, 7.0f, 0, 4);
    ring(96, hexagon(16), 7.0f, 4, 14);
    ring(96, [](float) { return 11.0f; }, 7.0f, 14, 22);
    Scene s;
    s.instances.push_back({std::move(mesh), Affine{}, kNoColor});
    return s;
}

}  // namespace e3dt
