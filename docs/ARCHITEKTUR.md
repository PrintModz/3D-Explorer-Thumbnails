# Architektur

```
Explorer ──► dllhost.exe  ──► ExplorerThumbnails3D.dll ── ThumbnailProvider ─┐
         └─► prevhost.exe ──► ExplorerThumbnails3D.dll ── PreviewHandler ────┤
Einstellungsprogramm (3DExplorerThumbnails.exe) ─────────────────────────────┤
                                                                             ▼
        src/platform  IStream-Adapter, WIC, Registrierung, Einstellungen, Cache
                                                                             ▼
        src/core      Format-Erkennung ► Parser ► Scene ► Renderer ► Bild (BGRA)
```

| Ordner | Inhalt |
|---|---|
| `src/core` | Plattformunabhängig: STL, 3MF, ZIP, Deflate, XML, Renderer |
| `src/platform` | Windows-Anbindung |
| `src/shellext` | COM-DLL |
| `src/settings` | Einstellungsprogramm |
| `tools/thumbtool` | Diagnose auf der Kommandozeile |
| `tests` | Testprogramm und Testdateien |

## Entscheidungen

**Software-Renderer statt Direct3D.** Er funktioniert in isolierten Prozessen, ohne Treiber und in virtuellen Maschinen, liefert überall
dasselbe Bild und startet ohne Geräteinitialisierung.

**Keine Fremdbibliotheken.** ZIP, Deflate und XML werden nur lesend und in kleinem Umfang benötigt. Eigene, streamende Leser halten den
Speicherbedarf konstant; ein großes XML wird nie vollständig geladen. Verwendet werden ausschließlich Windows-Bestandteile (u. a. WIC, GDI+)
und die statisch gelinkte C++-Laufzeit.

**`IInitializeWithStream`.** Nur damit lagert Windows den Handler automatisch in einen eigenen Prozess aus.

**Registrierung je Benutzer.** Kein Administratorrecht, keine Auswirkung auf andere Konten. Nachteil: Mit erhöhten Rechten gestartete
Programme ignorieren solche Einträge.

**Ersatzbild oder Fehlercode.** Inhaltliche Fehler ergeben ein Ersatzbild, das Windows zwischenspeichert. Lesefehler und Speichermangel
werden als Fehler gemeldet, damit Windows es später erneut versucht.

**Große STL-Dateien.** Ab 4 Millionen Dreiecken wird die Datei in einem zweiten Durchlauf per Vertex-Clustering (1024³-Raster, bei Bedarf
gröber) vereinfacht.

**Cache.** Das Programm führt keinen eigenen Cache, sondern nutzt den von Windows. Zurückgesetzt wird er über den Bereinigungs-Handler, den
auch die Datenträgerbereinigung verwendet; der Explorer muss dafür nicht beendet werden.

## Renderer
1. Bis zu zehn Blickwinkel werden an einem 56-Pixel-Tiefenbild nach Bildausnutzung, Flächenvielfalt und Kanten bewertet.
2. Exakte Einpassung in den Sichtkegel (28° Bildwinkel), dann Rasterung mit Überabtastung in Tiefe, Normale und Farbe.
3. Schattenkarte, Umgebungsverdeckung, Konturen, Mittelung im linearen Farbraum.

## Neues Format ergänzen
1. `IModelFormat` in `src/core/<format>_loader.cpp` implementieren (`probe` erkennt am Inhalt, `load` liefert eine `Scene`).
2. In `modelFormats()` (`model_loader.cpp`) eintragen, vor STL.
3. Endung in `kFormats` (`src/platform/registration.cpp`), Schalter in `Settings` und Einstellungsprogramm ergänzen.
4. Tests hinzufügen.
