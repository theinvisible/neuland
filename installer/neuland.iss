; Setup-EXE fuer Neuland (Inno Setup 6).
;
; Gebaut wird ueber CMake: `cmake --build --preset windows-msvc-setup` bzw. `tools\build-win.cmd setup`.
; Das Target `setup` (cmake/Dist.cmake) fuellt zuerst den Stage-Ordner (dist-stage, derselbe wie fuers ZIP)
; und reicht Version und Pfade per /D herein. Die Defaults unten gelten nur beim Oeffnen in der Inno-IDE.
;
; Kein Admin noetig: das Spiel schreibt nichts in den Installationsordner, sondern alles nach
; %APPDATA%\neuland\ (SDL_GetPrefPath, src/platform/paths.cpp).

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef StageDir
  #define StageDir "..\build\windows-msvc-release\dist\neuland-" + AppVersion + "-win64"
#endif
#ifndef OutputDir
  #define OutputDir "..\build\windows-msvc-release\dist"
#endif
#ifndef OutputBase
  #define OutputBase "neuland-" + AppVersion + "-win64-setup"
#endif

#define AppName "Neuland"
#define AppExe  "neuland.exe"

[Setup]
; AppId nie aendern: daran erkennt Windows eine vorhandene Installation (Update statt Zweitinstallation).
AppId={{094A80AE-1B81-46B0-B619-FC2D8392C7E9}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
; Ohne Admin pro Benutzer installieren; im Dialog laesst sich "fuer alle Benutzer" waehlen.
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
; {userappdata} in [UninstallDelete] ist Absicht (Grafik-Cache des Benutzers).
UsedUserAreasWarning=no
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
OutputDir={#OutputDir}
OutputBaseFilename={#OutputBase}
; Icon of the setup EXE itself; shortcuts and the uninstall entry take theirs from neuland.exe.
SetupIconFile=..\packaging\windows\neuland.ico
UninstallDisplayIcon={app}\{#AppExe}
UninstallDisplayName={#AppName} {#AppVersion}
; Laeuft das Spiel noch, wird es vor dem Ueberschreiben geschlossen (Restart Manager). Nicht selbst neu
; starten: das uebernimmt die Checkbox auf der Abschlussseite, sonst liefe es womoeglich doppelt.
CloseApplications=yes
RestartApplications=no

[Languages]
Name: "de"; MessagesFile: "compiler:Languages\German.isl"
Name: "en"; MessagesFile: "compiler:Default.isl"

[CustomMessages]
de.ShowReadme=LIESMICH anzeigen
en.ShowReadme=Show README (German)
de.ReadmeIcon=LIESMICH
en.ReadmeIcon=README (German)

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\{#AppName}";                       Filename: "{app}\{#AppExe}"; WorkingDir: "{app}"
Name: "{group}\{cm:ReadmeIcon}";                  Filename: "{app}\LIESMICH.txt"
Name: "{group}\{cm:UninstallProgram,{#AppName}}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppName}";                 Filename: "{app}\{#AppExe}"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
; Abschlussseite: "Neuland starten" ist angehakt - "Fertig stellen" startet das Spiel gleich.
; runasoriginaluser: auch nach einer Installation "fuer alle Benutzer" (erhoeht) laeuft das Spiel als der
; angemeldete Benutzer, sonst landeten Spielstaende und Cache im %APPDATA% des Admin-Kontos.
Filename: "{app}\{#AppExe}"; WorkingDir: "{app}"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: postinstall nowait skipifsilent runasoriginaluser
Filename: "{app}\LIESMICH.txt"; Description: "{cm:ShowReadme}"; Flags: postinstall shellexec unchecked skipifsilent runasoriginaluser

[UninstallDelete]
; The graphics cache of versions up to 0.1.0; newer ones do not write it (devlog 070). Savegames and settings.json stay.
Type: filesandordirs; Name: "{userappdata}\neuland\atlas"
