// Verbindet Parser, Renderer und Windows: Datei/IStream hinein, fertiges Bild heraus.
#pragma once
#include <objidl.h>

#include <string>

#include "../core/model_loader.h"
#include "settings.h"

namespace e3dt {

// IByteSource über einem IStream (Übergabe durch die Shell).
class StreamSource final : public IByteSource {
public:
    explicit StreamSource(IStream* stream);
    ~StreamSource() override;
    StreamSource(const StreamSource&) = delete;
    StreamSource& operator=(const StreamSource&) = delete;
    uint64_t size() const override { return size_; }
    size_t readAt(uint64_t offset, void* dst, size_t n) override;

private:
    IStream* stream_;
    uint64_t size_ = 0, position_ = ~0ull;
};

struct ThumbnailResult {
    Image image;
    bool placeholder = false;
    std::string detail;  // Diagnose bei Ersatzbildern
};

// Liefert bei inhaltlichen Fehlern ein neutrales Ersatzbild. Nur vorübergehende Fehler
// (Lesefehler, Speichermangel) werden als HRESULT gemeldet, damit Windows sie nicht dauerhaft
// im Thumbnail-Cache ablegt.
HRESULT createThumbnail(IByteSource& source, int size, const Settings& settings, ThumbnailResult& out) noexcept;

// WIC-Helfer
HRESULT decodeImage(const std::vector<uint8_t>& data, const RenderOptions& options, Image& out);
HRESULT savePng(const Image& image, const std::wstring& path);

HBITMAP toBitmap(const Image& image);  // 32-Bit-DIB mit vormultipliziertem Alpha

}  // namespace e3dt
