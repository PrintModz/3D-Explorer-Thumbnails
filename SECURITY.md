# Sicherheit

## Schwachstellen melden
Bitte nicht als öffentliches Issue, sondern vertraulich über **Security → Report a vulnerability** im GitHub-Repository.
Unterstützt wird jeweils die neueste Version.

## Schutzmaßnahmen
Vorschaubilder entstehen, sobald ein Ordner geöffnet wird, also ohne bewusstes Öffnen der Datei. Daher gilt jede Datei als feindlich:

- Ausführung in den von Windows isolierten Prozessen `dllhost.exe` und `prevhost.exe`, nie im Explorer
- Zugriff nur auf den übergebenen Datenstrom, nicht auf Pfade oder Netzwerk
- Grenzen für Dreiecke, Instanzen, Verschachtelung, Archivgröße und Rechenzeit (20 s)
- XML-Leser ohne DTD und externe Entitäten; ZIP-Einträge mit Größen- und CRC-Prüfung
- Control Flow Guard, Prüfungen des SDL-Compilermodus
- Fuzz-Tests mit zufällig beschädigten Dateien

Die Veröffentlichungen sind nicht signiert. Bitte die Prüfsummen in `SHA256SUMS.txt` vergleichen.
