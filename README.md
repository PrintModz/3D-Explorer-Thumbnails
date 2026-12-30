# 3D Explorer Thumbnails

**Echte 3D-Vorschaubilder für STL- und 3MF-Dateien direkt im Windows-Explorer.**
Kostenlos, werbefrei, quelloffen, ohne Registrierung und ohne Internetverbindung.

![Beispiele: Vase, Knoten, Zahnrad, farbige 3MF-Modelle und das Ersatzbild für defekte Dateien](docs/images/beispiele.png)

*Vom Explorer-Thumbnail-Dienst erzeugte Bilder. Würfelumriss: Ersatzbild für eine beschädigte Datei.*

## Funktionen

- Vorschaubilder in den Ansichten „Mittelgroße“, „Große“ und „Extra große Symbole“
- Drehbare 3D-Ansicht im Vorschaufenster (<kbd>Alt</kbd>+<kbd>P</kbd>): mit der linken Maustaste ziehen, Doppelklick setzt zurück
- Automatische Ausrichtung, Zentrierung und Skalierung, weiche Schatten, dezente Konturen
- Farben aus 3MF-Dateien: Basismaterialien, Farbgruppen und Filamentfarben aus Bambu Studio, OrcaSlicer und PrusaSlicer
- Neutrales Ersatzbild bei beschädigten oder leeren Dateien
- Läuft isoliert in einem eigenen Windows-Prozess: Ein Fehler kann den Explorer nicht mitreißen
- Deutsches Einstellungsprogramm für Farben, Qualität, Formate, Registrierung und Cache
- Keine Hintergrunddienste, keine Fremdbibliotheken, keine Telemetrie, keine Administratorrechte

![Einstellungsprogramm](docs/images/einstellungen.png)

## Unterstützte Dateiformate

| Format | Umfang |
|---|---|
| STL binär | vollständig; sehr große Dateien werden speicherschonend vereinfacht |
| STL ASCII | vollständig, auch mehrere Körper je Datei |
| 3MF | Objekte, Komponenten, Transformationen, Production-Erweiterung (mehrteilige Dateien), Farben |
| `.gcode.3mf` | enthält meist keine Geometrie; dann wird das eingebettete Vorschaubild gezeigt |

OBJ, PLY, AMF und STEP sind noch nicht enthalten. Die Architektur ist [darauf vorbereitet](docs/ARCHITEKTUR.md#neues-format-ergänzen).

## Installation

1. `3D-Explorer-Thumbnails-<Version>-Setup-x64.exe` von der [Release-Seite](https://github.com/PrintModz/3D-Explorer-Thumbnails/releases/latest) herunterladen und starten.
2. Fertig. Ordner mit STL- oder 3MF-Dateien öffnen und eine Symbolansicht wählen.

Ausführlich, auch zur portablen Variante: [Installationsanleitung](docs/INSTALLATION.md) · [Deinstallation](docs/DEINSTALLATION.md)

## Systemanforderungen

- Windows 10 (ab Version 1703) oder Windows 11, 64 Bit (x64)
- Etwa 6 MB Speicherplatz, keine besondere Grafikkarte

## Bekannte Einschränkungen

- Die Installation gilt für das jeweilige Benutzerkonto, nicht für alle Konten eines PCs.
- Windows auf ARM64 wird nicht unterstützt.
- In der Detail- und Listenansicht zeigt Windows grundsätzlich keine Vorschaubilder.
- Windows blendet je nach Einstellung das Symbol des Standardprogramms in der Bildecke ein.
- Hat das Standardprogramm einen eigenen Thumbnail-Handler eingetragen, hat dieser Vorrang. Das Einstellungsprogramm zeigt das an.
- Mehrfarbig bemalte Dreiecke erhalten ihre flächenmäßig größte Farbe. Bei grob vernetzten Modellen fehlen feine Farbdetails.
- 3MF-Texturen, Beam-Lattice- und Volumendaten werden nicht dargestellt.
- 3MF-Dateien mit mehr als 12 Millionen Dreiecken zeigen das eingebettete Vorschaubild oder das Ersatzbild.
- Neuere Windows-Versionen sperren das Vorschaufenster für Dateien aus dem Internet. Abhilfe: Eigenschaften der Datei → „Zulassen“.
- Die Programme sind nicht digital signiert; Windows SmartScreen kann beim ersten Start warnen.

## FAQ

**Es erscheinen nur Symbole statt Vorschaubilder.**
Im Explorer unter *Optionen → Ansicht* den Haken bei „Immer Symbole statt Miniaturansichten anzeigen“ entfernen. Das Einstellungsprogramm weist auf diese Option hin.

**Ich habe Farben geändert, sehe aber die alten Bilder.**
Windows speichert Vorschaubilder zwischen. Im Einstellungsprogramm auf „Cache zurücksetzen“ klicken und das Explorer-Fenster mit <kbd>F5</kbd> aktualisieren. Bereits geöffnete Fenster behalten manchmal einzelne alte Bilder im Speicher.

**Transparenter Hintergrund erscheint schwarz**
Windows verwirft beim Aktualisieren gespeicherter Vorschaubilder mitunter die Transparenz, auch bei gewöhnlichen PNG-Dateien. Ohne die Option „Transparenter Hintergrund“ tritt das nicht auf.

**Ändert das Programm, womit STL- und 3MF-Dateien geöffnet werden?**
Nein. Dateizuordnungen bleiben unberührt.

**Wird beim Betrachten etwas ins Internet übertragen?**
Nein. Das Programm enthält keinerlei Netzwerkcode.

**Was passiert mit der 3MF-Vorschau von Windows?**
Sie wird für dein Konto überlagert. Nach der Deinstallation gilt wieder der vorherige Zustand.

## Entwicklung

[Build-Anleitung](docs/BUILD.md) · [Architektur](docs/ARCHITEKTUR.md) · [Teststand](docs/TESTS.md) · [Mitwirken](CONTRIBUTING.md) · [Sicherheit](SECURITY.md) · [Änderungen](CHANGELOG.md)

## Lizenz

[MIT](LICENSE). Alle Beispielmodelle, Bilder und Symbole wurden mit diesem Projekt selbst erzeugt.
Genannte Produktnamen gehören ihren jeweiligen Inhabern; das Projekt steht in keiner Verbindung zu ihnen.
