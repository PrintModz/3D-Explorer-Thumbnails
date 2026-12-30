# Teststand

Stand: Version 1.0.0, 30.12.2026, Windows 11 Home (Build 26300, x64), MSVC v143 (Visual Studio Build Tools 2022).

## Durchgeführt

| Prüfung | Ergebnis |
|---|---|
| Vollständiger Build der Projektmappe, Debug und Release, Warnstufe 4 als Fehler | erfolgreich |
| `scripts/test.ps1`, Debug und Release: 44 Tests, darin 21.000 zufällig beschädigte Dateien | alle bestanden |
| 65 reale Dateien (18 STL, 47 3MF, u. a. aus Bambu Studio) mit der Engine | alle dargestellt, 47–476 ms (vor den letzten Optimierungen) |
| Thumbnails über die Windows-Shell vor und nach der Installation | vorher keine, nachher alle |
| Sichtprüfung im Explorer, „Große Symbole“, inklusive defekter Dateien | korrekt |
| Ausführung in `dllhost.exe` statt im Explorer | bestätigt |
| Vorschau-Handler im Prozess `prevhost.exe` | zeichnet korrekt |
| Installer: Installation, Update bei geladener DLL, Deinstallation, Neuinstallation | erfolgreich |
| Registrierung nach Deinstallation im Vergleich zu vorher (`.stl`, `.3mf`) | identisch |
| Portable Variante, Sicherung und Wiederherstellung eines fremden Handlers | erfolgreich |
| STL mit 10 Mio. Dreiecken (500 MB) | 2,9 s, 284 MB Speicherspitze |
| Thumbnail-Cache zurücksetzen (`/clearcache`) | von 317 MB auf 5 MB in 1,1 s, Explorer lief weiter, Bilder neu erzeugt |
| Einstellungsprogramm im Klicktest: Formate, Farbauswahl, Qualität, Transparenz, Standardwerte, Übernehmen, Registrieren, Deregistrieren, Cache, Tastatur | funktioniert; gespeicherte Farbe und Formate in der Registry geprüft, Qualität und Transparenz nur im Fenster |
| Vorschaufenster im Explorer: STL, 3MF, defekte und leere Datei, schneller Wechsel, Größenänderung | zeichnet korrekt |
| GitHub-Actions-Workflow: Build und Tests (Debug, Release), Installer und portables Paket | erfolgreich |

## Nicht durchgeführt

- Neustart von Windows. Die Registrierung ist dauerhaft in `HKEY_CURRENT_USER` gespeichert; praktisch geprüft wurde das noch nicht.
- Windows 10 und ältere Hardware.
- Drehen mit der Maus im Vorschaufenster des Explorers.
- Echte Dateien aus PrusaSlicer mit Mehrfarbdruck (nur nachgebildete Testdaten).

## Bekannte Eigenheiten von Windows

- Bereits geöffnete Explorer-Fenster können nach dem Zurücksetzen des Caches einzelne alte Bilder im Speicher behalten. Im Cache selbst lagen im Test nur neue Bilder.
- Der Windows-Cache verliert beim Aktualisieren mitunter den Alphakanal, auch bei PNG-Dateien. Die Vorschaubilder sind deshalb deckend, solange „Transparenter Hintergrund“ ausgeschaltet ist.
