// Diagnosewerkzeug für Entwickler:
//   ThumbTool render <Datei> <Ziel.png> [Größe]   Bild direkt mit der eigenen Engine berechnen
//   ThumbTool shell  <Datei> <Ziel.png> [Größe]   Thumbnail über die Windows-Shell anfordern
//                                                 (gleicher Weg wie im Explorer, Cache umgangen)
//   ThumbTool cached <Datei> <Ziel.png> [Größe]   wie "shell", aber mit Windows-Thumbnail-Cache
//   ThumbTool preview <Datei> <Ziel.png>          Vorschau-Handler in prevhost.exe ausführen
//                                                 (gleicher Weg wie im Vorschaufenster)
//   ThumbTool sample <Ziel.png> [Größe]           eingebautes Beispielmodell
#include <propsys.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <thumbcache.h>
#include <wrl/client.h>

#include <chrono>
#include <cstdio>
#include <string>

#include "../../src/platform/identity.h"
#include "../../src/platform/thumbnail.h"

using Microsoft::WRL::ComPtr;
using namespace e3dt;

namespace {

int fail(const char* what, HRESULT hr) {
    std::printf("FEHLER %s: 0x%08lX\n", what, static_cast<unsigned long>(hr));
    return 1;
}

int renderFile(const wchar_t* in, const wchar_t* out, int size) {
    ComPtr<IStream> stream;
    if (const HRESULT hr = SHCreateStreamOnFileEx(in, STGM_READ | STGM_SHARE_DENY_NONE, 0, FALSE, nullptr, &stream); FAILED(hr))
        return fail("Datei öffnen", hr);
    StreamSource source(stream.Get());
    ThumbnailResult result;
    if (const HRESULT hr = createThumbnail(source, size, Settings::load(), result); FAILED(hr)) return fail("Rendern", hr);
    if (const HRESULT hr = savePng(result.image, out); FAILED(hr)) return fail("PNG", hr);
    std::printf("%s %dx%d %s\n", result.placeholder ? "ERSATZBILD" : "OK", result.image.width, result.image.height,
                result.detail.c_str());
    return 0;
}

int shellThumbnail(const wchar_t* in, const wchar_t* out, int size, WTS_FLAGS flags) {
    wchar_t full[32768];
    if (!GetFullPathNameW(in, ARRAYSIZE(full), full, nullptr)) return fail("Pfad", HRESULT_FROM_WIN32(GetLastError()));
    ComPtr<IShellItem> item;
    HRESULT hr = SHCreateItemFromParsingName(full, nullptr, IID_PPV_ARGS(&item));
    if (FAILED(hr)) return fail("ShellItem", hr);
    ComPtr<IThumbnailCache> cache;
    hr = CoCreateInstance(CLSID_LocalThumbnailCache, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&cache));
    if (FAILED(hr)) return fail("ThumbnailCache", hr);
    ComPtr<ISharedBitmap> shared;
    WTS_CACHEFLAGS state{};
    hr = cache->GetThumbnail(item.Get(), static_cast<UINT>(size), flags, &shared, &state, nullptr);
    if (FAILED(hr)) return fail("GetThumbnail", hr);
    HBITMAP bmp = nullptr;
    if (FAILED(hr = shared->GetSharedBitmap(&bmp))) return fail("Bitmap", hr);
    DIBSECTION dib{};
    if (GetObjectW(bmp, sizeof dib, &dib) != sizeof dib || dib.dsBm.bmBitsPixel != 32) return fail("DIB", E_UNEXPECTED);
    Image img{dib.dsBm.bmWidth, dib.dsBm.bmHeight, {}};
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), img.width, -img.height, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    img.pixels.resize(static_cast<size_t>(img.width) * static_cast<size_t>(img.height));
    const HDC dc = GetDC(nullptr);
    GetDIBits(dc, bmp, 0, static_cast<UINT>(img.height), img.pixels.data(), &bi, DIB_RGB_COLORS);
    ReleaseDC(nullptr, dc);
    if (FAILED(hr = savePng(img, out))) return fail("PNG", hr);
    std::printf("OK %dx%d%s\n", img.width, img.height, state & WTS_CACHED ? " (im Windows-Cache)" : "");
    return 0;
}

int previewPane(const wchar_t* in, const wchar_t* out) {
    ComPtr<IStream> stream;
    HRESULT hr = SHCreateStreamOnFileEx(in, STGM_READ | STGM_SHARE_DENY_NONE, 0, FALSE, nullptr, &stream);
    if (FAILED(hr)) return fail("Datei öffnen", hr);
    ComPtr<IPreviewHandler> handler;
    hr = CoCreateInstance(CLSID_PreviewHandler, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&handler));
    if (FAILED(hr)) return fail("prevhost.exe", hr);
    ComPtr<IInitializeWithStream> init;
    if (FAILED(hr = handler.As(&init)) || FAILED(hr = init->Initialize(stream.Get(), STGM_READ))) return fail("Initialize", hr);
    RECT rc{0, 0, 420, 480};
    const HWND window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP | WS_VISIBLE,
                                        60, 60, rc.right, rc.bottom, nullptr, nullptr, nullptr, nullptr);
    if (FAILED(hr = handler->SetWindow(window, &rc)) || FAILED(hr = handler->DoPreview())) return fail("DoPreview", hr);
    DWORD pid = 0;
    if (const HWND child = GetWindow(window, GW_CHILD)) GetWindowThreadProcessId(child, &pid);
    for (const ULONGLONG end = GetTickCount64() + 1500; GetTickCount64() < end; Sleep(10))
        for (MSG msg; PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&msg);
    Image img{rc.right, rc.bottom, {}};
    img.pixels.resize(static_cast<size_t>(rc.right) * static_cast<size_t>(rc.bottom));
    const HDC screen = GetDC(window), mem = CreateCompatibleDC(screen);
    const HBITMAP bmp = CreateCompatibleBitmap(screen, rc.right, rc.bottom);
    const HGDIOBJ old = SelectObject(mem, bmp);
    BitBlt(mem, 0, 0, rc.right, rc.bottom, screen, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), img.width, -img.height, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    GetDIBits(mem, bmp, 0, static_cast<UINT>(rc.bottom), img.pixels.data(), &bi, DIB_RGB_COLORS);
    for (uint32_t& p : img.pixels) p |= 0xFF000000u;
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(window, screen);
    handler->Unload();
    DestroyWindow(window);
    if (FAILED(hr = savePng(img, out))) return fail("PNG", hr);
    std::printf("OK Vorschau, Prozess-ID %lu (eigene %lu)\n", pid, GetCurrentProcessId());
    return pid && pid != GetCurrentProcessId() ? 0 : 1;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    const std::wstring mode = argc > 1 ? argv[1] : L"";
    const auto start = std::chrono::steady_clock::now();
    int rc = 2;
    try {
        if (mode == L"sample" && argc >= 3) {
            const Scene scene = makeSampleScene();
            const Budget budget(std::chrono::seconds(20));
            const HRESULT hr = savePng(
                Renderer(scene, budget).render(Settings::load().renderOptions(argc > 3 ? _wtoi(argv[3]) : 256)), argv[2]);
            rc = FAILED(hr) ? fail("PNG", hr) : 0;
        } else if (argc >= 4) {
            const int size = argc > 4 ? _wtoi(argv[4]) : 256;
            if (mode == L"render") rc = renderFile(argv[2], argv[3], size);
            if (mode == L"shell")
                rc = shellThumbnail(argv[2], argv[3], size,
                                    static_cast<WTS_FLAGS>(WTS_FORCEEXTRACTION | WTS_SCALETOREQUESTEDSIZE));
            if (mode == L"preview") rc = previewPane(argv[2], argv[3]);
            if (mode == L"cached") rc = shellThumbnail(argv[2], argv[3], size, WTS_EXTRACT);
        }
    } catch (const std::exception& e) {
        std::printf("FEHLER %s\n", e.what());
        rc = 1;
    }
    if (rc == 2) std::printf("Aufruf: ThumbTool render|shell|cached|preview <Datei> <Ziel.png> [Größe]\n");
    else
        std::printf("%lld ms\n", static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                                            std::chrono::steady_clock::now() - start)
                                                            .count()));
    CoUninitialize();
    return rc;
}
