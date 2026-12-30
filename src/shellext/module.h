#pragma once
#include <unknwn.h>

#include <atomic>

#include "../platform/win.h"

namespace e3dt {
extern std::atomic<long> g_moduleRefs;
extern HINSTANCE g_module;

HRESULT createThumbnailProvider(REFIID iid, void** out);
HRESULT createPreviewHandler(REFIID iid, void** out);

// Hält die DLL geladen, solange COM-Objekte existieren.
struct ModuleRef {
    ModuleRef() { ++g_moduleRefs; }
    ~ModuleRef() { --g_moduleRefs; }
    ModuleRef(const ModuleRef&) = delete;
    ModuleRef& operator=(const ModuleRef&) = delete;
};
}  // namespace e3dt
