# Build-Anleitung

## Voraussetzungen
- Visual Studio 2022 oder neuer (oder die kostenlosen Build Tools) mit der Workload **Desktopentwicklung mit C++** und einem Windows-10/11-SDK
- Für den Installer: [Inno Setup 6.3+](https://jrsoftware.org/isinfo.php)

```powershell
winget install Microsoft.VisualStudio.2022.BuildTools --override "--passive --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"
winget install JRSoftware.InnoSetup
```

## Bauen
`3D-Explorer-Thumbnails.sln` in Visual Studio öffnen oder in der PowerShell:

```powershell
.\scripts\build.ps1                      # Release nach out\Release
.\scripts\build.ps1 -Configuration Debug
.\scripts\test.ps1                       # automatisierte Tests
.\scripts\package.ps1                    # Installer, ZIP und Prüfsummen nach out\dist
```

Blockiert Windows die Skripte: `powershell -ExecutionPolicy Bypass -File .\scripts\build.ps1`.

**Pfadlänge:** Das Projekt in einen kurzen Pfad legen (z. B. `C:\src`). Die MSBuild-Werkzeuge scheitern bei Pfaden über 260 Zeichen.

## Integration in den Explorer testen
```powershell
.\out\Release\3DExplorerThumbnails.exe /register
.\scripts\test-explorer.ps1 -Path C:\Modelle
.\out\Release\3DExplorerThumbnails.exe /unregister
```
`test-explorer.ps1` fordert Bilder über die Windows-Shell an, also über denselben Weg wie der Explorer. Meldet der Linker, die DLL sei
in Verwendung, einige Sekunden warten: `dllhost.exe` gibt sie von selbst frei.

## Neue Version veröffentlichen
1. Versionsnummer in `src/platform/version.h` und `CHANGELOG.md` anpassen.
2. Tag `vX.Y.Z` setzen und pushen. GitHub Actions legt einen Release-Entwurf mit allen Dateien an.
