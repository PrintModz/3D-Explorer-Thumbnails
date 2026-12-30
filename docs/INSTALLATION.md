# Installation

## Mit dem Installer (empfohlen)
1. `3D-Explorer-Thumbnails-<Version>-Setup-x64.exe` starten. Administratorrechte sind nicht nötig.
2. Meldet sich SmartScreen, Prüfsumme mit `SHA256SUMS.txt` vergleichen, dann *Weitere Informationen → Trotzdem ausführen*.
3. Optional „Thumbnail-Cache zurücksetzen“ ankreuzen, falls bisher andere 3MF-Vorschaubilder angezeigt wurden.

Programmordner: `%LOCALAPPDATA%\Programs\3D Explorer Thumbnails`. Ein Update wird einfach darüber installiert; Einstellungen bleiben erhalten.

Unbeaufsichtigt: `Setup-x64.exe /VERYSILENT /NORESTART`

## Portable Variante
1. ZIP an einen dauerhaften Ort entpacken. Der Ordner darf danach nicht verschoben werden.
2. `3DExplorerThumbnails.exe` starten und auf „Registrieren“ klicken.

Alternativ `regsvr32 ExplorerThumbnails3D.dll` in einer normalen (nicht erhöhten) Eingabeaufforderung.

## Prüfen
Im Einstellungsprogramm muss unter „Integration in den Explorer“ *Aktiv und einsatzbereit* stehen.

## Was wird geändert?
Nur Einträge des eigenen Benutzerkontos (`HKEY_CURRENT_USER`):

| Schlüssel | Zweck |
|---|---|
| `Software\Classes\CLSID\{1A34E8BF-…}` und `{B9158404-…}` | COM-Klassen der Erweiterung |
| `Software\Classes\.stl\ShellEx` und `.3mf\ShellEx` | Zuständigkeit für Vorschaubild und Vorschaufenster |
| `Software\Microsoft\Windows\CurrentVersion\PreviewHandlers` | Liste der Vorschau-Handler |
| `Software\3DExplorerThumbnails` | Einstellungen, Sicherung vorheriger Handler |
