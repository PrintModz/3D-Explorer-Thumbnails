# Mitwirken

Fehlerberichte, Ideen und Pull Requests sind willkommen.

## Fehler melden
Bitte Windows-Version, Programmversion und das Ergebnis von `3DExplorerThumbnails.exe /status` angeben.
Hilfreich ist eine Beispieldatei, sofern du sie weitergeben darfst.

## Code beitragen
1. Repository forken und einen Branch anlegen.
2. Bauen und testen: `.\scripts\build.ps1` und `.\scripts\test.ps1` (siehe [docs/BUILD.md](docs/BUILD.md)).
3. Zu neuem Verhalten gehört ein Test, bei Parserfehlern möglichst mit minimalen, im Test erzeugten Daten.
4. Pull Request mit kurzer Begründung öffnen.

## Leitlinien
- C++20, vier Leerzeichen, Warnstufe 4 ohne Warnungen.
- `src/core` bleibt frei von Windows-Abhängigkeiten.
- Alle Eingabedaten gelten als nicht vertrauenswürdig: Größen prüfen, Grenzen setzen, `ModelError` werfen.
- Neue Fremdbibliotheken nur nach Absprache und mit MIT-verträglicher Lizenz.
- Keine fremden Logos, Modelle oder Grafiken einreichen.

## Übersetzungen
`src/settings/lang/strings_de.rc` kopieren (z. B. `strings_en.rc`), `LANGUAGE` anpassen, Texte übersetzen und die Datei in
`settings.rc` einbinden. Windows wählt die Sprache automatisch.
