// Dünne Hülle um die Registrierungs-API.
#pragma once
#include <optional>
#include <string>

#include "win.h"

namespace e3dt::reg {

std::optional<std::wstring> readString(HKEY root, const std::wstring& key, const wchar_t* value);
std::optional<DWORD> readDword(HKEY root, const std::wstring& key, const wchar_t* value);
HRESULT writeString(HKEY root, const std::wstring& key, const wchar_t* value, const std::wstring& data);
HRESULT writeDword(HKEY root, const std::wstring& key, const wchar_t* value, DWORD data);
HRESULT deleteValue(HKEY root, const std::wstring& key, const wchar_t* value);
HRESULT deleteTree(HKEY root, const std::wstring& key);
// Entfernt den Schlüssel nur, wenn er weder Werte noch Unterschlüssel enthält.
void deleteIfEmpty(HKEY root, const std::wstring& key);

}  // namespace e3dt::reg
