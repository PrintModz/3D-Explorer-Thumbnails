// COM-Einstiegspunkte der Shell-Erweiterung.
#include <new>
#include <string>

#include "../platform/identity.h"
#include "../platform/registration.h"
#include "module.h"

namespace e3dt {
std::atomic<long> g_moduleRefs{0};
HINSTANCE g_module = nullptr;

namespace {
class ClassFactory final : public IClassFactory {
public:
    using Creator = HRESULT (*)(REFIID, void**);
    explicit ClassFactory(Creator c) : create_(c) {}

    IFACEMETHODIMP QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid != IID_IUnknown && iid != IID_IClassFactory) return E_NOINTERFACE;
        *out = static_cast<IClassFactory*>(this);
        AddRef();
        return S_OK;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return static_cast<ULONG>(++refs_); }
    IFACEMETHODIMP_(ULONG) Release() override {
        const long r = --refs_;
        if (r == 0) delete this;
        return static_cast<ULONG>(r);
    }
    IFACEMETHODIMP CreateInstance(IUnknown* outer, REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        return outer ? CLASS_E_NOAGGREGATION : create_(iid, out);
    }
    IFACEMETHODIMP LockServer(BOOL lock) override {
        lock ? ++g_moduleRefs : --g_moduleRefs;
        return S_OK;
    }

private:
    ~ClassFactory() = default;
    std::atomic<long> refs_{1};
    Creator create_;
    ModuleRef module_;
};
}  // namespace
}  // namespace e3dt

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        e3dt::g_module = module;
        DisableThreadLibraryCalls(module);
    }
    return TRUE;
}

STDAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void** out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    e3dt::ClassFactory::Creator create = clsid == e3dt::CLSID_ThumbnailProvider ? e3dt::createThumbnailProvider
                                         : clsid == e3dt::CLSID_PreviewHandler  ? e3dt::createPreviewHandler
                                                                                : nullptr;
    if (!create) return CLASS_E_CLASSNOTAVAILABLE;
    auto* f = new (std::nothrow) e3dt::ClassFactory(create);
    if (!f) return E_OUTOFMEMORY;
    const HRESULT hr = f->QueryInterface(iid, out);
    f->Release();
    return hr;
}

STDAPI DllCanUnloadNow() { return e3dt::g_moduleRefs == 0 ? S_OK : S_FALSE; }

// Für die manuelle Registrierung mit regsvr32 (gilt nur für den aktuellen Benutzer).
STDAPI DllRegisterServer() {
    try {
        wchar_t path[32768];
        const DWORD n = GetModuleFileNameW(e3dt::g_module, path, ARRAYSIZE(path));
        if (n == 0 || n == ARRAYSIZE(path)) return HRESULT_FROM_WIN32(GetLastError());
        return e3dt::registerExtension(path, e3dt::Settings::load());
    } catch (...) {
        return E_FAIL;
    }
}

STDAPI DllUnregisterServer() {
    try {
        return e3dt::unregisterExtension();
    } catch (...) {
        return E_FAIL;
    }
}
