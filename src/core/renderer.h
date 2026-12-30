// Software-Renderer: G-Buffer-Rasterung mit Überabtastung, Schatten, Umgebungsverdeckung.
// Benötigt weder GPU noch Grafiktreiber und läuft damit auch in isolierten Shell-Prozessen.
#pragma once
#include <cstdint>
#include <optional>
#include <vector>

#include "io.h"
#include "scene.h"

namespace e3dt {

enum class Quality { Low = 0, Standard = 1, High = 2 };

struct ViewAngles {
    float azimuth = 0;    // Grad; 0 = Blick von vorn (-Y), positiv = nach rechts gewandert
    float elevation = 0;  // Grad über der Druckplatte
};

struct RenderOptions {
    int width = 256;
    int height = 256;
    Color background = 0xFFF1F3F5;
    Color modelColor = 0xFFF08A32;
    // Sonst ist das Bild vollständig deckend: Windows verwirft beim Aktualisieren gespeicherter
    // Vorschaubilder mitunter den Alphakanal, transparente Stellen würden dann schwarz.
    bool transparentBackground = false;
    bool fastPreview = false;  // für interaktives Drehen: ohne Überabtastung und Schatten
    Quality quality = Quality::Standard;
    std::optional<ViewAngles> view;  // leer = automatische Ansicht
};

// 32-Bit-BGRA, oben links beginnend, vormultipliziertes Alpha.
struct Image {
    int width = 0, height = 0;
    std::vector<uint32_t> pixels;
};

// Einmal vorbereitete Szene; mehrfach aus verschiedenen Winkeln darstellbar.
class Renderer {
public:
    // Wirft ModelError(Empty), falls keine sichtbare Geometrie vorhanden ist.
    Renderer(const Scene& scene, const Budget& budget);

    ViewAngles bestView() const;
    Image render(const RenderOptions& options) const;

private:
    template <class Fn>
    void forEachTriangle(size_t stride, Fn&& fn) const;

    const Scene& scene_;
    const Budget& budget_;
    std::vector<Affine> normalized_;  // je Instanz: Modell -> Einheitskugel um den Mittelpunkt
    float groundZ_ = 0;
    uint64_t triangles_ = 0;
};

// Neutrales Ersatzbild für beschädigte, leere oder nicht unterstützte Dateien.
Image renderPlaceholder(const RenderOptions& options);

// Eingebautes Beispielmodell (Vorschau im Einstellungsprogramm, Tests).
Scene makeSampleScene();

}  // namespace e3dt
