// Registrierung der Shell-Erweiterung für den aktuellen Benutzer (HKCU, keine Adminrechte).
// Vorgefundene fremde Handler werden gesichert und beim Deregistrieren wiederhergestellt.
#pragma once
#include <string>
#include <vector>

#include "settings.h"

namespace e3dt {

struct FormatStatus {
    std::wstring extension;
    bool enabled = false;    // von uns eingetragen
    bool effective = false;  // Windows verwendet tatsächlich unseren Handler
    std::wstring activeHandler;  // CLSID des wirksamen Handlers, leer = keiner
};

struct IntegrationStatus {
    bool registered = false;     // Klassen eingetragen
    bool dllPresent = false;     // eingetragene DLL existiert
    bool iconsOnly = false;      // Ordneroption "Immer Symbole statt Miniaturansichten anzeigen"
    std::wstring dllPath;
    std::vector<FormatStatus> formats;
};

HRESULT registerExtension(const std::wstring& dllPath, const Settings& settings);
HRESULT unregisterExtension();
// Aktiviert/deaktiviert die Formate gemäß Einstellungen; nur wirksam, wenn registriert.
HRESULT applyFormats(const Settings& settings);
IntegrationStatus queryStatus();
// Entfernt zusätzlich alle gespeicherten Einstellungen (Deinstallation).
HRESULT removeSettings();

// Leert den Windows-Miniaturansichten-Cache über den dafür vorgesehenen Bereinigungs-Handler.
HRESULT clearThumbnailCache();

}  // namespace e3dt
