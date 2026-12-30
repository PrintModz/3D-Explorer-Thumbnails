#include <array>
#include <fstream>
#include <iterator>
#include <random>

#include "builders.h"
#include "test.h"

using namespace e3dt;
using namespace build;

extern std::string g_fixtures;
static Bytes fixture(const char* name) {
    std::ifstream f(g_fixtures + "/" + name, std::ios::binary);
    if (!f) throw TestFailure{"Testdatei fehlt: " + g_fixtures + "/" + name};
    return Bytes(std::istreambuf_iterator<char>(f), {});
}
static bool near(double a, double b, double eps = 1e-4) { return std::abs(a - b) <= eps; }

// ---- STL ----
TEST("stl: binär") {
    const Scene s = load(binaryStl(cube(10, {5, 6, 7})));
    CHECK(s.triangleCount() == 12);
    const Bounds b = bounds(s);
    CHECK(near(b.lo.x, 5) && near(b.lo.y, 6) && near(b.lo.z, 7) && near(b.hi.x, 15) && near(b.hi.z, 17));
}
TEST("stl: binär mit Kopfzeile 'solid'") { CHECK(load(binaryStl(cube(), "solid exported by CAD")).triangleCount() == 12); }
TEST("stl: binär mit angehängten Daten") {
    Bytes b = binaryStl(cube());
    b.insert(b.end(), 37, 0xAB);
    CHECK(load(b).triangleCount() == 12);
}
TEST("stl: binär ohne eingetragene Anzahl") {
    Bytes b = binaryStl(cube());
    std::memset(&b[80], 0xFF, 4);
    CHECK(load(b).triangleCount() == 12);
}
TEST("stl: ASCII mit LF, CRLF und CR") {
    for (const char* eol : {"\n", "\r\n", "\r"}) {
        const Scene s = load(bytes(asciiStl(cube(), eol)));
        CHECK(s.triangleCount() == 12);
        CHECK(near(bounds(s).hi.x, 10));
    }
}
TEST("stl: ASCII Großschreibung, BOM, mehrere Körper, Zahlenformate") {
    const std::string s =
        "\xEF\xBB\xBFSOLID a b c\nFACET NORMAL 0 0 1\nOUTER LOOP\nVERTEX -1.5E+1 .5 0\nVERTEX +1. 0 0\nVERTEX 0 1e0 2\nENDLOOP\nENDFACET\n"
        "ENDSOLID a b c\nsolid\nfacet normal nan nan nan outer loop vertex 0 0 0 vertex 1 0 0 vertex 0 1 0 endloop endfacet\nendsolid";
    const Scene r = load(bytes(s));
    CHECK(r.triangleCount() == 2);
    CHECK(near(bounds(r).lo.x, -15) && near(bounds(r).hi.z, 2));
}
TEST("stl: ASCII über Puffergrenzen hinweg") {
    const auto t = sphere(60, 100);
    CHECK(load(bytes(asciiStl(t))).triangleCount() == t.size());
}
TEST("stl: leer, zu klein, keine Dreiecke") {
    CHECK_ERROR(LoadError::Empty, load({}));
    CHECK_ERROR(LoadError::Unsupported, load(Bytes(20, 1)));
    CHECK_ERROR(LoadError::Empty, load(binaryStl({})));
    CHECK_ERROR(LoadError::Empty, load(bytes("solid leer\nendsolid leer\n")));
}
TEST("stl: abgeschnitten") {
    Bytes b = binaryStl(cube());
    b.resize(b.size() - 77);
    CHECK_ERROR(LoadError::Corrupt, load(b));
    const std::string a = asciiStl(cube());
    for (const char* cut : {"facet normal", "outer loop", "vertex", "endloop", "endfacet"})
        CHECK_ERROR(LoadError::Corrupt, load(bytes(a.substr(0, a.find(cut, a.size() / 2) + (cut[0] == 'f' ? 5 : 0)))));
}
TEST("stl: ungültige Koordinaten") {
    auto t = cube();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    t[0][1].x = nan;
    CHECK(load(binaryStl(t)).triangleCount() == 11);
    for (auto& x : t) x[0].y = nan;
    CHECK_ERROR(LoadError::Corrupt, load(binaryStl(t)));
    CHECK_ERROR(LoadError::Corrupt, load(bytes("solid x\nfacet normal 0 0 1\nouter loop\nvertex 1 abc 2\n")));
}
TEST("stl: Vereinfachung großer Netze") {
    const auto t = sphere(400, 500);
    LoadOptions opt;
    opt.meshTriangleSoftLimit = 100000;
    const Scene s = load(binaryStl(t), opt);
    CHECK(s.triangleCount() > 50000 && s.triangleCount() <= t.size());
    const Bounds b = bounds(s);
    CHECK(near(b.lo.x, -50, 0.5) && near(b.hi.y, 50, 0.5) && near(b.hi.z, 50, 0.5));
    opt.meshTriangleHardLimit = 150000;  // erzwingt ein gröberes Raster
    CHECK(load(binaryStl(t), opt).triangleCount() <= 150000);
    opt.meshTriangleHardLimit = 1000;
    CHECK_ERROR(LoadError::TooLarge, load(binaryStl(t), opt));
}

// ---- 3MF ----
TEST("3mf: einzelnes Objekt") {
    const Scene s = load(cube3mf());
    CHECK(s.triangleCount() == 12 && s.instances.size() == 1);
}
TEST("3mf: mehrere Objekte, Komponenten, Transformationen (Deflate)") {
    const Scene s = load(fixture("zwei-objekte.3mf"));
    CHECK(s.instances.size() == 2);
    CHECK(s.instances[0].color == 0xFF2F7FD0u && s.instances[1].color == 0xFFF2C230u);
    const Bounds b = bounds(s);
    CHECK(near(b.lo.x, 74, 0.01) && near(b.hi.x, 126, 0.01) && near(b.hi.z, 20, 0.01));
}
TEST("3mf: Production-Erweiterung und Filamentfarben") {
    const Scene s = load(fixture("produktionserweiterung.3mf"));
    CHECK(s.instances.size() == 2);  // Modifikator wird nicht dargestellt
    CHECK(s.instances[0].color == 0xFF20A060u && s.instances[1].color == 0xFFE04050u);
    LoadOptions opt;
    opt.useFileColors = false;
    CHECK(load(fixture("produktionserweiterung.3mf"), opt).instances[0].color == kNoColor);
}
TEST("3mf: Farbgruppen je Dreieck") {
    std::string mesh = kCubeMesh;
    mesh.replace(mesh.find("v3='1'/>"), 8, "v3='1' pid='5' p1='1'/>");
    const Scene s = load(threeMf(modelXml("<m:colorgroup id='5'><m:color color='#FF0000'/><m:color color='#00FF0080'/></m:colorgroup>"
                                          "<object id='1' pid='5' pindex='0'>" + mesh + "</object>", "<item objectid='1'/>")));
    CHECK(s.instances[0].color == 0xFFFF0000u);
    CHECK(s.instances[0].mesh->triangleColors[0] == 0xFF00FF00u && s.instances[0].mesh->triangleColors[1] == kNoColor);
}
TEST("3mf: Bemalung (paint_color)") {
    std::string mesh = kCubeMesh;
    mesh.replace(mesh.find("v3='1'/>"), 8, "v3='1' paint_color='8'/>");   // Filament 2
    mesh.replace(mesh.find("v3='2'/>"), 8, "v3='2' paint_color='0C'/>");  // Filament 3
    const Scene s = load(zipStored({{"3D/3dmodel.model", modelXml("<object id='1'>" + mesh + "</object>", "<item objectid='1'/>")},
                                    {"Metadata/project_settings.config", "{\"filament_colour\": [\"#111111\",\"#222222\",\"#333333\"]}"}}));
    CHECK(s.instances[0].color == 0xFF111111u);
    CHECK(s.instances[0].mesh->triangleColors[0] == 0xFF222222u);
    CHECK(s.instances[0].mesh->triangleColors[1] == 0xFF333333u);
    CHECK(s.instances[0].mesh->triangleColors[2] == kNoColor);
}
TEST("3mf: PrusaSlicer-Volumen und Modifikatoren") {
    const Scene s = load(zipStored(
        {{"3D/3dmodel.model", modelXml(std::string("<object id='1'>") + kCubeMesh + "</object>", "<item objectid='1'/>")},
         {"Metadata/Slic3r_PE.config", "; extruder_colour = #FF8000;#0080FF\n; filament_colour = #000000;#000000\n"},
         {"Metadata/Slic3r_PE_model.config",
          "<config><object id='1'><volume firstid='0' lastid='7'><metadata type='volume' key='volume_type' value='ModelPart'/>"
          "<metadata type='volume' key='extruder' value='2'/></volume><volume firstid='8' lastid='11'><metadata type='volume' "
          "key='volume_type' value='ParameterModifier'/></volume></object></config>"}}));
    CHECK(s.triangleCount() == 8);
    CHECK(s.instances[0].color == 0xFFFF8000u && s.instances[0].mesh->triangleColors[0] == 0xFF0080FFu);
}
TEST("3mf: UTF-16-Modell") {
    const std::string x = modelXml(std::string("<object id='1' name='&#xE4;'>") + kCubeMesh + "</object>", "<item objectid='1'/>");
    std::string le = "\xFF\xFE", be = "\xFE\xFF";
    for (char c : x) {
        le += c; le += '\0';
        be += '\0'; be += c;
    }
    CHECK(load(threeMf(le)).triangleCount() == 12);
    CHECK(load(threeMf(be)).triangleCount() == 12);
}
TEST("3mf: ohne build-Elemente") {
    CHECK(load(threeMf(modelXml(std::string("<object id='1'>") + kCubeMesh + "</object><object id='2'><components><component "
                                "objectid='1'/></components></object>", ""))).instances.size() == 1);
}
TEST("3mf: unbekannte Erweiterungen werden übergangen") {
    std::string mesh = kCubeMesh;
    mesh.replace(mesh.find("</mesh>"), 7, "<b:beamlattice><b:beams><b:beam v1='0' v2='6'/></b:beams></b:beamlattice></mesh>");
    CHECK(load(threeMf(modelXml("<s:slicestack id='9'><s:slice ztop='1'><s:vertices><s:vertex x='1' y='1'/></s:vertices></s:slice>"
                                "</s:slicestack><object id='1'>" + mesh + "</object>", "<item objectid='1'/>"))).triangleCount() == 12);
}
TEST("3mf: leeres Modell und eingebettetes Vorschaubild") {
    CHECK_ERROR(LoadError::Empty, load(threeMf(modelXml("", ""))));
    CHECK_ERROR(LoadError::Empty, load(threeMf(modelXml("<object id='1'><mesh><vertices/><triangles/></mesh></object>", "<item objectid='1'/>"))));
    const Scene s = load(zipStored({{"3D/3dmodel.model", modelXml("", "")}, {"Metadata/plate_1.png", "PNGDATEN"}}));
    CHECK(s.instances.empty() && s.embeddedImage.size() == 8);
}
TEST("3mf: beschädigte Archive") {
    CHECK_ERROR(LoadError::Corrupt, load(bytes("PK\x03\x04 kein echtes Archiv")));
    Bytes z = cube3mf();
    CHECK_ERROR(LoadError::Corrupt, load(Bytes(z.begin(), z.begin() + static_cast<ptrdiff_t>(z.size() / 2))));
    z[200] ^= 0x01;  // Prüfsummenfehler
    CHECK_ERROR(LoadError::Corrupt, load(z));
    Bytes d = fixture("zwei-objekte.3mf");
    for (size_t i = 900; i < 1100; ++i) d[i] ^= 0x5A;
    CHECK_ERROR(LoadError::Corrupt, load(d));
    CHECK_ERROR(LoadError::Corrupt, load(zipStored({{"readme.txt", "kein Modell"}})));
}
TEST("3mf: ungültiges XML") {
    const std::string ok = modelXml(std::string("<object id='1'>") + kCubeMesh + "</object>", "<item objectid='1'/>");
    auto broken = [&](const std::string& from, const std::string& to) {
        std::string s = ok;
        s.replace(s.find(from), from.size(), to);
        return threeMf(s);
    };
    CHECK_ERROR(LoadError::Corrupt, load(broken("</build>", "")));
    CHECK_ERROR(LoadError::Corrupt, load(broken("x='10'", "x=10")));
    CHECK_ERROR(LoadError::Corrupt, load(broken("x='10'", "x='zehn'")));
    CHECK_ERROR(LoadError::Corrupt, load(broken("v1='4'", "v1='99'")));
    CHECK_ERROR(LoadError::Corrupt, load(broken("item objectid='1'", "item objectid='7'")));
    CHECK_ERROR(LoadError::Corrupt, load(threeMf("")));
    CHECK_ERROR(LoadError::Corrupt, load(threeMf(ok.substr(0, ok.size() - 30))));
    CHECK_ERROR(LoadError::Corrupt, load(threeMf("<!DOCTYPE x [<!ENTITY a 'aaaa'>]>" + ok.substr(ok.find("<model")))));
}
TEST("3mf: zyklische und explodierende Komponenten") {
    CHECK_ERROR(LoadError::Corrupt, load(threeMf(modelXml("<object id='1'><components><component objectid='1'/></components></object>",
                                                          "<item objectid='1'/>"))));
    std::string r = std::string("<object id='1'>") + kCubeMesh + "</object>";
    for (int i = 2; i < 26; ++i) {
        const std::string c = "<component objectid='" + std::to_string(i - 1) + "'/>";
        r += "<object id='" + std::to_string(i) + "'><components>" + c + c + c + c + "</components></object>";
    }
    CHECK_ERROR(LoadError::TooLarge, load(threeMf(modelXml(r, "<item objectid='25'/>"))));
}
TEST("3mf: Grenzwerte") {
    LoadOptions opt;
    opt.meshTriangleHardLimit = 5;
    CHECK_ERROR(LoadError::TooLarge, load(cube3mf(), opt));
}
TEST("budget: Zeitüberschreitung bricht ab") {
    CHECK_ERROR(LoadError::Timeout, load(binaryStl(sphere(100, 100)), {}, std::chrono::milliseconds(-1)));
}

// ---- Robustheit: zufällig beschädigte Dateien dürfen nur ModelError auslösen ----
static void fuzz(const Bytes& seed, int rounds, unsigned start) {
    LoadOptions opt;
    opt.meshTriangleHardLimit = 200000;
    int loaded = 0;
    for (int i = 0; i < rounds; ++i) {
        std::mt19937 rng(start + static_cast<unsigned>(i));
        Bytes b = seed;
        const int edits = 1 + static_cast<int>(rng() % 12);
        for (int k = 0; k < edits; ++k) {
            const size_t p = rng() % b.size();
            switch (rng() % 4) {
                case 0: b[p] = static_cast<uint8_t>(rng()); break;
                case 1: b[p] ^= static_cast<uint8_t>(1u << (rng() % 8)); break;
                case 2: b.resize(std::max<size_t>(1, p)); break;
                default: b.insert(b.begin() + static_cast<ptrdiff_t>(p), rng() % 40, static_cast<uint8_t>(rng())); break;
            }
        }
        try {
            const Scene s = load(b, opt, std::chrono::seconds(5));
            if (s.instances.empty()) continue;
            const Budget budget(std::chrono::seconds(5));
            RenderOptions o;
            o.width = o.height = 32;
            o.quality = Quality::Low;
            (void)Renderer(s, budget).render(o);
            ++loaded;
        } catch (const ModelError&) {
        }
    }
    std::printf("        %d Varianten, davon %d noch darstellbar\n", rounds, loaded);
}
TEST("fuzz: STL binär") { fuzz(binaryStl(cube()), 4000, 1); }
TEST("fuzz: STL ASCII") { fuzz(bytes(asciiStl(cube())), 4000, 2); }
TEST("fuzz: 3MF unkomprimiert") { fuzz(cube3mf(), 4000, 3); }
TEST("fuzz: 3MF Deflate") { fuzz(fixture("produktionserweiterung.3mf"), 3000, 4); }
TEST("fuzz: XML ohne Prüfsummenschutz") {
    // Verändert nur das XML und verpackt es gültig, damit der XML-/Modellteil erreicht wird.
    const std::string xml = modelXml(std::string("<object id='1'>") + kCubeMesh + "</object><object id='2'><components><component "
                                     "objectid='1' transform='1 0 0 0 1 0 0 0 1 5 5 5'/></components></object>", "<item objectid='2'/>");
    for (unsigned i = 0; i < 6000; ++i) {
        std::mt19937 rng(i);
        std::string x = xml;
        for (unsigned k = 0; k < 1 + rng() % 4; ++k) {
            static const char kChars[] = "<>/='\"&;0123456789-.eE \0abc";
            const size_t p = rng() % x.size();
            if (rng() % 3 == 0) x.erase(p, rng() % 20);
            else x[p] = kChars[rng() % (sizeof kChars - 1)];
        }
        try {
            const Scene s = load(threeMf(x));
            const Budget budget(std::chrono::seconds(5));
            RenderOptions o;
            o.width = o.height = 24;
            o.quality = Quality::Low;
            (void)Renderer(s, budget).render(o);
        } catch (const ModelError&) {
        }
    }
}
