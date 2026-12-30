// Formatneutrale Szenendarstellung: jeder Parser liefert eine Scene, der Renderer kennt nur diese.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "math3d.h"

namespace e3dt {

// 0xAARRGGBB; 0 bedeutet "keine Farbangabe".
using Color = uint32_t;
constexpr Color kNoColor = 0;

struct Mesh {
    std::vector<Vec3f> vertices;
    std::vector<uint32_t> indices;    // leer = je drei Eckpunkte bilden ein Dreieck
    std::vector<Color> triangleColors;  // leer oder ein Wert je Dreieck

    size_t triangleCount() const { return (indices.empty() ? vertices.size() : indices.size()) / 3; }
};

struct Instance {
    std::shared_ptr<const Mesh> mesh;
    Affine transform;
    Color color = kNoColor;
};

struct Scene {
    std::vector<Instance> instances;
    std::vector<uint8_t> embeddedImage;  // PNG/JPEG aus dem Container, falls keine Geometrie vorhanden ist

    uint64_t triangleCount() const {
        uint64_t n = 0;
        for (const auto& i : instances) n += i.mesh->triangleCount();
        return n;
    }
};

}  // namespace e3dt
