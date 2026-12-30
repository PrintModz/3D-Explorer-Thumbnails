; Inno-Setup-Skript (6.3 oder neuer). Aufruf über scripts\package.ps1.
; Installation nur für das aktuelle Benutzerkonto, daher ohne Administratorrechte.
#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef BinDir
  #define BinDir "..\out\Release"
#endif
#ifndef OutputDir
  #define OutputDir "..\out\dist"
#endif
#define AppName "3D Explorer Thumbnails"
#define AppExe "3DExplorerThumbnails.exe"
#define ShellDll "ExplorerThumbnails3D.dll"

[Setup]
AppId={{7C0E6E0B-54B0-4B0F-9C1D-0E3B5A8E9D21}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=3D-Explorer-Thumbnails (Open Source)
VersionInfoVersion={#AppVersion}
DefaultDirName={autopf}\{#AppName}
DisableProgramGroupPage=yes
DisableDirPage=auto
PrivilegesRequired=lowest
ArchitecturesAllowed=x64os
ArchitecturesInstallIn64BitMode=x64os
MinVersion=10.0.15063
OutputDir={#OutputDir}
OutputBaseFilename=3D-Explorer-Thumbnails-{#AppVersion}-Setup-x64
SetupIconFile=..\src\settings\app.ico
UninstallDisplayIcon={app}\{#AppExe}
UninstallDisplayName={#AppName}
LicenseFile=..\LICENSE
WizardStyle=modern
Compression=lzma2
SolidCompression=yes
AppMutex=3DExplorerThumbnails.Settings
CloseApplications=no
RestartApplications=no
ChangesAssociations=yes

[Languages]
Name: "de"; MessagesFile: "compiler:Languages\German.isl"
Name: "en"; MessagesFile: "compiler:Default.isl"

[CustomMessages]
de.TaskCache=Thumbnail-Cache zurücksetzen (Vorschaubilder aller Dateitypen werden neu erzeugt)
en.TaskCache=Reset the thumbnail cache (thumbnails of all file types will be regenerated)
de.OpenSettings=Einstellungen öffnen
en.OpenSettings=Open settings
de.RegisterFailed=Die Shell-Erweiterung konnte nicht registriert werden. Bitte im Einstellungsprogramm auf „Registrieren“ klicken.
en.RegisterFailed=The shell extension could not be registered. Please click "Register" in the settings program.

[Tasks]
Name: "clearcache"; Description: "{cm:TaskCache}"; Flags: unchecked

[Files]
Source: "{#BinDir}\{#ShellDll}"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#BinDir}\{#AppExe}"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}"; DestName: "LICENSE.txt"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppExe}"

[Run]
Filename: "{app}\{#AppExe}"; Parameters: "/clearcache /quiet"; Tasks: clearcache; Flags: runhidden
Filename: "{app}\{#AppExe}"; Description: "{cm:OpenSettings}"; Flags: postinstall nowait skipifsilent unchecked

[UninstallDelete]
Type: dirifempty; Name: "{app}"

[Code]
// Die DLL kann noch kurz von dllhost.exe oder prevhost.exe geladen sein. Windows erlaubt das
// Umbenennen geladener Dateien; so gelingen Update und Deinstallation ohne Neustart.
// Zurückbleibende Kopien landen im Temp-Ordner und werden beim nächsten Setup-Lauf entfernt.
procedure ReleaseDll(const WaitSeconds: Integer);
var
  Dll, Parked: String;
  I: Integer;
begin
  Dll := ExpandConstant('{app}\{#ShellDll}');
  Parked := ExpandConstant('{%TEMP}\{#ShellDll}.');
  DelTree(Parked + '*.old', False, True, False);
  for I := 1 to WaitSeconds * 5 do begin
    if not FileExists(Dll) or DeleteFile(Dll) then
      Exit;
    Sleep(200);
  end;
  for I := 1 to 100 do
    if RenameFile(Dll, Parked + IntToStr(I) + '.old') then
      Exit;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  ReleaseDll(2);
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  Code: Integer;
begin
  if CurStep = ssPostInstall then
    if not Exec(ExpandConstant('{app}\{#AppExe}'), '/register /quiet', '', SW_HIDE, ewWaitUntilTerminated, Code) or (Code <> 0) then
      SuppressibleMsgBox(CustomMessage('RegisterFailed'), mbError, MB_OK, IDOK);
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Code: Integer;
begin
  if CurUninstallStep = usUninstall then begin
    Exec(ExpandConstant('{app}\{#AppExe}'), '/uninstall /quiet', '', SW_HIDE, ewWaitUntilTerminated, Code);
    ReleaseDll(8);
  end;
end;
