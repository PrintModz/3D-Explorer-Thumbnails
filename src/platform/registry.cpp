#include "registry.h"

namespace e3dt::reg {
namespace {
HRESULT ignoreMissing(LSTATUS s) {
    return s == ERROR_FILE_NOT_FOUND || s == ERROR_PATH_NOT_FOUND ? S_OK : HRESULT_FROM_WIN32(static_cast<DWORD>(s));
}
}  // namespace

std::optional<std::wstring> readString(HKEY root, const std::wstring& key, const wchar_t* value) {
    DWORD bytes = 0;
    if (RegGetValueW(root, key.c_str(), value, RRF_RT_REG_SZ, nullptr, nullptr, &bytes) != ERROR_SUCCESS) return {};
    std::wstring s(bytes / sizeof(wchar_t) + 1, L'\0');
    bytes = static_cast<DWORD>(s.size() * sizeof(wchar_t));
    if (RegGetValueW(root, key.c_str(), value, RRF_RT_REG_SZ, nullptr, s.data(), &bytes) != ERROR_SUCCESS) return {};
    s.resize(wcslen(s.c_str()));
    return s;
}

std::optional<DWORD> readDword(HKEY root, const std::wstring& key, const wchar_t* value) {
    DWORD v = 0, bytes = sizeof v;
    if (RegGetValueW(root, key.c_str(), value, RRF_RT_REG_DWORD, nullptr, &v, &bytes) != ERROR_SUCCESS) return {};
    return v;
}

HRESULT writeString(HKEY root, const std::wstring& key, const wchar_t* value, const std::wstring& data) {
    return HRESULT_FROM_WIN32(static_cast<DWORD>(
        RegSetKeyValueW(root, key.c_str(), value, REG_SZ, data.c_str(),
                        static_cast<DWORD>((data.size() + 1) * sizeof(wchar_t)))));
}

HRESULT writeDword(HKEY root, const std::wstring& key, const wchar_t* value, DWORD data) {
    return HRESULT_FROM_WIN32(
        static_cast<DWORD>(RegSetKeyValueW(root, key.c_str(), value, REG_DWORD, &data, sizeof data)));
}

HRESULT deleteValue(HKEY root, const std::wstring& key, const wchar_t* value) {
    return ignoreMissing(RegDeleteKeyValueW(root, key.c_str(), value));
}

HRESULT deleteTree(HKEY root, const std::wstring& key) { return ignoreMissing(RegDeleteTreeW(root, key.c_str())); }

void deleteIfEmpty(HKEY root, const std::wstring& key) {
    HKEY h;
    if (RegOpenKeyExW(root, key.c_str(), 0, KEY_READ, &h) != ERROR_SUCCESS) return;
    DWORD subKeys = 1, values = 1;
    const LSTATUS s = RegQueryInfoKeyW(h, nullptr, nullptr, nullptr, &subKeys, nullptr, nullptr, &values, nullptr,
                                       nullptr, nullptr, nullptr);
    RegCloseKey(h);
    if (s == ERROR_SUCCESS && subKeys == 0 && values == 0) RegDeleteKeyW(root, key.c_str());
}

}  // namespace e3dt::reg
