// IThumbnailProvider. Weil die Klasse IInitializeWithStream verwendet, lädt Windows sie in einen
// isolierten Ersatzprozess (dllhost.exe): Selbst ein Absturz träfe nie den Explorer.
#include <propsys.h>
#include <thumbcache.h>
#include <wrl/client.h>

#include <new>

#include "../platform/thumbnail.h"
#include "module.h"

namespace e3dt {
namespace {

constexpr UINT kMaxThumbnail = 1024;  // Größere Anforderungen skaliert die Shell selbst hoch

class ThumbnailProvider final : public IInitializeWithStream, public IThumbnailProvider {
public:
    IFACEMETHODIMP QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid == IID_IUnknown || iid == IID_IThumbnailProvider) *out = static_cast<IThumbnailProvider*>(this);
        else if (iid == IID_IInitializeWithStream) *out = static_cast<IInitializeWithStream*>(this);
        else return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return static_cast<ULONG>(++refs_); }
    IFACEMETHODIMP_(ULONG) Release() override {
        const long r = --refs_;
        if (r == 0) delete this;
        return static_cast<ULONG>(r);
    }

    IFACEMETHODIMP Initialize(IStream* stream, DWORD) override {
        if (!stream) return E_POINTER;
        if (stream_) return HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED);
        stream_ = stream;
        return S_OK;
    }

    IFACEMETHODIMP GetThumbnail(UINT cx, HBITMAP* bitmap, WTS_ALPHATYPE* alpha) override {
        if (!bitmap || !alpha) return E_POINTER;
        *bitmap = nullptr;
        *alpha = WTSAT_UNKNOWN;
        if (!stream_) return E_UNEXPECTED;
        try {
            StreamSource source(stream_.Get());
            ThumbnailResult result;
            const int size = static_cast<int>(std::clamp(cx, 16u, kMaxThumbnail));
            if (const HRESULT hr = createThumbnail(source, size, Settings::load(), result); FAILED(hr)) return hr;
            *bitmap = toBitmap(result.image);
            if (!*bitmap) return E_OUTOFMEMORY;
            *alpha = WTSAT_ARGB;
            return S_OK;
        } catch (const std::bad_alloc&) {
            return E_OUTOFMEMORY;
        } catch (...) {
            return E_FAIL;
        }
    }

private:
    ~ThumbnailProvider() = default;
    std::atomic<long> refs_{1};
    Microsoft::WRL::ComPtr<IStream> stream_;
    ModuleRef module_;
};

}  // namespace

HRESULT createThumbnailProvider(REFIID iid, void** out) {
    auto* p = new (std::nothrow) ThumbnailProvider;
    if (!p) return E_OUTOFMEMORY;
    const HRESULT hr = p->QueryInterface(iid, out);
    p->Release();
    return hr;
}

}  // namespace e3dt
