#include "registration.h"

#include <emptyvc.h>
#include <objbase.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <wrl/client.h>

#include "identity.h"
#include "registry.h"

namespace e3dt {
namespace {

using Microsoft::WRL::ComPtr;

constexpr wchar_t kClasses[] = L"Software\\Classes\\";
constexpr wchar_t kThumbnailIid[] = L"{E357FCCD-A995-4576-B01F-234630154E96}";
constexpr wchar_t kPreviewIid[] = L"{8895B1C6-B41F-4C1C-A562-0D564250836F}";
constexpr wchar_t kPrevhostAppId[] = L"{6D2B5079-2F0B-48DD-AB7F-97CEC514D30B}";
constexpr wchar_t kPreviewHandlers[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\PreviewHandlers";

struct Format {
    const wchar_t* extension;
    bool Settings::* enabled;
};
constexpr Format kFormats[] = {{L".stl", &Settings::stlEnabled}, {L".3mf", &Settings::threeMfEnabled}};

std::wstring guidString(const GUID& g) {
    wchar_t buf[40];
    return StringFromGUID2(g, buf, 40) ? buf : L"";
}

bool sameText(const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) == 0; }

struct Slot {
    const wchar_t* iid;
    std::wstring clsid;
};
std::vector<Slot> slots() {
    return {{kThumbnailIid, guidString(CLSID_ThumbnailProvider)}, {kPreviewIid, guidString(CLSID_PreviewHandler)}};
}

std::wstring extKey(const wchar_t* ext) { return std::wstring(kClasses) + ext; }
std::wstring slotKey(const wchar_t* ext, const wchar_t* iid) { return extKey(ext) + L"\\ShellEx\\" + iid; }
std::wstring backupKey(const wchar_t* ext) { return std::wstring(kSettingsKey) + L"\\Backup\\" + ext; }

HRESULT enableFormat(const wchar_t* ext) {
    for (const Slot& s : slots()) {
        const auto key = slotKey(ext, s.iid);
        const auto current = reg::readString(HKEY_CURRENT_USER, key, nullptr);
        if (current && sameText(*current, s.clsid)) continue;
        if (current && !current->empty())
            if (const HRESULT hr = reg::writeString(HKEY_CURRENT_USER, backupKey(ext), s.iid, *current); FAILED(hr))
                return hr;
        if (const HRESULT hr = reg::writeString(HKEY_CURRENT_USER, key, nullptr, s.clsid); FAILED(hr)) return hr;
    }
    return S_OK;
}

HRESULT disableFormat(const wchar_t* ext) {
    HRESULT result = S_OK;
    for (const Slot& s : slots()) {
        const auto key = slotKey(ext, s.iid);
        const auto current = reg::readString(HKEY_CURRENT_USER, key, nullptr);
        const auto backup = reg::readString(HKEY_CURRENT_USER, backupKey(ext), s.iid);
        // Nur eigene Einträge anfassen; hat inzwischen ein anderes Programm übernommen, bleibt es dabei.
        if (current && sameText(*current, s.clsid)) {
            HRESULT hr;
            if (backup) {
                hr = reg::writeString(HKEY_CURRENT_USER, key, nullptr, *backup);
            } else {
                hr = reg::deleteValue(HKEY_CURRENT_USER, key, nullptr);
                reg::deleteIfEmpty(HKEY_CURRENT_USER, key);
            }
            if (FAILED(hr)) result = hr;
        }
        reg::deleteValue(HKEY_CURRENT_USER, backupKey(ext), s.iid);
    }
    reg::deleteIfEmpty(HKEY_CURRENT_USER, extKey(ext) + L"\\ShellEx");
    reg::deleteIfEmpty(HKEY_CURRENT_USER, extKey(ext));
    reg::deleteIfEmpty(HKEY_CURRENT_USER, backupKey(ext));
    reg::deleteIfEmpty(HKEY_CURRENT_USER, std::wstring(kSettingsKey) + L"\\Backup");
    return result;
}

HRESULT writeClass(const GUID& clsid, const std::wstring& name, const std::wstring& dll) {
    const std::wstring key = std::wstring(kClasses) + L"CLSID\\" + guidString(clsid);
    HRESULT hr = reg::writeString(HKEY_CURRENT_USER, key, nullptr, name);
    if (SUCCEEDED(hr)) hr = reg::writeString(HKEY_CURRENT_USER, key + L"\\InprocServer32", nullptr, dll);
    if (SUCCEEDED(hr)) hr = reg::writeString(HKEY_CURRENT_USER, key + L"\\InprocServer32", L"ThreadingModel", L"Apartment");
    return hr;
}

void notifyShell() { SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr); }

bool isRegistered() {
    return reg::readString(HKEY_CURRENT_USER,
                           std::wstring(kClasses) + L"CLSID\\" + guidString(CLSID_ThumbnailProvider) + L"\\InprocServer32",
                           nullptr)
        .has_value();
}

}  // namespace

HRESULT applyFormats(const Settings& settings) {
    const bool registered = isRegistered();
    HRESULT result = S_OK;
    for (const Format& f : kFormats) {
        const HRESULT hr = registered && settings.*f.enabled ? enableFormat(f.extension) : disableFormat(f.extension);
        if (FAILED(hr)) result = hr;
    }
    notifyShell();
    return result;
}

HRESULT registerExtension(const std::wstring& dllPath, const Settings& settings) {
    if (GetFileAttributesW(dllPath.c_str()) == INVALID_FILE_ATTRIBUTES) return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    const std::wstring name = kProductName;
    HRESULT hr = writeClass(CLSID_ThumbnailProvider, name + L" (Thumbnail)", dllPath);
    if (SUCCEEDED(hr)) hr = writeClass(CLSID_PreviewHandler, name + L" (Preview)", dllPath);
    const std::wstring preview = guidString(CLSID_PreviewHandler);
    const std::wstring previewKey = std::wstring(kClasses) + L"CLSID\\" + preview;
    if (SUCCEEDED(hr)) hr = reg::writeString(HKEY_CURRENT_USER, previewKey, L"AppID", kPrevhostAppId);
    if (SUCCEEDED(hr)) hr = reg::writeString(HKEY_CURRENT_USER, previewKey, L"DisplayName", name);
    if (SUCCEEDED(hr)) hr = reg::writeString(HKEY_CURRENT_USER, kPreviewHandlers, preview.c_str(), name);
    if (SUCCEEDED(hr)) hr = applyFormats(settings);
    return hr;
}

HRESULT unregisterExtension() {
    HRESULT result = S_OK;
    auto keep = [&](HRESULT hr) {
        if (FAILED(hr)) result = hr;
    };
    for (const Format& f : kFormats) keep(disableFormat(f.extension));
    keep(reg::deleteValue(HKEY_CURRENT_USER, kPreviewHandlers, guidString(CLSID_PreviewHandler).c_str()));
    for (const GUID& g : {CLSID_ThumbnailProvider, CLSID_PreviewHandler})
        keep(reg::deleteTree(HKEY_CURRENT_USER, std::wstring(kClasses) + L"CLSID\\" + guidString(g)));
    notifyShell();
    return result;
}

HRESULT removeSettings() { return reg::deleteTree(HKEY_CURRENT_USER, kSettingsKey); }

IntegrationStatus queryStatus() {
    IntegrationStatus st;
    const std::wstring ours = guidString(CLSID_ThumbnailProvider);
    if (const auto dll = reg::readString(HKEY_CURRENT_USER,
                                         std::wstring(kClasses) + L"CLSID\\" + ours + L"\\InprocServer32", nullptr)) {
        st.registered = true;
        st.dllPath = *dll;
        st.dllPresent = GetFileAttributesW(dll->c_str()) != INVALID_FILE_ATTRIBUTES;
    }
    st.iconsOnly = reg::readDword(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced",
                                  L"IconsOnly")
                       .value_or(0) != 0;
    for (const Format& f : kFormats) {
        FormatStatus fs;
        fs.extension = f.extension;
        const auto own = reg::readString(HKEY_CURRENT_USER, slotKey(f.extension, kThumbnailIid), nullptr);
        fs.enabled = own && sameText(*own, ours);
        // Dieselbe Abfrage, mit der auch die Shell den zuständigen Handler ermittelt.
        wchar_t buf[64];
        DWORD n = ARRAYSIZE(buf);
        if (SUCCEEDED(AssocQueryStringW(ASSOCF_NONE, ASSOCSTR_SHELLEXTENSION, f.extension, kThumbnailIid, buf, &n)))
            fs.activeHandler = buf;
        fs.effective = sameText(fs.activeHandler, ours);
        st.formats.push_back(std::move(fs));
    }
    return st;
}

HRESULT clearThumbnailCache() {
    constexpr wchar_t kKey[] =
        L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\VolumeCaches\\Thumbnail Cache";
    const auto clsidText = reg::readString(HKEY_LOCAL_MACHINE, kKey, nullptr);
    CLSID clsid;
    if (!clsidText || FAILED(CLSIDFromString(clsidText->c_str(), &clsid))) return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    ComPtr<IEmptyVolumeCache> handler;
    HRESULT hr = CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&handler));
    if (FAILED(hr)) return hr;

    HKEY key;
    if (const LSTATUS s = RegOpenKeyExW(HKEY_LOCAL_MACHINE, kKey, 0, KEY_READ, &key); s != ERROR_SUCCESS)
        return HRESULT_FROM_WIN32(static_cast<DWORD>(s));
    wchar_t volume[MAX_PATH] = L"C:\\";
    if (GetWindowsDirectoryW(volume, MAX_PATH) >= 3) volume[3] = 0;
    LPWSTR display = nullptr, description = nullptr;
    DWORD flags = 0;
    hr = handler->Initialize(key, volume, &display, &description, &flags);
    CoTaskMemFree(display);
    CoTaskMemFree(description);
    if (hr == S_OK) {
        DWORDLONG used = 0;
        handler->GetSpaceUsed(&used, nullptr);
        hr = handler->Purge(static_cast<DWORDLONG>(-1), nullptr);
    }
    DWORD ignored = 0;
    handler->Deactivate(&ignored);
    RegCloseKey(key);
    notifyShell();
    return FAILED(hr) ? hr : S_OK;
}

}  // namespace e3dt
