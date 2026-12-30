#include "settings.h"

#include "identity.h"
#include "registry.h"

namespace e3dt {

Settings Settings::load() {
    Settings s;
    const HKEY r = HKEY_CURRENT_USER;
    auto flag = [&](const wchar_t* name, bool& target) {
        if (const auto v = reg::readDword(r, kSettingsKey, name)) target = *v != 0;
    };
    auto color = [&](const wchar_t* name, Color& target) {
        if (const auto v = reg::readDword(r, kSettingsKey, name)) target = 0xFF000000u | *v;
    };
    flag(L"StlEnabled", s.stlEnabled);
    flag(L"3mfEnabled", s.threeMfEnabled);
    flag(L"UseFileColors", s.useFileColors);
    flag(L"TransparentBackground", s.transparentBackground);
    color(L"BackgroundColor", s.background);
    color(L"ModelColor", s.modelColor);
    if (const auto q = reg::readDword(r, kSettingsKey, L"Quality"); q && *q <= 2) s.quality = static_cast<Quality>(*q);
    return s;
}

HRESULT Settings::save() const {
    const struct {
        const wchar_t* name;
        DWORD value;
    } values[] = {{L"StlEnabled", stlEnabled},
                  {L"3mfEnabled", threeMfEnabled},
                  {L"UseFileColors", useFileColors},
                  {L"TransparentBackground", transparentBackground},
                  {L"BackgroundColor", background & 0xFFFFFF},
                  {L"ModelColor", modelColor & 0xFFFFFF},
                  {L"Quality", static_cast<DWORD>(quality)}};
    for (const auto& v : values)
        if (const HRESULT hr = reg::writeDword(HKEY_CURRENT_USER, kSettingsKey, v.name, v.value); FAILED(hr)) return hr;
    return S_OK;
}

RenderOptions Settings::renderOptions(int size) const {
    RenderOptions o;
    o.width = o.height = size;
    o.background = background;
    o.modelColor = modelColor;
    o.transparentBackground = transparentBackground;
    o.quality = quality;
    return o;
}

}  // namespace e3dt
