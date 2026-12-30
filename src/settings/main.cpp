// Einstellungsprogramm. Ohne Argumente erscheint die Oberfläche; der Installer nutzt die Schalter
//   /register  /unregister  /uninstall  /clearcache  /status      (zusätzlich /quiet)
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <objidl.h>

#include <algorithm>
#include <array>
#include <memory>
#include <string>

namespace Gdiplus {
using std::max;
using std::min;
}  // namespace Gdiplus
#pragma warning(push, 3)
#include <gdiplus.h>
#pragma warning(pop)

#include "../platform/identity.h"
#include "../platform/registration.h"
#include "../platform/settings.h"
#include "../platform/thumbnail.h"
#include "resource.h"

using namespace e3dt;

namespace {

constexpr int kWidth = 860, kHeight = 660;  // logische Pixel bei 96 dpi
constexpr COLORREF kPage = RGB(243, 244, 246), kCard = RGB(255, 255, 255), kText = RGB(28, 30, 33),
                   kMuted = RGB(96, 101, 108), kAccent = RGB(196, 88, 16), kLine = RGB(222, 225, 229);
constexpr COLORREF kGreen = RGB(22, 135, 74), kAmber = RGB(196, 120, 0), kRed = RGB(190, 40, 40);

enum Id : int {
    kStl = 1001, k3mf, kBackground, kModel, kTransparent, kFileColors, kQuality,
    kRegister, kUnregister, kClearCache, kDefaults, kApply,
};

std::wstring text(UINT id) {
    const wchar_t* p = nullptr;
    const int n = LoadStringW(nullptr, id, reinterpret_cast<wchar_t*>(&p), 0);
    return n > 0 ? std::wstring(p, static_cast<size_t>(n)) : std::wstring();
}

template <class... A>
std::wstring format(UINT id, A... args) {
    wchar_t buf[1024];
    const std::wstring f = text(id);
    _snwprintf_s(buf, _TRUNCATE, f.c_str(), args...);
    return buf;
}

std::wstring dllBesideExe() {
    std::wstring path(32768, L'\0');
    path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
    return path.substr(0, path.find_last_of(L'\\') + 1) + kShellDllName;
}

COLORREF toColorRef(Color c) { return RGB(c >> 16 & 255, c >> 8 & 255, c & 255); }
Color fromColorRef(COLORREF c) { return 0xFF000000u | GetRValue(c) << 16 | GetGValue(c) << 8 | GetBValue(c); }

class MainWindow {
public:
    int run(HINSTANCE inst) {
        inst_ = inst;
        saved_ = edit_ = Settings::load();
        WNDCLASSEXW wc{sizeof wc};
        wc.lpfnWndProc = proc;
        wc.hInstance = inst;
        wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(IDI_APP));
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"E3DT.Settings";
        RegisterClassExW(&wc);
        const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
        hwnd_ = CreateWindowExW(WS_EX_CONTROLPARENT, wc.lpszClassName, text(IDS_TITLE).c_str(), style, CW_USEDEFAULT,
                                CW_USEDEFAULT, 100, 100, nullptr, nullptr, inst, this);
        if (!hwnd_) return 1;
        dpi_ = static_cast<int>(GetDpiForWindow(hwnd_));
        RECT rc{0, 0, px(kWidth), px(kHeight)};
        AdjustWindowRectExForDpi(&rc, style, FALSE, WS_EX_CONTROLPARENT, static_cast<UINT>(dpi_));
        MONITORINFO mi{sizeof mi};
        GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &mi);
        const int w = rc.right - rc.left, h = rc.bottom - rc.top;
        const int left = std::max(mi.rcWork.left, (mi.rcWork.left + mi.rcWork.right - w) / 2);
        const int top = std::max(mi.rcWork.top, (mi.rcWork.top + mi.rcWork.bottom - h) / 2);
        SetWindowPos(hwnd_, nullptr, left, top, w, h, SWP_NOZORDER);
        createControls();
        layout();
        refreshStatus();
        syncControls();
        ShowWindow(hwnd_, SW_SHOW);
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (IsDialogMessageW(hwnd_, &msg)) continue;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        return 0;
    }

private:
    int px(int v) const { return MulDiv(v, dpi_, 96); }
    HWND item(int id) const { return GetDlgItem(hwnd_, id); }
    static bool checked(HWND h) { return SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED; }
    static void check(HWND h, bool on) { SendMessageW(h, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0); }

    HWND add(const wchar_t* cls, UINT caption, DWORD style, int id) {
        return CreateWindowExW(0, cls, caption ? text(caption).c_str() : L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, 0,
                               0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), inst_, nullptr);
    }

    void createControls() {
        // Anlegereihenfolge = Tabulatorreihenfolge
        add(L"BUTTON", IDS_STL, BS_AUTOCHECKBOX | WS_GROUP, kStl);
        add(L"BUTTON", IDS_3MF, BS_AUTOCHECKBOX, k3mf);
        add(L"BUTTON", IDS_BACKGROUND, BS_OWNERDRAW, kBackground);
        add(L"BUTTON", IDS_MODEL, BS_OWNERDRAW, kModel);
        const HWND q = add(L"COMBOBOX", 0, CBS_DROPDOWNLIST | WS_VSCROLL, kQuality);
        for (UINT id : {IDS_QUALITY_LOW, IDS_QUALITY_STD, IDS_QUALITY_HIGH})
            SendMessageW(q, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text(id).c_str()));
        add(L"BUTTON", IDS_TRANSPARENT, BS_AUTOCHECKBOX, kTransparent);
        add(L"BUTTON", IDS_FILECOLORS, BS_AUTOCHECKBOX, kFileColors);
        add(L"BUTTON", IDS_REGISTER, BS_OWNERDRAW, kRegister);
        add(L"BUTTON", IDS_UNREGISTER, BS_OWNERDRAW, kUnregister);
        add(L"BUTTON", IDS_CLEAR_CACHE, BS_OWNERDRAW, kClearCache);
        add(L"BUTTON", IDS_DEFAULTS, BS_OWNERDRAW, kDefaults);
        add(L"BUTTON", IDS_APPLY, BS_OWNERDRAW, kApply);
        add(L"BUTTON", IDS_CLOSE, BS_OWNERDRAW, IDCANCEL);
    }

    void makeFonts() {
        auto make = [&](int size, int weight) {
            return CreateFontW(-px(size), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        };
        for (HFONT* f : {&font_, &bold_, &title_})
            if (*f) DeleteObject(*f);
        font_ = make(14, FW_NORMAL);
        bold_ = make(15, FW_SEMIBOLD);
        title_ = make(24, FW_SEMIBOLD);
    }

    void layout() {
        makeFonts();
        const struct {
            int id, x, y, w, h;
        } places[] = {
            {kStl, 40, 126, 360, 24},          {k3mf, 40, 154, 360, 24},          {kBackground, 200, 236, 200, 30},
            {kModel, 200, 274, 200, 30},       {kQuality, 200, 313, 200, 200},    {kTransparent, 40, 350, 360, 24},
            {kFileColors, 40, 378, 360, 24},   {kRegister, 40, 550, 150, 32},     {kUnregister, 202, 550, 150, 32},
            {kClearCache, 460, 550, 180, 32},  {kDefaults, 20, 612, 140, 34},     {kApply, 554, 612, 140, 34},
            {IDCANCEL, 706, 612, 134, 34},
        };
        for (const auto& p : places) {
            SetWindowPos(item(p.id), nullptr, px(p.x), px(p.y), px(p.w), px(p.h), SWP_NOZORDER | SWP_NOACTIVATE);
            SendMessageW(item(p.id), WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
        }
        preview_ = {};
        InvalidateRect(hwnd_, nullptr, TRUE);
    }

    void syncControls() {
        check(item(kStl), edit_.stlEnabled);
        check(item(k3mf), edit_.threeMfEnabled);
        check(item(kTransparent), edit_.transparentBackground);
        check(item(kFileColors), edit_.useFileColors);
        SendMessageW(item(kQuality), CB_SETCURSEL, static_cast<WPARAM>(edit_.quality), 0);
        changed();
    }

    bool lookChanged() const {
        return edit_.background != saved_.background || edit_.modelColor != saved_.modelColor ||
               edit_.transparentBackground != saved_.transparentBackground || edit_.useFileColors != saved_.useFileColors ||
               edit_.quality != saved_.quality;
    }
    bool formatsChanged() const {
        return edit_.stlEnabled != saved_.stlEnabled || edit_.threeMfEnabled != saved_.threeMfEnabled;
    }

    void changed() {
        const bool dirty = lookChanged() || formatsChanged();
        if (!dirty && GetFocus() == item(kApply)) ::SetFocus(item(IDCANCEL));
        EnableWindow(item(kApply), dirty);
        EnableWindow(item(kBackground), !edit_.transparentBackground);
        for (int id : {kBackground, kModel, kApply}) InvalidateRect(item(id), nullptr, TRUE);
        preview_ = {};
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    void refreshStatus() {
        status_ = queryStatus();
        EnableWindow(item(kUnregister), status_.registered);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    void message(const std::wstring& s, UINT icon) { MessageBoxW(hwnd_, s.c_str(), text(IDS_TITLE).c_str(), MB_OK | icon); }

    void apply() {
        const bool look = lookChanged();
        const bool turnedOff = (saved_.stlEnabled && !edit_.stlEnabled) || (saved_.threeMfEnabled && !edit_.threeMfEnabled);
        if (const HRESULT hr = edit_.save(); FAILED(hr)) return message(format(IDS_SAVE_FAILED, hr), MB_ICONERROR);
        if (const HRESULT hr = applyFormats(edit_); FAILED(hr)) message(format(IDS_REG_FAILED, hr), MB_ICONERROR);
        saved_ = edit_;
        refreshStatus();
        changed();
        if (look || turnedOff) askClearCache(look ? IDS_ASK_CLEAR : IDS_ASK_CLEAR_OFF);
    }

    // Windows zeigt gespeicherte Vorschaubilder weiter an, auch wenn sich Aussehen oder Zuständigkeit geändert haben.
    void askClearCache(UINT question) {
        if (MessageBoxW(hwnd_, text(question).c_str(), text(IDS_TITLE).c_str(), MB_YESNO | MB_ICONQUESTION) == IDYES)
            clearCache();
    }

    void clearCache() {
        const HCURSOR old = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
        const HRESULT hr = clearThumbnailCache();
        SetCursor(old);
        if (FAILED(hr)) message(format(IDS_CACHE_FAILED, hr), MB_ICONERROR);
        else message(text(IDS_CACHE_DONE), MB_ICONINFORMATION);
    }

    void setRegistered(bool on) {
        const std::wstring dll = dllBesideExe();
        if (on && GetFileAttributesW(dll.c_str()) == INVALID_FILE_ATTRIBUTES)
            return message(text(IDS_DLL_MISSING), MB_ICONERROR);
        const HRESULT hr = on ? registerExtension(dll, saved_) : unregisterExtension();
        if (FAILED(hr)) message(format(IDS_REG_FAILED, hr), MB_ICONERROR);
        if (!on) ::SetFocus(item(kRegister));
        refreshStatus();
        if (!on && SUCCEEDED(hr)) askClearCache(IDS_ASK_CLEAR_OFF);
    }

    void pickColor(Color& target) {
        static std::array<COLORREF, 16> custom = [] {
            std::array<COLORREF, 16> c{};
            c.fill(RGB(255, 255, 255));
            return c;
        }();
        CHOOSECOLORW cc{sizeof cc};
        cc.hwndOwner = hwnd_;
        cc.rgbResult = toColorRef(target);
        cc.lpCustColors = custom.data();
        cc.Flags = CC_FULLOPEN | CC_RGBINIT;
        if (ChooseColorW(&cc)) {
            target = fromColorRef(cc.rgbResult);
            changed();
        }
    }

    void command(int id, int code) {
        if (id == kQuality) {
            if (code == CBN_SELCHANGE) {
                edit_.quality = static_cast<Quality>(SendMessageW(item(kQuality), CB_GETCURSEL, 0, 0));
                changed();
            }
            return;
        }
        if (code != BN_CLICKED) return;
        switch (id) {
            case kStl: edit_.stlEnabled = checked(item(id)); return changed();
            case k3mf: edit_.threeMfEnabled = checked(item(id)); return changed();
            case kTransparent: edit_.transparentBackground = checked(item(id)); return changed();
            case kFileColors: edit_.useFileColors = checked(item(id)); return changed();
            case kBackground: return pickColor(edit_.background);
            case kModel: return pickColor(edit_.modelColor);
            case kRegister: return setRegistered(true);
            case kUnregister: return setRegistered(false);
            case kClearCache: return clearCache();
            case kDefaults: edit_ = Settings{}; return syncControls();
            case kApply: return apply();
            case IDCANCEL: DestroyWindow(hwnd_); return;
            default: return;
        }
    }

    // ---- Zeichnen ---------------------------------------------------------

    static void roundRect(Gdiplus::Graphics& g, Gdiplus::RectF r, float radius, Gdiplus::Color fill, Gdiplus::Color line) {
        Gdiplus::GraphicsPath p;
        const float d = radius * 2;
        p.AddArc(r.X, r.Y, d, d, 180, 90);
        p.AddArc(r.GetRight() - d, r.Y, d, d, 270, 90);
        p.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0, 90);
        p.AddArc(r.X, r.GetBottom() - d, d, d, 90, 90);
        p.CloseFigure();
        const Gdiplus::SolidBrush b(fill);
        const Gdiplus::Pen pen(line, 1.0f);
        g.FillPath(&b, &p);
        g.DrawPath(&pen, &p);
    }
    static Gdiplus::Color gdip(COLORREF c) { return Gdiplus::Color(255, GetRValue(c), GetGValue(c), GetBValue(c)); }

    void label(HDC dc, const std::wstring& s, int x, int y, int w, int h, HFONT f, COLORREF c, UINT flags = 0) const {
        RECT r{px(x), px(y), px(x + w), px(y + h)};
        SelectObject(dc, f);
        SetTextColor(dc, c);
        SetBkMode(dc, TRANSPARENT);
        DrawTextW(dc, s.c_str(), -1, &r, DT_NOPREFIX | flags);
    }

    void paint(HDC dc) {
        RECT rc;
        GetClientRect(hwnd_, &rc);
        SetDCBrushColor(dc, kPage);
        FillRect(dc, &rc, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        {
            Gdiplus::Graphics g(dc);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            const int cards[][4] = {{20, 90, 408, 100}, {20, 202, 408, 212}, {20, 426, 408, 170}, {440, 90, 400, 324}, {440, 426, 400, 170}};
            for (const auto& c : cards)
                roundRect(g, Gdiplus::RectF(static_cast<float>(px(c[0])), static_cast<float>(px(c[1])),
                                            static_cast<float>(px(c[2])), static_cast<float>(px(c[3]))),
                          static_cast<float>(px(8)), gdip(kCard), gdip(kLine));
            const Gdiplus::SolidBrush dot(gdip(statusColor()));
            g.FillEllipse(&dot, px(41), px(467), px(10), px(10));
        }
        label(dc, text(IDS_TITLE), 20, 18, 700, 34, title_, kText);
        label(dc, text(IDS_SUBTITLE), 21, 54, 700, 22, font_, kMuted);
        label(dc, text(IDS_CARD_FORMATS), 40, 100, 360, 22, bold_, kText);
        label(dc, text(IDS_CARD_LOOK), 40, 212, 360, 22, bold_, kText);
        label(dc, text(IDS_BACKGROUND), 40, 241, 155, 22, font_, kText);
        label(dc, text(IDS_MODEL), 40, 279, 155, 22, font_, kText);
        label(dc, text(IDS_QUALITY), 40, 317, 155, 22, font_, kText);
        label(dc, text(IDS_CARD_SHELL), 40, 436, 360, 22, bold_, kText);
        label(dc, text(IDS_CARD_CACHE), 460, 436, 360, 22, bold_, kText);
        label(dc, text(IDS_CACHE_HINT), 460, 462, 360, 60, font_, kMuted, DT_WORDBREAK);
        label(dc, text(IDS_CARD_PREVIEW), 460, 100, 360, 22, bold_, kText);
        paintStatus(dc);
        paintPreview(dc);
    }

    bool allEffective() const {
        return std::all_of(status_.formats.begin(), status_.formats.end(),
                           [](const FormatStatus& f) { return !f.enabled || f.effective; }) &&
               std::any_of(status_.formats.begin(), status_.formats.end(), [](const FormatStatus& f) { return f.effective; });
    }
    COLORREF statusColor() const {
        if (!status_.registered || !status_.dllPresent) return kRed;
        return allEffective() && !status_.iconsOnly ? kGreen : kAmber;
    }
    void paintStatus(HDC dc) const {
        const UINT id = !status_.registered   ? IDS_ST_OFF
                        : !status_.dllPresent ? IDS_ST_BROKEN
                        : status_.iconsOnly   ? IDS_ST_ICONSONLY
                        : allEffective()      ? IDS_ST_ACTIVE
                                              : IDS_ST_PARTIAL;
        label(dc, text(id), 60, 462, 350, 58, font_, statusColor(), DT_WORDBREAK);
        if (!status_.registered || status_.iconsOnly) return;
        int y = 488;
        for (const FormatStatus& f : status_.formats) {
            const std::wstring name = f.extension == L".stl" ? L"STL" : L"3MF";
            const UINT s = f.effective ? IDS_FMT_ACTIVE : f.enabled ? IDS_FMT_FOREIGN : IDS_FMT_DISABLED;
            label(dc, format(s, name.c_str()), 60, y, 350, 22, font_, kMuted);
            y += 22;
        }
    }

    void paintPreview(HDC dc) {
        const int size = px(256);
        if (!preview_.width) {
            try {
                if (!renderer_) {
                    renderer_ = std::make_unique<Renderer>(sample_, budget_);
                    view_ = renderer_->bestView();
                }
                RenderOptions o = edit_.renderOptions(size);
                o.view = view_;
                preview_ = renderer_->render(o);
            } catch (...) {
                return;
            }
        }
        const HBITMAP bmp = toBitmap(preview_);
        if (!bmp) return;
        const HDC mem = CreateCompatibleDC(dc);
        const HGDIOBJ old = SelectObject(mem, bmp);
        const BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        AlphaBlend(dc, px(640) - size / 2, px(134), preview_.width, preview_.height, mem, 0, 0, preview_.width, preview_.height, bf);
        SelectObject(mem, old);
        DeleteDC(mem);
        DeleteObject(bmp);
    }

    void drawButton(const DRAWITEMSTRUCT& d) const {
        const int id = static_cast<int>(d.CtlID);
        const bool disabled = d.itemState & ODS_DISABLED, pressed = d.itemState & ODS_SELECTED;
        const bool primary = id == kApply && !disabled, color = id == kBackground || id == kModel;
        const bool onPage = id == kDefaults || id == kApply || id == IDCANCEL;
        SetDCBrushColor(d.hDC, onPage ? kPage : kCard);
        FillRect(d.hDC, &d.rcItem, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        const auto w = static_cast<float>(d.rcItem.right - 1), h = static_cast<float>(d.rcItem.bottom - 1);
        const COLORREF fill = primary   ? (pressed ? RGB(160, 70, 10) : kAccent)
                              : pressed ? RGB(232, 234, 237)
                                        : RGB(251, 251, 252);
        Gdiplus::Graphics g(d.hDC);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        const bool focus = (d.itemState & ODS_FOCUS) && !(d.itemState & ODS_NOFOCUSRECT);
        roundRect(g, {0, 0, w, h}, static_cast<float>(px(5)), gdip(fill), gdip(focus ? kText : primary ? fill : RGB(200, 204, 209)));
        if (focus) roundRect(g, {1, 1, w - 2, h - 2}, static_cast<float>(px(4)), gdip(fill), gdip(focus && primary ? kCard : kText));
        RECT r = d.rcItem;
        std::wstring caption(128, L'\0');
        caption.resize(static_cast<size_t>(GetWindowTextW(d.hwndItem, caption.data(), 128)));
        if (color) {
            const Color c = id == kBackground ? edit_.background : edit_.modelColor;
            const auto s = static_cast<float>(px(18));
            roundRect(g, {static_cast<float>(px(8)), (h - s) / 2, s, s}, static_cast<float>(px(3)),
                      gdip(disabled ? RGB(225, 227, 230) : toColorRef(c)), gdip(RGB(150, 155, 160)));
            wchar_t hex[16];
            swprintf_s(hex, L"#%06X", c & 0xFFFFFF);
            caption = hex;
            r.left += px(36);
        }
        g.Flush(Gdiplus::FlushIntentionSync);
        SelectObject(d.hDC, font_);
        SetBkMode(d.hDC, TRANSPARENT);
        SetTextColor(d.hDC, disabled ? RGB(150, 154, 160) : primary ? RGB(255, 255, 255) : kText);
        const UINT prefix = d.itemState & ODS_NOACCEL ? DT_HIDEPREFIX : 0;
        DrawTextW(d.hDC, caption.c_str(), -1, &r, DT_SINGLELINE | DT_VCENTER | (color ? DT_LEFT : DT_CENTER) | prefix);
    }

    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
            case WM_ERASEBKGND: return 1;
            case WM_PAINT: {
                PAINTSTRUCT ps;
                const HDC dc = BeginPaint(hwnd_, &ps);
                RECT rc;
                GetClientRect(hwnd_, &rc);
                const HDC mem = CreateCompatibleDC(dc);
                const HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
                const HGDIOBJ old = SelectObject(mem, bmp);
                paint(mem);
                BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
                SelectObject(mem, old);
                DeleteObject(bmp);
                DeleteDC(mem);
                EndPaint(hwnd_, &ps);
                return 0;
            }
            case WM_CTLCOLORSTATIC:
            case WM_CTLCOLORBTN:
                SetDCBrushColor(reinterpret_cast<HDC>(wp), kCard);
                SetBkColor(reinterpret_cast<HDC>(wp), kCard);
                return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
            case WM_DRAWITEM: drawButton(*reinterpret_cast<const DRAWITEMSTRUCT*>(lp)); return TRUE;
            case WM_COMMAND: command(LOWORD(wp), HIWORD(wp)); return 0;
            case WM_ACTIVATE:
                if (LOWORD(wp) != WA_INACTIVE && item(kUnregister)) refreshStatus();
                return DefWindowProcW(hwnd_, msg, wp, lp);
            case WM_DPICHANGED: {
                dpi_ = HIWORD(wp);
                const RECT& r = *reinterpret_cast<const RECT*>(lp);
                SetWindowPos(hwnd_, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
                layout();
                return 0;
            }
            case WM_DESTROY: PostQuitMessage(0); return 0;
            default: return DefWindowProcW(hwnd_, msg, wp, lp);
        }
    }

    static LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto* self = static_cast<MainWindow*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            self->hwnd_ = h;
            SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        auto* self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        return self ? self->handle(msg, wp, lp) : DefWindowProcW(h, msg, wp, lp);
    }

    HINSTANCE inst_ = nullptr;
    HWND hwnd_ = nullptr;
    int dpi_ = 96;
    HFONT font_ = nullptr, bold_ = nullptr, title_ = nullptr;
    Settings saved_, edit_;
    IntegrationStatus status_;
    Scene sample_ = makeSampleScene();
    Budget budget_{std::chrono::hours(24 * 365)};
    std::unique_ptr<Renderer> renderer_;
    ViewAngles view_;
    Image preview_;
};

struct Arguments {
    bool reg = false, unreg = false, uninstall = false, clear = false, status = false, quiet = false;
    bool any() const { return reg || unreg || uninstall || clear || status; }
};

Arguments parseArguments() {
    Arguments a;
    int n = 0;
    wchar_t** v = CommandLineToArgvW(GetCommandLineW(), &n);
    for (int i = 1; v && i < n; ++i) {
        const std::wstring s = v[i];
        auto is = [&](const wchar_t* name) { return s.size() > 1 && (s[0] == L'/' || s[0] == L'-') && _wcsicmp(s.c_str() + 1, name) == 0; };
        a.reg |= is(L"register");
        a.unreg |= is(L"unregister");
        a.uninstall |= is(L"uninstall");
        a.clear |= is(L"clearcache");
        a.status |= is(L"status");
        a.quiet |= is(L"quiet");
    }
    LocalFree(v);
    return a;
}

// Rückgabe: 0 = Erfolg, 1 = Fehler (bei /status: nicht vollständig aktiv)
int runCommand(const Arguments& a) {
    HRESULT hr = S_OK;
    UINT error = IDS_REG_FAILED;
    if (a.reg) hr = registerExtension(dllBesideExe(), Settings::load());
    if (a.unreg || a.uninstall) hr = unregisterExtension();
    if (a.uninstall && SUCCEEDED(hr)) hr = removeSettings();
    if (a.clear && SUCCEEDED(hr)) {
        hr = clearThumbnailCache();
        error = IDS_CACHE_FAILED;
    }
    if (FAILED(hr)) {
        if (!a.quiet) MessageBoxW(nullptr, format(error, hr).c_str(), text(IDS_TITLE).c_str(), MB_ICONERROR);
        return 1;
    }
    if (a.status) {
        const IntegrationStatus s = queryStatus();
        std::wstring out;
        bool ok = s.registered && s.dllPresent;
        if (!s.registered) out = text(IDS_ST_OFF);
        for (const FormatStatus& f : s.formats) {
            ok = ok && f.effective == f.enabled;
            out += (out.empty() ? L"" : L"\n") +
                   format(f.effective ? IDS_FMT_ACTIVE : f.enabled ? IDS_FMT_FOREIGN : IDS_FMT_DISABLED, f.extension.c_str());
        }
        if (!a.quiet) MessageBoxW(nullptr, out.c_str(), text(IDS_TITLE).c_str(), ok ? MB_ICONINFORMATION : MB_ICONWARNING);
        return ok ? 0 : 1;
    }
    return 0;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    int rc = 1;
    try {
        if (const Arguments a = parseArguments(); a.any()) {
            rc = runCommand(a);
        } else {
            CreateMutexW(nullptr, FALSE, L"3DExplorerThumbnails.Settings");  // vom Installer geprüft (AppMutex)
            Gdiplus::GdiplusStartupInput in;
            ULONG_PTR token = 0;
            Gdiplus::GdiplusStartup(&token, &in, nullptr);
            rc = MainWindow().run(inst);
            Gdiplus::GdiplusShutdown(token);
        }
    } catch (...) {
        rc = 1;
    }
    CoUninitialize();
    return rc;
}
