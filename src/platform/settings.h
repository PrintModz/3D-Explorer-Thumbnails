// Benutzereinstellungen unter HKCU\Software\3DExplorerThumbnails.
#pragma once
#include "../core/renderer.h"
#include "win.h"

namespace e3dt {

struct Settings {
    bool stlEnabled = true;
    bool threeMfEnabled = true;
    bool useFileColors = true;
    bool transparentBackground = false;
    Color background = RenderOptions{}.background;
    Color modelColor = RenderOptions{}.modelColor;
    Quality quality = Quality::Standard;

    static Settings load();  // fehlende oder ungültige Werte ergeben Standardwerte
    HRESULT save() const;
    RenderOptions renderOptions(int size) const;
};

}  // namespace e3dt
