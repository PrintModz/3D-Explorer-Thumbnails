// Formatregister. Neue Formate (OBJ, PLY, AMF, STEP ...) implementieren IModelFormat
// und werden in modelFormats() eingetragen; Renderer und Shell bleiben unverändert.
#pragma once
#include <span>
#include <string_view>

#include "io.h"
#include "scene.h"

namespace e3dt {

struct LoadOptions {
    bool useFileColors = true;
    size_t meshTriangleSoftLimit = 4'000'000;   // darüber wird STL-Geometrie beim Lesen vereinfacht
    size_t meshTriangleHardLimit = 12'000'000;  // Obergrenze der im Speicher gehaltenen Dreiecke
};

class IModelFormat {
public:
    virtual ~IModelFormat() = default;
    virtual std::string_view name() const = 0;
    // Erkennt das Format am Dateiinhalt (die Shell übergibt keinen Dateinamen).
    virtual bool probe(std::span<const uint8_t> head, uint64_t fileSize) const = 0;
    virtual Scene load(IByteSource& source, const LoadOptions& options, const Budget& budget) const = 0;
};

const IModelFormat& stlFormat();
const IModelFormat& threeMfFormat();
std::span<const IModelFormat* const> modelFormats();

// Erkennt das Format und lädt die Szene. Wirft ModelError.
Scene loadModel(IByteSource& source, const LoadOptions& options, const Budget& budget);

}  // namespace e3dt
