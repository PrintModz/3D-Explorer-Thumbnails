// Plattformunabhängige Ein-/Ausgabe-Schnittstellen, Fehlerklasse und Zeitbudget.
#pragma once
#include <chrono>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace e3dt {

enum class LoadError {
    Io,           // Lesefehler der Quelle (evtl. vorübergehend, Ergebnis nicht zwischenspeichern)
    Corrupt,      // Datei beschädigt oder nicht spezifikationskonform
    Empty,        // Datei gültig, enthält aber keine darstellbare Geometrie
    TooLarge,     // Sicherheitsgrenzen überschritten
    Timeout,      // Zeitbudget überschritten
    Unsupported,  // Format oder Bestandteil wird nicht unterstützt
};

const char* toString(LoadError e);

class ModelError : public std::runtime_error {
public:
    ModelError(LoadError code, const std::string& what) : std::runtime_error(what), code_(code) {}
    LoadError code() const { return code_; }

private:
    LoadError code_;
};

// Begrenzt die Gesamtzeit je Datei, damit präparierte oder riesige Dateien nichts blockieren.
class Budget {
public:
    explicit Budget(std::chrono::milliseconds limit)
        : deadline_(std::chrono::steady_clock::now() + limit) {}
    void check() const {
        if (std::chrono::steady_clock::now() > deadline_)
            throw ModelError(LoadError::Timeout, "time budget exceeded");
    }

private:
    std::chrono::steady_clock::time_point deadline_;
};

// Wahlfreier Zugriff auf eine Datei, einen IStream oder einen Speicherblock.
class IByteSource {
public:
    virtual ~IByteSource() = default;
    virtual uint64_t size() const = 0;
    // Liest bis zu n Bytes ab offset; weniger nur am Dateiende. Wirft ModelError(Io) bei Lesefehlern.
    virtual size_t readAt(uint64_t offset, void* dst, size_t n) = 0;
};

class MemorySource final : public IByteSource {
public:
    explicit MemorySource(std::vector<uint8_t> data) : data_(std::move(data)) {}
    uint64_t size() const override { return data_.size(); }
    size_t readAt(uint64_t offset, void* dst, size_t n) override {
        if (offset >= data_.size()) return 0;
        const size_t avail = data_.size() - static_cast<size_t>(offset);
        if (n > avail) n = avail;
        std::memcpy(dst, data_.data() + offset, n);
        return n;
    }

private:
    std::vector<uint8_t> data_;
};

// Sequenzieller Lesestrom (z. B. entpackter ZIP-Eintrag).
class IByteReader {
public:
    virtual ~IByteReader() = default;
    virtual size_t read(void* dst, size_t n) = 0;  // 0 = Ende
};

}  // namespace e3dt
