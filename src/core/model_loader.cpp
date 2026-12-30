#include "model_loader.h"

namespace e3dt {

const char* toString(LoadError e) {
    switch (e) {
        case LoadError::Io: return "Io";
        case LoadError::Corrupt: return "Corrupt";
        case LoadError::Empty: return "Empty";
        case LoadError::TooLarge: return "TooLarge";
        case LoadError::Timeout: return "Timeout";
        case LoadError::Unsupported: return "Unsupported";
    }
    return "?";
}

std::span<const IModelFormat* const> modelFormats() {
    // Reihenfolge: eindeutige Signaturen zuerst, STL hat keine und kommt zuletzt.
    static const IModelFormat* const formats[] = {&threeMfFormat(), &stlFormat()};
    return formats;
}

Scene loadModel(IByteSource& source, const LoadOptions& options, const Budget& budget) {
    uint8_t head[1024];
    const size_t n = source.readAt(0, head, sizeof head);
    if (n == 0) throw ModelError(LoadError::Empty, "file is empty");
    for (const IModelFormat* f : modelFormats())
        if (f->probe({head, n}, source.size())) return f->load(source, options, budget);
    throw ModelError(LoadError::Unsupported, "unknown file format");
}

}  // namespace e3dt
