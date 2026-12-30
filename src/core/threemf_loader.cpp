// 3MF: OPC-Container (ZIP) mit XML-Modellteilen. Unterstützt werden die Core-Spezifikation,
// die Production-Erweiterung (p:path, u. a. Bambu Studio/OrcaSlicer), Basismaterialien, Farbgruppen
// sowie Filamentzuordnungen aus den Metadaten von Bambu Studio, OrcaSlicer und PrusaSlicer.
#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>

#include "model_loader.h"
#include "numparse.h"
#include "xml_reader.h"
#include "zip_archive.h"

namespace e3dt {
namespace {

using Event = XmlReader::Event;

constexpr size_t kMaxInstances = 20000;
constexpr int kMaxComponentDepth = 32;
constexpr size_t kMaxModelParts = 10000;
constexpr size_t kMaxMetadata = 32u << 20;

[[noreturn]] void corrupt(const std::string& what) { throw ModelError(LoadError::Corrupt, what); }

double number(std::string_view s) {
    double d;
    if (!parseDouble(s, d) || std::abs(d) > 1e30) corrupt("3mf: invalid number");
    return d;
}

uint32_t integer(std::string_view s) {
    uint32_t v;
    if (!parseUint(s, v)) corrupt("3mf: invalid integer");
    return v;
}

// "#RRGGBB" oder "#RRGGBBAA"; Transparenz wird ignoriert, da Thumbnails opak gezeichnet werden.
Color parseColor(std::string_view s) {
    s = trim(s);
    if (s.size() < 7 || s[0] != '#') return kNoColor;
    uint32_t v = 0;
    for (char c : s.substr(1, 6)) {
        const char l = static_cast<char>(c | 0x20);
        int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (l >= 'a' && l <= 'f') d = l - 'a' + 10;
        else return kNoColor;
        v = v << 4 | static_cast<uint32_t>(d);
    }
    return 0xFF000000u | v;
}

Affine parseTransform(std::string_view s) {
    Affine t;
    s = trim(s);
    if (s.empty()) return t;
    const char* p = s.data();
    const char* end = p + s.size();
    for (int i = 0; i < 12; ++i) {
        while (p != end && isSpace(*p)) ++p;
        double d;
        p = parseDouble(p, end, d);
        if (!p || !std::isfinite(d)) corrupt("3mf: invalid transform");
        t.m[i / 3][i % 3] = d;
    }
    if (p != end) corrupt("3mf: invalid transform");
    return t;
}

// Mehrfarbige Bemalung ("paint_color", "slic3rpe:mmu_segmentation"): Hex-Nibbles eines
// Unterteilungsbaums, letztes Zeichen zuerst. Ermittelt wird der flächenmäßig größte Zustand;
// 0 = unbemalt, n = Filament n.
uint32_t dominantPaintState(std::string_view code) {
    double area[64] = {};
    size_t left = code.size();
    auto nibble = [&]() -> int {
        if (left == 0) return -1;
        const char c = code[--left];
        const char l = static_cast<char>(c | 0x20);
        return c >= '0' && c <= '9' ? c - '0' : l >= 'a' && l <= 'f' ? l - 'a' + 10 : -1;
    };
    std::vector<double> pending{1.0};
    while (!pending.empty() && pending.size() < 256) {
        const double a = pending.back();
        pending.pop_back();
        const int n = nibble();
        if (n < 0) return 0;
        if (const int sides = n & 3) {
            for (int i = 0; i <= sides; ++i) pending.push_back(a / (sides + 1));
            continue;
        }
        uint32_t state = static_cast<uint32_t>(n >> 2);
        if (state == 3) {
            int next = nibble();
            uint32_t extra = 0;
            while (next == 15) {
                extra += 15;
                next = nibble();
            }
            if (next < 0) return 0;
            state = 3 + extra + static_cast<uint32_t>(next);
        }
        if (state < 64) area[state] += a;
    }
    return static_cast<uint32_t>(std::max_element(std::begin(area), std::end(area)) - std::begin(area));
}

struct Component {
    std::string path;  // leer = gleicher Modellteil
    uint32_t objectId = 0;
    Affine transform;
};

struct ObjectResource {
    std::shared_ptr<Mesh> mesh;
    std::vector<Component> components;
    Color color = kNoColor;
    bool isModel = true;
};

struct ModelPart {
    std::unordered_map<uint32_t, ObjectResource> objects;
    std::vector<uint32_t> order;
    std::vector<Component> items;
};

// Slicer-Metadaten zu einem Objekt bzw. Teilvolumen.
struct SlicerVolume {
    uint32_t first = 0, last = 0;  // Dreiecksbereich (PrusaSlicer)
    uint32_t extruder = 0;
    bool printable = true;
};
struct SlicerObject {
    uint32_t extruder = 0;
    std::map<uint32_t, SlicerVolume> parts;  // Bambu/Orca: Komponenten-ID
    std::vector<SlicerVolume> volumes;       // PrusaSlicer
};

class Loader {
public:
    Loader(const ZipArchive& zip, const LoadOptions& opt, const Budget& budget)
        : zip_(zip), opt_(opt), budget_(budget) {}

    Scene load() {
        const std::string root = findRootModel();
        optional([&] { readFilamentColors(); });
        optional([&] { readSlicerConfig("Metadata/model_settings.config"); });
        optional([&] { readSlicerConfig("Metadata/Slic3r_PE_model.config"); });

        ModelPart& part = loadPart(root);
        if (!part.items.empty()) {
            for (const Component& item : part.items) addTopLevel(root, item);
        } else {
            // Ohne <build>: alle Objekte zeigen, die nicht selbst Bestandteil eines anderen sind.
            std::unordered_set<uint32_t> used;
            for (const auto& [id, obj] : part.objects)
                for (const Component& c : obj.components)
                    if (c.path.empty()) used.insert(c.objectId);
            for (uint32_t id : part.order)
                if (!used.contains(id)) addTopLevel(root, Component{{}, id, {}});
        }
        if (scene_.instances.empty()) throw ModelError(LoadError::Empty, "3mf: no geometry");
        return std::move(scene_);
    }

private:
    // Herstellerspezifische Metadaten sind Beiwerk: Fehler darin verhindern keine Vorschau.
    template <class Fn>
    static void optional(Fn&& fn) {
        try {
            fn();
        } catch (const ModelError& e) {
            if (e.code() == LoadError::Io || e.code() == LoadError::Timeout) throw;
        }
    }

    std::string findRootModel() const {
        if (const auto* rels = zip_.find("_rels/.rels")) {
            auto in = zip_.open(*rels);
            XmlReader xml(*in, budget_);
            for (Event e = xml.next(); e != Event::Eof; e = xml.next())
                if (e == Event::Start && xml.name() == "Relationship" && xml.attr("Type").ends_with("/3dmodel")) {
                    std::string target = XmlReader::decode(xml.attr("Target"));
                    if (zip_.find(target)) return target;
                }
        }
        if (zip_.find("3D/3dmodel.model")) return "3D/3dmodel.model";
        for (const auto& e : zip_.entries())
            if (e.name.ends_with(".model")) return e.name;
        corrupt("3mf: no model part");
    }

    std::string readText(std::string_view name) const {
        const auto* e = zip_.find(name);
        if (!e) return {};
        const auto data = zip_.readAll(*e, kMaxMetadata);
        return std::string(data.begin(), data.end());
    }

    void readFilamentColors() {
        if (!opt_.useFileColors) return;
        // Bambu Studio/OrcaSlicer: JSON mit "filament_colour": ["#RRGGBB", ...]
        const std::string json = readText("Metadata/project_settings.config");
        if (size_t p = json.find("\"filament_colour\""); p != std::string::npos) {
            p = json.find('[', p);
            const size_t end = json.find(']', p);
            while (p != std::string::npos && end != std::string::npos) {
                const size_t a = json.find('"', p + 1);
                if (a == std::string::npos || a > end) break;
                const size_t b = json.find('"', a + 1);
                if (b == std::string::npos) break;
                filaments_.push_back(parseColor(std::string_view(json).substr(a + 1, b - a - 1)));
                p = b;
            }
        }
        if (!filaments_.empty()) return;
        // PrusaSlicer: INI-Kommentare, durch Semikolon getrennt.
        const std::string ini = readText("Metadata/Slic3r_PE.config");
        for (std::string_view key : {"; extruder_colour = ", "; filament_colour = "}) {
            const size_t p = ini.find(key);
            if (p == std::string::npos) continue;
            std::string_view line = std::string_view(ini).substr(p + key.size());
            line = line.substr(0, line.find_first_of("\r\n"));
            for (size_t i = 0;; ++i) {
                const size_t semi = line.find(';');
                std::string_view item = trim(line.substr(0, semi));
                if (item.starts_with('"')) item.remove_prefix(1);
                if (filaments_.size() <= i) filaments_.push_back(kNoColor);
                if (filaments_[i] == kNoColor) filaments_[i] = parseColor(item);
                if (semi == std::string_view::npos) break;
                line.remove_prefix(semi + 1);
            }
        }
    }

    void readSlicerConfig(std::string_view name) {
        const auto* entry = zip_.find(name);
        if (!entry) return;
        auto in = zip_.open(*entry);
        XmlReader xml(*in, budget_);
        SlicerObject* obj = nullptr;
        SlicerVolume* vol = nullptr;
        for (Event e = xml.next(); e != Event::Eof; e = xml.next()) {
            const std::string_view n = xml.name();
            if (e == Event::End) {
                if (n == "object") obj = nullptr;
                if (n == "part" || n == "volume") vol = nullptr;
                continue;
            }
            if (n == "object" && xml.depth() == 2) {
                obj = &slicer_[integer(xml.attr("id"))];
            } else if (obj && n == "part") {
                vol = &obj->parts[integer(xml.attr("id"))];
                const std::string_view sub = xml.attr("subtype");
                vol->printable = sub.empty() || sub == "normal_part";
            } else if (obj && n == "volume") {
                vol = &obj->volumes.emplace_back();
                vol->first = integer(xml.attr("firstid"));
                vol->last = integer(xml.attr("lastid"));
            } else if (obj && n == "metadata") {
                const std::string_view key = xml.attr("key"), value = xml.attr("value");
                uint32_t v = 0;
                if (key == "extruder" && parseUint(value, v)) (vol ? vol->extruder : obj->extruder) = v;
                else if (vol && key == "volume_type") vol->printable = value == "ModelPart";
                else if (vol && key == "modifier" && value == "1") vol->printable = false;
            }
        }
    }

    Color filament(uint32_t extruder) const {
        return extruder >= 1 && extruder <= filaments_.size() ? filaments_[extruder - 1] : kNoColor;
    }

    static std::string normalizePath(std::string p) {
        p.erase(0, std::min(p.find_first_not_of('/'), p.size()));
        std::transform(p.begin(), p.end(), p.begin(),
                       [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
        return p;
    }

    ModelPart& loadPart(const std::string& path) {
        const std::string key = normalizePath(path);
        if (const auto it = parts_.find(key); it != parts_.end()) return it->second;
        if (parts_.size() >= kMaxModelParts) throw ModelError(LoadError::TooLarge, "3mf: too many model parts");
        const auto* entry = zip_.find(path);
        if (!entry) corrupt("3mf: missing model part");
        auto in = zip_.open(*entry);
        ModelPart part = parsePart(*in);
        return parts_.emplace(key, std::move(part)).first->second;
    }

    ModelPart parsePart(IByteReader& in) {
        XmlReader xml(in, budget_);
        ModelPart part;
        std::unordered_map<uint32_t, std::vector<Color>> groups;
        std::vector<Color>* group = nullptr;
        ObjectResource* obj = nullptr;
        std::optional<uint32_t> objPid;
        uint32_t objPindex = 0;
        size_t meshDepth = 0;  // >0, solange wir uns in <mesh> befinden

        auto groupColor = [&](uint32_t pid, uint32_t index) -> Color {
            const auto it = groups.find(pid);
            return it != groups.end() && index < it->second.size() ? it->second[index] : kNoColor;
        };

        if (xml.next() != Event::Start || xml.name() != "model") corrupt("3mf: root element is not <model>");
        for (Event e = xml.next(); e != Event::Eof; e = xml.next()) {
            const std::string_view n = xml.name();
            if (e == Event::End) {
                if (n == "mesh" && meshDepth && xml.depth() < meshDepth) {
                    finishMesh(*obj);
                    meshDepth = 0;
                } else if (n == "object") {
                    obj = nullptr;
                } else if (n == "basematerials" || n == "colorgroup") {
                    group = nullptr;
                }
                continue;
            }
            if (meshDepth) {
                Mesh& mesh = *obj->mesh;
                // Nur direkte Kinder von <vertices>/<triangles>; Erweiterungen werden übergangen.
                if (xml.depth() != meshDepth + 2) continue;
                if (n == "vertex") {
                    mesh.vertices.push_back({static_cast<float>(number(xml.attr("x"))),
                                             static_cast<float>(number(xml.attr("y"))),
                                             static_cast<float>(number(xml.attr("z")))});
                    if (++totalVertices_ > opt_.meshTriangleHardLimit * 2)
                        throw ModelError(LoadError::TooLarge, "3mf: too many vertices");
                } else if (n == "triangle") {
                    if (++totalTriangles_ > opt_.meshTriangleHardLimit)
                        throw ModelError(LoadError::TooLarge, "3mf: too many triangles");
                    for (const char* a : {"v1", "v2", "v3"}) mesh.indices.push_back(integer(xml.attr(a)));
                    if (opt_.useFileColors) {
                        const Color c = triangleColor(xml, groupColor, objPid);
                        if (c != kNoColor && mesh.triangleColors.empty())
                            mesh.triangleColors.resize(mesh.indices.size() / 3 - 1, kNoColor);
                        if (c != kNoColor || !mesh.triangleColors.empty()) mesh.triangleColors.push_back(c);
                    }
                }
                continue;
            }
            if (n == "object") {
                const uint32_t id = integer(xml.attr("id"));
                const auto [it, inserted] = part.objects.try_emplace(id);
                if (!inserted) corrupt("3mf: duplicate object id");
                part.order.push_back(id);
                obj = &it->second;
                const std::string_view type = xml.attr("type");
                obj->isModel = type.empty() || type == "model" || type == "surface";
                objPid.reset();
                objPindex = 0;
                if (xml.hasAttr("pid")) {
                    objPid = integer(xml.attr("pid"));
                    if (xml.hasAttr("pindex")) objPindex = integer(xml.attr("pindex"));
                    if (opt_.useFileColors) obj->color = groupColor(*objPid, objPindex);
                }
            } else if (obj && n == "mesh") {
                if (obj->mesh) corrupt("3mf: object has multiple meshes");
                obj->mesh = std::make_shared<Mesh>();
                meshDepth = xml.depth();
            } else if (obj && n == "component") {
                obj->components.push_back({XmlReader::decode(xml.attr("path")), integer(xml.attr("objectid")),
                                           parseTransform(xml.attr("transform"))});
            } else if (n == "basematerials" || n == "colorgroup") {
                group = &groups[integer(xml.attr("id"))];
            } else if (group && n == "base") {
                group->push_back(parseColor(xml.attr("displaycolor")));
            } else if (group && n == "color") {
                group->push_back(parseColor(xml.attr("color")));
            } else if (n == "item") {
                part.items.push_back({XmlReader::decode(xml.attr("path")), integer(xml.attr("objectid")),
                                      parseTransform(xml.attr("transform"))});
            }
        }
        return part;
    }

    template <class GroupColor>
    Color triangleColor(const XmlReader& xml, GroupColor& groupColor, std::optional<uint32_t> objPid) const {
        if (!filaments_.empty()) {
            std::string_view paint = xml.attr("paint_color");
            if (paint.empty()) paint = xml.attr("mmu_segmentation");
            if (!paint.empty())
                if (const uint32_t state = dominantPaintState(paint)) return filament(state);
        }
        if (!xml.hasAttr("p1")) return kNoColor;
        const std::string_view pid = xml.attr("pid");
        if (pid.empty() && !objPid) return kNoColor;
        return groupColor(pid.empty() ? *objPid : integer(pid), integer(xml.attr("p1")));
    }

    static void finishMesh(ObjectResource& obj) {
        const size_t count = obj.mesh->vertices.size();
        for (uint32_t i : obj.mesh->indices)
            if (i >= count) corrupt("3mf: vertex index out of range");
    }

    void addTopLevel(const std::string& rootPath, const Component& item) {
        const SlicerObject* so = nullptr;
        if (const auto it = slicer_.find(item.objectId); it != slicer_.end()) so = &it->second;
        // Ohne ausdrückliche Zuordnung gilt wie im Slicer das erste Filament.
        const Color base = filaments_.empty() ? kNoColor : filament(so && so->extruder ? so->extruder : 1);
        flatten(rootPath, item, Affine{}, base, so, 0);
    }

    void flatten(const std::string& currentPath, const Component& ref, const Affine& outer, Color inherited,
                 const SlicerObject* so, int depth) {
        if (depth > kMaxComponentDepth) corrupt("3mf: component nesting too deep");
        const std::string& path = ref.path.empty() ? currentPath : ref.path;
        ModelPart& part = loadPart(path);
        const auto it = part.objects.find(ref.objectId);
        if (it == part.objects.end()) corrupt("3mf: reference to unknown object");
        ObjectResource& obj = it->second;
        if (!obj.isModel) return;  // Stützstrukturen u. Ä. nicht darstellen

        const Affine t = ref.transform.then(outer);
        if (!t.finite()) corrupt("3mf: invalid transform");
        const Color color = obj.color != kNoColor ? obj.color : inherited;
        if (obj.mesh && !obj.mesh->indices.empty()) {
            auto mesh = depth == 0 && so && !so->volumes.empty() ? applyVolumes(ref.objectId, obj, *so) : obj.mesh;
            instanceTriangles_ += mesh->triangleCount();
            if (scene_.instances.size() >= kMaxInstances || instanceTriangles_ > opt_.meshTriangleHardLimit * 3)
                throw ModelError(LoadError::TooLarge, "3mf: too many instances");
            if (mesh->triangleCount() > 0) scene_.instances.push_back({std::move(mesh), t, color});
        }
        for (const Component& c : obj.components) {
            if (++visitedComponents_ > kMaxInstances * 4)
                throw ModelError(LoadError::TooLarge, "3mf: too many components");
            Color partColor = color;
            if (depth == 0 && so) {
                if (const auto p = so->parts.find(c.objectId); p != so->parts.end()) {
                    if (!p->second.printable) continue;  // Modifikatoren, Stützen-Blocker, Negativvolumen
                    if (const Color f = filament(p->second.extruder); f != kNoColor) partColor = f;
                }
            }
            flatten(path, c, t, partColor, so, depth + 1);
        }
    }

    // PrusaSlicer legt alle Volumen eines Objekts in ein Netz und trennt sie über Dreiecksbereiche.
    std::shared_ptr<Mesh> applyVolumes(uint32_t id, const ObjectResource& obj, const SlicerObject& so) {
        auto& cached = volumeMeshes_[id];
        if (cached) return cached;
        const bool relevant = std::any_of(so.volumes.begin(), so.volumes.end(), [&](const SlicerVolume& v) {
            return !v.printable || filament(v.extruder) != kNoColor;
        });
        if (!relevant) return cached = obj.mesh;
        auto out = std::make_shared<Mesh>();
        out->vertices = obj.mesh->vertices;
        const size_t total = obj.mesh->triangleCount();
        for (const SlicerVolume& v : so.volumes) {
            if (!v.printable) continue;
            for (size_t t = v.first; t <= v.last && t < total; ++t) {
                const auto first = obj.mesh->indices.begin() + static_cast<ptrdiff_t>(t * 3);
                out->indices.insert(out->indices.end(), first, first + 3);
                const Color own = obj.mesh->triangleColors.empty() ? kNoColor : obj.mesh->triangleColors[t];
                out->triangleColors.push_back(own != kNoColor ? own : filament(v.extruder));
            }
            if (out->triangleCount() > total) corrupt("3mf: overlapping volume ranges");
        }
        return cached = out;
    }

    const ZipArchive& zip_;
    const LoadOptions& opt_;
    const Budget& budget_;
    std::vector<Color> filaments_;
    std::unordered_map<uint32_t, SlicerObject> slicer_;
    std::unordered_map<std::string, ModelPart> parts_;
    std::unordered_map<uint32_t, std::shared_ptr<Mesh>> volumeMeshes_;
    Scene scene_;
    size_t totalVertices_ = 0, totalTriangles_ = 0, visitedComponents_ = 0;
    uint64_t instanceTriangles_ = 0;
};

// Vom Erzeuger eingebettetes Vorschaubild, z. B. bei reinen Druckdateien (*.gcode.3mf).
std::vector<uint8_t> embeddedPreview(const ZipArchive& zip) {
    for (const char* name : {"Metadata/plate_1.png", "Metadata/thumbnail.png", "Thumbnails/thumbnail.png",
                             ".thumbnails/thumbnail_3mf.png", "Metadata/thumbnail.jpeg", "Metadata/thumbnail.jpg"})
        if (const auto* e = zip.find(name)) {
            try {
                return zip.readAll(*e, 16u << 20);
            } catch (const ModelError& err) {
                if (err.code() == LoadError::Io) throw;
            }
        }
    return {};
}

class ThreeMfFormat final : public IModelFormat {
public:
    std::string_view name() const override { return "3MF"; }

    bool probe(std::span<const uint8_t> h, uint64_t) const override {
        return h.size() >= 4 && h[0] == 'P' && h[1] == 'K' && (h[2] == 3 || h[2] == 5) && (h[3] == 4 || h[3] == 6);
    }

    Scene load(IByteSource& src, const LoadOptions& opt, const Budget& budget) const override {
        const ZipArchive zip(src);
        try {
            return Loader(zip, opt, budget).load();
        } catch (const ModelError& e) {
            if (e.code() != LoadError::Empty && e.code() != LoadError::TooLarge && e.code() != LoadError::Timeout)
                throw;
            Scene s;
            s.embeddedImage = embeddedPreview(zip);
            if (s.embeddedImage.empty()) throw;
            return s;
        }
    }
};

}  // namespace

const IModelFormat& threeMfFormat() {
    static const ThreeMfFormat f;
    return f;
}

}  // namespace e3dt
