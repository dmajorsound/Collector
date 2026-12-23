; Collector setup for Windows (Inno Setup 6). Installs Collector for the current user (no administrator rights needed):
; %LOCALAPPDATA%\Programs\dmajorsound\Collector, with a Start menu entry. The version comes from the build:
;   ISCC /DAppVer=1.0 /DFileVer=1.0 installer\win\collector.iss
; Collector's own update runs this setup with /SILENT: it closes Collector, replaces it and starts it again.
#ifndef AppVer
  #define AppVer "1.0"
#endif
#ifndef FileVer
  #define FileVer "1.0"
#endif

[Setup]
AppId={{E99B583C-2E13-4107-ADBE-A13511AD8655}
AppName=Collector
AppVersion={#AppVer}
AppVerName=Collector {#AppVer}
AppPublisher=dmajorsound
AppPublisherURL=https://dmajorsound.com
DefaultDirName={autopf}\dmajorsound\Collector
; (same AppId as Q 1.0: Collector replaces Q - in its own folder, Q's files and shortcuts are removed below)
; (2026-11-30, rename Q -> Collector, commit a55d566: people who had Q get Collector instead of a second app)
UsePreviousAppDir=no
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
OutputBaseFilename=Collector_{#FileVer}_win64
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
SetupIconFile=Collector.ico
UninstallDisplayIcon={app}\Collector.exe
UninstallDisplayName=Collector (dmajorsound)
CloseApplications=force
WizardStyle=modern
WizardImageFile=wizard-100.bmp,wizard-200.bmp
WizardSmallImageFile=small-100.bmp,small-200.bmp
WizardImageStretch=no
DisableWelcomePage=no

[Files]
Source: "welcome-icon-100.bmp"; DestDir: "{tmp}"; Flags: dontcopy
Source: "welcome-icon-200.bmp"; DestDir: "{tmp}"; Flags: dontcopy
Source: "welcome-brand-100.bmp"; DestDir: "{tmp}"; Flags: dontcopy
Source: "welcome-brand-200.bmp"; DestDir: "{tmp}"; Flags: dontcopy
Source: "..\..\build\Collector_artefacts\Release\Collector.exe"; DestDir: "{app}"; Flags: ignoreversion

; Q 1.0 (Collector's old name): its program and shortcuts go
[InstallDelete]
Type: files; Name: "{autopf}\dmajorsound\Q\Q.exe"
Type: dirifempty; Name: "{autopf}\dmajorsound\Q"
Type: files; Name: "{autoprograms}\Q.lnk"
Type: files; Name: "{autodesktop}\Q.lnk"

[Tasks]
Name: "desktopicon"; Description: "Put Collector on the Desktop"; Flags: unchecked

[Icons]
Name: "{autoprograms}\Collector"; Filename: "{app}\Collector.exe"
Name: "{autodesktop}\Collector"; Filename: "{app}\Collector.exe"; Tasks: desktopicon

; Collector opens when the setup is done (also after a silent update: no skipifsilent)
[Run]
Filename: "{app}\Collector.exe"; Description: "Open Collector now"; Flags: nowait postinstall

[Messages]
WelcomeLabel1=Collector%ndmajor tools in one place.
WelcomeLabel2=Collector installs and updates the dmajorsound tools - Ahh!, Alfred, Binocular and OLAAF - fresh from GitHub.

[Code]
#include "branding.iss"

procedure InitializeWizard();
begin
  BrandWelcome('Collector - dmajor tools in one place.',
    'Collector installs and updates the dmajorsound tools - Ahh!, Alfred, Binocular and OLAAF - always in their newest version, fresh from GitHub.' + #13#10 + #13#10 +
    'Collector needs an internet connection.');
end;
