#include "thumbnail.h"

#include <wincodec.h>
#include <wrl/client.h>

#include <new>

namespace e3dt {
namespace {
using Microsoft::WRL::ComPtr;

constexpr std::chrono::seconds kTimeLimit{20};

HRESULT createFactory(ComPtr<IWICImagingFactory>& f) {
    return CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f));
}
}  // namespace

StreamSource::StreamSource(IStream* stream) : stream_(stream) {
    STATSTG st{};
    if (SUCCEEDED(stream->Stat(&st, STATFLAG_NONAME))) {
        size_ = st.cbSize.QuadPart;
    } else {
        ULARGE_INTEGER end{};
        if (FAILED(stream->Seek({}, STREAM_SEEK_END, &end))) throw ModelError(LoadError::Io, "stream: size unavailable");
        size_ = end.QuadPart;
    }
    stream_->AddRef();
}

StreamSource::~StreamSource() { stream_->Release(); }

size_t StreamSource::readAt(uint64_t offset, void* dst, size_t n) {
    if (offset >= size_) return 0;
    if (offset != position_) {
        LARGE_INTEGER li;
        li.QuadPart = static_cast<LONGLONG>(offset);
        if (FAILED(stream_->Seek(li, STREAM_SEEK_SET, nullptr))) throw ModelError(LoadError::Io, "stream: seek failed");
        position_ = offset;
    }
    size_t total = 0;
    while (total < n) {
        ULONG got = 0;
        const auto want = static_cast<ULONG>(std::min<size_t>(n - total, 4u << 20));
        const HRESULT hr = stream_->Read(static_cast<uint8_t*>(dst) + total, want, &got);
        if (FAILED(hr)) {
            position_ = ~0ull;
            throw ModelError(LoadError::Io, "stream: read failed");
        }
        total += got;
        if (got == 0) break;
    }
    position_ += total;
    return total;
}

HRESULT createThumbnail(IByteSource& source, int size, const Settings& settings, ThumbnailResult& out) noexcept {
    try {
        const RenderOptions options = settings.renderOptions(size);
        try {
            const Budget budget(kTimeLimit);
            LoadOptions load;
            load.useFileColors = settings.useFileColors;
            const Scene scene = loadModel(source, load, budget);
            if (scene.instances.empty() && !scene.embeddedImage.empty()) {
                if (SUCCEEDED(decodeImage(scene.embeddedImage, options, out.image))) return S_OK;
                throw ModelError(LoadError::Empty, "no geometry, preview image unreadable");
            }
            out.image = Renderer(scene, budget).render(options);
        } catch (const ModelError& e) {
            if (e.code() == LoadError::Io) return HRESULT_FROM_WIN32(ERROR_READ_FAULT);
            out.detail = std::string(toString(e.code())) + ": " + e.what();
            out.placeholder = true;
            out.image = renderPlaceholder(options);
        }
        return S_OK;
    } catch (const std::bad_alloc&) {
        return E_OUTOFMEMORY;
    } catch (...) {
        return E_FAIL;
    }
}

HRESULT decodeImage(const std::vector<uint8_t>& data, const RenderOptions& options, Image& out) {
    ComPtr<IWICImagingFactory> factory;
    HRESULT hr = createFactory(factory);
    if (FAILED(hr)) return hr;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICBitmapScaler> scaler;
    ComPtr<IWICFormatConverter> converter;
    if (FAILED(hr = factory->CreateStream(&stream))) return hr;
    if (FAILED(hr = stream->InitializeFromMemory(const_cast<BYTE*>(data.data()), static_cast<DWORD>(data.size())))) return hr;
    if (FAILED(hr = factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder))) return hr;
    if (FAILED(hr = decoder->GetFrame(0, &frame))) return hr;
    UINT w = 0, h = 0;
    if (FAILED(hr = frame->GetSize(&w, &h))) return hr;
    if (w == 0 || h == 0 || w > 16384 || h > 16384) return WINCODEC_ERR_BADIMAGE;
    const double s = std::min(static_cast<double>(options.width) / w, static_cast<double>(options.height) / h);
    const UINT tw = std::max(1u, static_cast<UINT>(w * s)), th = std::max(1u, static_cast<UINT>(h * s));
    if (FAILED(hr = factory->CreateFormatConverter(&converter))) return hr;
    if (FAILED(hr = converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                          WICBitmapPaletteTypeCustom)))
        return hr;
    if (FAILED(hr = factory->CreateBitmapScaler(&scaler))) return hr;
    if (FAILED(hr = scaler->Initialize(converter.Get(), tw, th, WICBitmapInterpolationModeFant))) return hr;
    std::vector<uint32_t> px(static_cast<size_t>(tw) * th);
    if (FAILED(hr = scaler->CopyPixels(nullptr, tw * 4, static_cast<UINT>(px.size() * 4), reinterpret_cast<BYTE*>(px.data()))))
        return hr;
    if (!options.transparentBackground)
        for (uint32_t& p : px) {
            const uint32_t inv = 255 - (p >> 24);
            uint32_t flat = 0xFF000000u;
            for (int sh : {0, 8, 16})
                flat |= std::min(255u, (p >> sh & 255) + (options.background >> sh & 255) * inv / 255) << sh;
            p = flat;
        }
    out = Image{static_cast<int>(tw), static_cast<int>(th), std::move(px)};
    return S_OK;
}

HRESULT savePng(const Image& img, const std::wstring& path) {
    ComPtr<IWICImagingFactory> factory;
    HRESULT hr = createFactory(factory);
    if (FAILED(hr)) return hr;
    const UINT w = static_cast<UINT>(img.width), h = static_cast<UINT>(img.height);
    ComPtr<IWICBitmap> bitmap;
    ComPtr<IWICFormatConverter> converter;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(hr = factory->CreateBitmapFromMemory(w, h, GUID_WICPixelFormat32bppPBGRA, w * 4,
                                                    static_cast<UINT>(img.pixels.size() * 4),
                                                    reinterpret_cast<BYTE*>(const_cast<uint32_t*>(img.pixels.data())), &bitmap)))
        return hr;
    if (FAILED(hr = factory->CreateFormatConverter(&converter))) return hr;
    if (FAILED(hr = converter->Initialize(bitmap.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                          WICBitmapPaletteTypeCustom)))
        return hr;
    if (FAILED(hr = factory->CreateStream(&stream))) return hr;
    if (FAILED(hr = stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE))) return hr;
    if (FAILED(hr = factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder))) return hr;
    if (FAILED(hr = encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache))) return hr;
    if (FAILED(hr = encoder->CreateNewFrame(&frame, nullptr))) return hr;
    if (FAILED(hr = frame->Initialize(nullptr))) return hr;
    if (FAILED(hr = frame->WriteSource(converter.Get(), nullptr))) return hr;
    if (FAILED(hr = frame->Commit())) return hr;
    return encoder->Commit();
}

HBITMAP toBitmap(const Image& img) {
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = img.width;
    bi.bmiHeader.biHeight = -img.height;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    const HBITMAP bmp = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bmp) memcpy(bits, img.pixels.data(), img.pixels.size() * 4);
    return bmp;
}

}  // namespace e3dt
