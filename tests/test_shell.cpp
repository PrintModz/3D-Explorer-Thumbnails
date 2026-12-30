// Prüft die fertige DLL über ihre COM-Schnittstellen, ohne sie im System zu registrieren.
#include <windows.h>
#include <objidl.h>
#include <propsys.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <thumbcache.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>

#include "../src/platform/identity.h"
#include "../src/platform/thumbnail.h"
#include "builders.h"
#include "test.h"

using namespace e3dt;
using namespace build;
using Microsoft::WRL::ComPtr;

extern std::wstring g_dll;

namespace {
template <class T>
ComPtr<T> create(REFCLSID clsid) {
    static const HMODULE dll = LoadLibraryW(g_dll.c_str());
    CHECK(dll != nullptr);
    const auto get = reinterpret_cast<HRESULT(STDAPICALLTYPE*)(REFCLSID, REFIID, void**)>(
        reinterpret_cast<void*>(GetProcAddress(dll, "DllGetClassObject")));
    CHECK(get != nullptr);
    ComPtr<IClassFactory> f;
    CHECK(SUCCEEDED(get(clsid, IID_PPV_ARGS(&f))));
    ComPtr<T> obj;
    CHECK(SUCCEEDED(f->CreateInstance(nullptr, IID_PPV_ARGS(&obj))));
    return obj;
}
ComPtr<IStream> stream(const Bytes& b) {
    ComPtr<IStream> s;
    s.Attach(SHCreateMemStream(b.data(), static_cast<UINT>(b.size())));
    return s;
}
int thumbnail(const Bytes& data, UINT cx, HRESULT* result = nullptr) {
    auto provider = create<IThumbnailProvider>(CLSID_ThumbnailProvider);
    ComPtr<IInitializeWithStream> init;
    CHECK(SUCCEEDED(provider.As(&init)));
    CHECK(SUCCEEDED(init->Initialize(stream(data).Get(), STGM_READ)));
    HBITMAP bmp = nullptr;
    WTS_ALPHATYPE alpha{};
    const HRESULT hr = provider->GetThumbnail(cx, &bmp, &alpha);
    if (result) *result = hr;
    if (FAILED(hr)) return 0;
    BITMAP b{};
    CHECK(bmp && GetObjectW(bmp, sizeof b, &b) && b.bmBitsPixel == 32 && alpha == WTSAT_ARGB);
    DeleteObject(bmp);
    return b.bmWidth;
}
// IStream, dessen Lesezugriffe scheitern (z. B. getrenntes Netzlaufwerk)
class BrokenStream final : public IStream {
public:
    IFACEMETHODIMP QueryInterface(REFIID, void**) override { return E_NOINTERFACE; }
    IFACEMETHODIMP_(ULONG) AddRef() override { return 2; }
    IFACEMETHODIMP_(ULONG) Release() override { return 1; }
    IFACEMETHODIMP Read(void*, ULONG, ULONG*) override { return STG_E_READFAULT; }
    IFACEMETHODIMP Write(const void*, ULONG, ULONG*) override { return E_NOTIMPL; }
    IFACEMETHODIMP Seek(LARGE_INTEGER, DWORD, ULARGE_INTEGER*) override { return S_OK; }
    IFACEMETHODIMP SetSize(ULARGE_INTEGER) override { return E_NOTIMPL; }
    IFACEMETHODIMP CopyTo(IStream*, ULARGE_INTEGER, ULARGE_INTEGER*, ULARGE_INTEGER*) override { return E_NOTIMPL; }
    IFACEMETHODIMP Commit(DWORD) override { return S_OK; }
    IFACEMETHODIMP Revert() override { return S_OK; }
    IFACEMETHODIMP LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    IFACEMETHODIMP UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    IFACEMETHODIMP Stat(STATSTG* s, DWORD) override {
        *s = {};
        s->cbSize.QuadPart = 1000;
        return S_OK;
    }
    IFACEMETHODIMP Clone(IStream**) override { return E_NOTIMPL; }
};
}  // namespace

TEST("shell: IThumbnailProvider in verschiedenen Auflösungen") {
    for (UINT cx : {16u, 32u, 48u, 96u, 256u, 768u, 1024u}) CHECK(thumbnail(binaryStl(cube()), cx) == static_cast<int>(cx));
    CHECK(thumbnail(binaryStl(cube()), 2560) == 1024);
    CHECK(thumbnail(cube3mf(), 256) == 256);
}
TEST("shell: fehlerhafte Dateien ergeben ein Ersatzbild") {
    CHECK(thumbnail({}, 96) == 96);
    CHECK(thumbnail(Bytes(5000, 0x41), 96) == 96);
    CHECK(thumbnail(bytes("PK\x03\x04kaputt"), 96) == 96);
    CHECK(thumbnail(threeMf("<model>"), 96) == 96);
}
TEST("shell: Lesefehler werden gemeldet statt zwischengespeichert") {
    auto provider = create<IThumbnailProvider>(CLSID_ThumbnailProvider);
    ComPtr<IInitializeWithStream> init;
    CHECK(SUCCEEDED(provider.As(&init)));
    BrokenStream s;
    CHECK(SUCCEEDED(init->Initialize(&s, STGM_READ)));
    HBITMAP bmp = nullptr;
    WTS_ALPHATYPE alpha{};
    CHECK(FAILED(provider->GetThumbnail(96, &bmp, &alpha)) && !bmp);
}
TEST("shell: ungültige Aufrufe") {
    auto provider = create<IThumbnailProvider>(CLSID_ThumbnailProvider);
    HBITMAP bmp = nullptr;
    WTS_ALPHATYPE alpha{};
    CHECK(provider->GetThumbnail(96, &bmp, &alpha) == E_UNEXPECTED);
    CHECK(provider->GetThumbnail(96, nullptr, nullptr) == E_POINTER);
    ComPtr<IInitializeWithStream> init;
    CHECK(SUCCEEDED(provider.As(&init)));
    CHECK(init->Initialize(nullptr, 0) == E_POINTER);
}
TEST("shell: IPreviewHandler zeichnet und gibt alles frei") {
    const HWND parent = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 320, 240, nullptr, nullptr, nullptr, nullptr);
    for (const Bytes& data : {binaryStl(cube()), bytes("PK\x03\x04kaputt")}) {
        auto preview = create<IPreviewHandler>(CLSID_PreviewHandler);
        ComPtr<IInitializeWithStream> init;
        CHECK(SUCCEEDED(preview.As(&init)) && SUCCEEDED(init->Initialize(stream(data).Get(), STGM_READ)));
        RECT rc{0, 0, 320, 240};
        CHECK(SUCCEEDED(preview->SetWindow(parent, &rc)) && SUCCEEDED(preview->DoPreview()));
        const HWND child = ::GetWindow(parent, GW_CHILD);
        CHECK(child != nullptr);
        SendMessageW(child, WM_LBUTTONDOWN, 0, MAKELPARAM(50, 50));
        SendMessageW(child, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(90, 60));
        SendMessageW(child, WM_LBUTTONUP, 0, MAKELPARAM(90, 60));
        rc.right = 200;
        CHECK(SUCCEEDED(preview->SetRect(&rc)));
        RedrawWindow(child, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
        CHECK(SUCCEEDED(preview->Unload()));
        CHECK(::GetWindow(parent, GW_CHILD) == nullptr);
    }
    DestroyWindow(parent);
}
TEST("shell: Vorschaubilder sind ohne Transparenz-Option vollständig deckend") {
    // Der Windows-Cache verliert beim Aktualisieren den Alphakanal; Transparenz erschiene schwarz.
    auto opaque = [](const Image& i) {
        return !i.pixels.empty() && std::all_of(i.pixels.begin(), i.pixels.end(), [](uint32_t p) { return p >> 24 == 255; });
    };
    Settings settings;
    for (const Bytes& data : {cube3mf(), binaryStl(sphere(20, 30)), Bytes{}, Bytes(500, 7)}) {
        MemorySource source(data);
        ThumbnailResult r;
        CHECK(SUCCEEDED(createThumbnail(source, 96, settings, r)));
        CHECK(opaque(r.image));
    }
    // Eingebettetes, teilweise transparentes PNG
    wchar_t path[MAX_PATH], dir[MAX_PATH];
    CHECK(GetTempPathW(MAX_PATH, dir) && GetTempFileNameW(dir, L"e3d", 0, path));
    CHECK(SUCCEEDED(savePng(Image{2, 1, {0x00000000u, 0xFF0000FFu}}, path)));
    ComPtr<IStream> file;
    CHECK(SUCCEEDED(SHCreateStreamOnFileEx(path, STGM_READ, 0, FALSE, nullptr, &file)));
    Bytes png(65536);
    ULONG n = 0;
    CHECK(SUCCEEDED(file->Read(png.data(), static_cast<ULONG>(png.size()), &n)));
    png.resize(n);
    file.Reset();
    DeleteFileW(path);
    RenderOptions o = settings.renderOptions(2);
    Image decoded;
    CHECK(SUCCEEDED(decodeImage(png, o, decoded)) && opaque(decoded));
    CHECK(decoded.pixels[0] == o.background);
    o.transparentBackground = true;
    CHECK(SUCCEEDED(decodeImage(png, o, decoded)) && !opaque(decoded));
}
