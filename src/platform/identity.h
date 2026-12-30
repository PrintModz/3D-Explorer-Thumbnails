// Zentrale Bezeichner: Klassen-IDs und Registrierungspfade.
#pragma once
#include <guiddef.h>

#include "version.h"

namespace e3dt {

// {1A34E8BF-41BB-4782-B3A9-868EFEC33891}
inline constexpr GUID CLSID_ThumbnailProvider = {0x1A34E8BF, 0x41BB, 0x4782, {0xB3, 0xA9, 0x86, 0x8E, 0xFE, 0xC3, 0x38, 0x91}};
// {B9158404-D557-4693-B33E-51A5A4D2C95B}
inline constexpr GUID CLSID_PreviewHandler = {0xB9158404, 0xD557, 0x4693, {0xB3, 0x3E, 0x51, 0xA5, 0xA4, 0xD2, 0xC9, 0x5B}};

inline constexpr wchar_t kProductName[] = L"3D Explorer Thumbnails";
inline constexpr wchar_t kShellDllName[] = L"ExplorerThumbnails3D.dll";
inline constexpr wchar_t kSettingsKey[] = L"Software\\3DExplorerThumbnails";

}  // namespace e3dt
