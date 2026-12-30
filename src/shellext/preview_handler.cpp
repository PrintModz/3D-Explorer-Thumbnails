// IPreviewHandler für das Vorschaufenster: zeigt das Modell und lässt es mit der Maus drehen.
// Läuft im von Windows bereitgestellten Prozess prevhost.exe.
#include <shobjidl.h>
#include <propsys.h>
#include <windowsx.h>
#include <wrl/client.h>

#include <memory>
#include <new>

#include "../platform/thumbnail.h"
#include "module.h"

namespace e3dt {
namespace {

using Microsoft::WRL::ComPtr;
constexpr wchar_t kWindowClass[] = L"E3DT.Preview";
constexpr std::chrono::seconds kLoadLimit{15};

class PreviewHandler final : public IInitializeWithStream,
                             public IPreviewHandler,
                             public IOleWindow,
                             public IObjectWithSite {
public:
    IFACEMETHODIMP QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid == IID_IUnknown || iid == IID_IPreviewHandler) *out = static_cast<IPreviewHandler*>(this);
        else if (iid == IID_IInitializeWithStream) *out = static_cast<IInitializeWithStream*>(this);
        else if (iid == IID_IOleWindow) *out = static_cast<IOleWindow*>(this);
        else if (iid == IID_IObjectWithSite) *out = static_cast<IObjectWithSite*>(this);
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
        stream_ = stream;
        return S_OK;
    }

    IFACEMETHODIMP SetWindow(HWND parent, const RECT* rc) override {
        if (!parent || !rc) return E_INVALIDARG;
        parent_ = parent;
        rect_ = *rc;
        if (window_) SetParent(window_, parent_);
        place();
        return S_OK;
    }
    IFACEMETHODIMP SetRect(const RECT* rc) override {
        if (!rc) return E_INVALIDARG;
        rect_ = *rc;
        place();
        return S_OK;
    }

    IFACEMETHODIMP DoPreview() override {
        if (window_ || !parent_ || !stream_) return E_FAIL;
        try {
            load();
        } catch (const std::bad_alloc&) {
            return E_OUTOFMEMORY;
        } catch (...) {
            return E_FAIL;
        }
        WNDCLASSW wc{};
        wc.lpfnWndProc = windowProc;
        wc.hInstance = g_module;
        wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
        wc.lpszClassName = kWindowClass;
        wc.style = CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW;
        RegisterClassW(&wc);  // schlägt bei erneuter Registrierung unschädlich fehl
        window_ = CreateWindowExW(0, kWindowClass, L"", WS_CHILD | WS_VISIBLE, rect_.left, rect_.top,
                                  rect_.right - rect_.left, rect_.bottom - rect_.top, parent_, nullptr, g_module, this);
        return window_ ? S_OK : HRESULT_FROM_WIN32(GetLastError());
    }

    IFACEMETHODIMP Unload() override {
        if (window_) DestroyWindow(window_);
        window_ = nullptr;
        renderer_.reset();
        scene_ = {};
        image_ = {};
        stream_.Reset();
        return S_OK;
    }

    IFACEMETHODIMP SetFocus() override {
        if (!window_) return S_FALSE;
        ::SetFocus(window_);
        return S_OK;
    }
    IFACEMETHODIMP QueryFocus(HWND* h) override {
        if (!h) return E_INVALIDARG;
        *h = GetFocus();
        return *h ? S_OK : HRESULT_FROM_WIN32(GetLastError());
    }
    IFACEMETHODIMP TranslateAccelerator(MSG* msg) override {
        ComPtr<IPreviewHandlerFrame> frame;
        return site_ && SUCCEEDED(site_.As(&frame)) ? frame->TranslateAccelerator(msg) : S_FALSE;
    }

    IFACEMETHODIMP GetWindow(HWND* h) override {
        if (!h) return E_INVALIDARG;
        *h = parent_;
        return S_OK;
    }
    IFACEMETHODIMP ContextSensitiveHelp(BOOL) override { return E_NOTIMPL; }

    IFACEMETHODIMP SetSite(IUnknown* site) override {
        site_ = site;
        return S_OK;
    }
    IFACEMETHODIMP GetSite(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        return site_ ? site_->QueryInterface(iid, out) : E_FAIL;
    }

private:
    ~PreviewHandler() {
        if (window_) DestroyWindow(window_);
    }

    void load() {
        settings_ = Settings::load();
        try {
            const Budget budget(kLoadLimit);
            StreamSource source(stream_.Get());
            LoadOptions opt;
            opt.useFileColors = settings_.useFileColors;
            scene_ = loadModel(source, opt, budget);
            if (!scene_.instances.empty()) {
                renderer_ = std::make_unique<Renderer>(scene_, renderBudget_);
                view_ = initialView_ = renderer_->bestView();
            }
        } catch (const ModelError&) {
            renderer_.reset();  // Ersatzbild wird gezeichnet
            scene_ = {};
        }
    }

    void place() {
        if (window_)
            SetWindowPos(window_, nullptr, rect_.left, rect_.top, rect_.right - rect_.left, rect_.bottom - rect_.top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
    }

    void draw(int w, int h) {
        RenderOptions o = settings_.renderOptions(w);
        o.height = h;
        o.transparentBackground = false;
        o.fastPreview = dragging_;
        try {
            if (renderer_) {
                o.view = view_;
                image_ = renderer_->render(o);
            } else {
                image_ = renderPlaceholder(o);
                Image picture;
                if (!scene_.embeddedImage.empty() && SUCCEEDED(decodeImage(scene_.embeddedImage, o, picture))) {
                    image_ = Image{o.width, o.height, std::vector<uint32_t>(static_cast<size_t>(w) * static_cast<size_t>(h),
                                                                             o.background)};
                    blend(picture);
                }
            }
        } catch (...) {
            image_ = {};
        }
    }

    // Eingebettetes Bild mittig über den Hintergrund legen (vormultipliziertes Alpha).
    void blend(const Image& src) {
        const int ox = (image_.width - src.width) / 2, oy = (image_.height - src.height) / 2;
        for (int y = 0; y < src.height; ++y)
            for (int x = 0; x < src.width; ++x) {
                const uint32_t s = src.pixels[static_cast<size_t>(y) * static_cast<size_t>(src.width) + static_cast<size_t>(x)];
                uint32_t& d = image_.pixels[static_cast<size_t>(y + oy) * static_cast<size_t>(image_.width) +
                                            static_cast<size_t>(x + ox)];
                const uint32_t inv = 255 - (s >> 24);
                uint32_t r = 0xFF000000u;
                for (int sh : {0, 8, 16}) r |= std::min(255u, (s >> sh & 255) + (d >> sh & 255) * inv / 255) << sh;
                d = r;
            }
    }

    void paint() {
        PAINTSTRUCT ps;
        const HDC dc = BeginPaint(window_, &ps);
        RECT rc;
        GetClientRect(window_, &rc);
        if (rc.right >= 8 && rc.bottom >= 8) {
            // Sehr große Fenster kleiner berechnen und hochskalieren.
            const int limit = dragging_ ? 700 : 1600;
            const double s = std::min(1.0, static_cast<double>(limit) / std::max(rc.right, rc.bottom));
            const int w = std::max(8, static_cast<int>(rc.right * s)), h = std::max(8, static_cast<int>(rc.bottom * s));
            if (dirty_ || image_.width != w || image_.height != h) draw(w, h);
            dirty_ = false;
            if (!image_.pixels.empty()) {
                BITMAPINFO bi{};
                bi.bmiHeader.biSize = sizeof bi.bmiHeader;
                bi.bmiHeader.biWidth = image_.width;
                bi.bmiHeader.biHeight = -image_.height;
                bi.bmiHeader.biPlanes = 1;
                bi.bmiHeader.biBitCount = 32;
                SetStretchBltMode(dc, HALFTONE);
                StretchDIBits(dc, 0, 0, rc.right, rc.bottom, 0, 0, image_.width, image_.height, image_.pixels.data(), &bi,
                              DIB_RGB_COLORS, SRCCOPY);
            }
        }
        EndPaint(window_, &ps);
    }

    void redraw() {
        dirty_ = true;
        InvalidateRect(window_, nullptr, FALSE);
    }

    LRESULT message(UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
            case WM_ERASEBKGND: return 1;
            case WM_PAINT: paint(); return 0;
            case WM_LBUTTONDOWN:
                ::SetFocus(window_);
                if (renderer_) {
                    SetCapture(window_);
                    dragging_ = true;
                    last_ = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                }
                return 0;
            case WM_MOUSEMOVE:
                if (dragging_) {
                    const POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                    view_.azimuth -= static_cast<float>(p.x - last_.x) * 0.5f;
                    view_.elevation = std::clamp(view_.elevation + static_cast<float>(p.y - last_.y) * 0.5f, -85.0f, 85.0f);
                    last_ = p;
                    redraw();
                }
                return 0;
            case WM_LBUTTONUP: ReleaseCapture(); return 0;
            case WM_CAPTURECHANGED:
                if (dragging_) {
                    dragging_ = false;
                    redraw();
                }
                return 0;
            case WM_LBUTTONDBLCLK:
                view_ = initialView_;
                redraw();
                return 0;
            default: return DefWindowProcW(window_, msg, wp, lp);
        }
    }

    static LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto* self = static_cast<PreviewHandler*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            self->window_ = hwnd;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        auto* self = reinterpret_cast<PreviewHandler*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
        if (msg == WM_NCDESTROY) {
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            self->window_ = nullptr;
            return DefWindowProcW(hwnd, msg, wp, lp);
        }
        return self->message(msg, wp, lp);
    }

    std::atomic<long> refs_{1};
    ComPtr<IStream> stream_;
    ComPtr<IUnknown> site_;
    HWND parent_ = nullptr, window_ = nullptr;
    RECT rect_{};
    Settings settings_;
    Budget renderBudget_{std::chrono::hours(24 * 365)};
    Scene scene_;
    std::unique_ptr<Renderer> renderer_;
    ViewAngles view_, initialView_;
    Image image_;
    bool dirty_ = true, dragging_ = false;
    POINT last_{};
    ModuleRef module_;
};

}  // namespace

HRESULT createPreviewHandler(REFIID iid, void** out) {
    auto* p = new (std::nothrow) PreviewHandler;
    if (!p) return E_OUTOFMEMORY;
    const HRESULT hr = p->QueryInterface(iid, out);
    p->Release();
    return hr;
}

}  // namespace e3dt
