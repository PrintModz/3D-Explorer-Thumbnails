#include <array>

#include "builders.h"
#include "test.h"

using namespace e3dt;
using namespace build;

namespace {
Image render(const Scene& s, RenderOptions o) {
    const Budget budget(std::chrono::seconds(60));
    return Renderer(s, budget).render(o);
}
struct Extent {
    int x0 = 1 << 30, y0 = 1 << 30, x1 = -1, y1 = -1, count = 0;
};
// Deckende Pixel vor transparentem Hintergrund = Modell (Schatten sind halbtransparent)
Extent extent(const Image& i) {
    Extent e;
    for (int y = 0; y < i.height; ++y)
        for (int x = 0; x < i.width; ++x)
            if (i.pixels[static_cast<size_t>(y * i.width + x)] >> 24 > 250) {
                e.x0 = std::min(e.x0, x); e.x1 = std::max(e.x1, x);
                e.y0 = std::min(e.y0, y); e.y1 = std::max(e.y1, y);
                ++e.count;
            }
    return e;
}
RenderOptions transparent(int w, int h) {
    RenderOptions o;
    o.width = w;
    o.height = h;
    o.transparentBackground = true;
    return o;
}
}  // namespace

TEST("render: alle Größen und Qualitätsstufen") {
    const Scene s = load(cube3mf());
    for (int size : {16, 32, 48, 96, 256, 512, 768, 1024})
        for (Quality q : {Quality::Low, Quality::Standard, Quality::High}) {
            RenderOptions o = transparent(size, size);
            o.quality = q;
            const Image i = render(s, o);
            CHECK(i.width == size && i.height == size);
            CHECK(i.pixels.size() == static_cast<size_t>(size) * static_cast<size_t>(size));
            const Extent e = extent(i);
            CHECK(e.count > size * size / 6);
        }
}
TEST("render: zentriert, vollständig im Bild, unverzerrt") {
    const Scene s = load(binaryStl(sphere(60, 80)));
    for (const auto& [w, h] : {std::pair{256, 256}, {400, 200}, {150, 380}}) {
        RenderOptions o = transparent(w, h);
        o.view = ViewAngles{30, 0};
        const Extent e = extent(render(s, o));
        CHECK(e.x0 > 0 && e.y0 > 0 && e.x1 < w - 1 && e.y1 < h - 1);
        CHECK(std::abs((e.x0 + e.x1) - (w - 1)) <= 4 && std::abs((e.y0 + e.y1) - (h - 1)) <= 4);
        CHECK(std::abs((e.x1 - e.x0) - (e.y1 - e.y0)) <= 3);
        CHECK(e.x1 - e.x0 > std::min(w, h) * 7 / 10);
    }
}
TEST("render: unabhängig von Lage und Größe") {
    const Image a = render(load(binaryStl(cube(10))), RenderOptions{});
    for (const auto& [size, offset] : {std::pair{1e-3f, 0.0f}, {1e5f, 0.0f}, {10.0f, 4096.0f}, {1e-12f, 0.0f}, {1e12f, 0.0f}}) {
        const Image b = render(load(binaryStl(cube(size, {offset, -offset, offset}))), RenderOptions{});
        size_t different = 0;
        for (size_t i = 0; i < a.pixels.size(); ++i)
            for (int sh : {0, 8, 16}) different += std::abs(static_cast<int>(a.pixels[i] >> sh & 255) - static_cast<int>(b.pixels[i] >> sh & 255)) > 12;
        CHECK(different < a.pixels.size() / 100);
    }
}
TEST("render: flache und linienförmige Modelle") {
    const Triangle flat{Vec3f{0, 0, 0}, Vec3f{10, 0, 0}, Vec3f{0, 10, 0}};
    CHECK(extent(render(load(binaryStl({flat})), transparent(128, 128))).count > 500);
    const Triangle line{Vec3f{0, 0, 0}, Vec3f{10, 0, 0}, Vec3f{5, 0, 0}};
    (void)render(load(binaryStl({line})), transparent(64, 64));
    const Triangle point{Vec3f{1, 1, 1}, Vec3f{1, 1, 1}, Vec3f{1, 1, 1}};
    CHECK_ERROR(LoadError::Empty, render(load(binaryStl({point})), transparent(64, 64)));
}
TEST("render: Farben aus der Datei und aus den Einstellungen") {
    auto dominant = [](const Image& i) {
        double r = 0, g = 0, b = 0;
        for (uint32_t p : i.pixels)
            if (p >> 24 > 250) { r += p >> 16 & 255; g += p >> 8 & 255; b += p & 255; }
        return r > g && r > b ? 'r' : g > b ? 'g' : 'b';
    };
    RenderOptions o = transparent(96, 96);
    o.modelColor = 0xFF2040E0;
    CHECK(dominant(render(load(cube3mf()), o)) == 'b');
    const Scene s = load(threeMf(modelXml(std::string("<basematerials id='3'><base name='x' displaycolor='#10D020'/></basematerials>"
                                                      "<object id='1' pid='3' pindex='0'>") + kCubeMesh + "</object>", "<item objectid='1'/>")));
    CHECK(dominant(render(s, o)) == 'g');
}
TEST("render: Ersatzbild ist gefüllt und nicht einfarbig") {
    for (int size : {16, 96, 256, 1024}) {
        RenderOptions o;
        o.width = o.height = size;
        const Image i = renderPlaceholder(o);
        const auto mid = static_cast<size_t>(size / 2 * size + size / 2);
        CHECK(i.pixels[mid] >> 24 == 255);
        CHECK(i.pixels[mid] != i.pixels[static_cast<size_t>(size / 2 * size + size / 8)]);
    }
}
TEST("groß: 4,5 Millionen Dreiecke (225 MB)") {
    const Scene s = load(binaryStl(sphere(1500, 1500)));
    CHECK(s.triangleCount() > 1000000);
    CHECK(extent(render(s, transparent(256, 256))).count > 256 * 256 / 3);
}
