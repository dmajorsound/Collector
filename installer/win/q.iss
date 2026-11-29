; Q setup for Windows (Inno Setup 6). Installs Q for the current user (no administrator rights needed):
; %LOCALAPPDATA%\Programs\dmajorsound\Q, with a Start menu entry. The version comes from the build:
;   ISCC /DAppVer=1.0 /DFileVer=1.0 installer\win\q.iss
; Q's own update runs this setup with /SILENT: it closes Q, replaces it and starts it again.
#ifndef AppVer
  #define AppVer "1.0"
#endif
#ifndef FileVer
  #define FileVer "1.0"
#endif

[Setup]
AppId={{E99B583C-2E13-4107-ADBE-A13511AD8655}
AppName=Q
AppVersion={#AppVer}
AppVerName=Q {#AppVer}
AppPublisher=dmajorsound
AppPublisherURL=https://dmajorsound.com
DefaultDirName={autopf}\dmajorsound\Q
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
OutputBaseFilename=Q_{#FileVer}_win64
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
SetupIconFile=Q.ico
UninstallDisplayIcon={app}\Q.exe
UninstallDisplayName=Q (dmajorsound)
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
Source: "..\..\build\Q_artefacts\Release\Q.exe"; DestDir: "{app}"; Flags: ignoreversion

[Tasks]
Name: "desktopicon"; Description: "Put Q on the Desktop"; Flags: unchecked

[Icons]
Name: "{autoprograms}\Q"; Filename: "{app}\Q.exe"
Name: "{autodesktop}\Q"; Filename: "{app}\Q.exe"; Tasks: desktopicon

; Q opens when the setup is done (also after a silent update: no skipifsilent)
[Run]
Filename: "{app}\Q.exe"; Description: "Open Q now"; Flags: nowait postinstall

[Messages]
WelcomeLabel1=Q%nYour tools, fresh from the lab
WelcomeLabel2=Q installs and updates the dmajorsound tools - Ahh!, Alfred, Binocular and OLAAF - fresh from GitHub.

[Code]
#include "branding.iss"

procedure InitializeWizard();
begin
  BrandWelcome('Q - Your tools, fresh from the lab',
    'Q installs and updates the dmajorsound tools - Ahh!, Alfred, Binocular and OLAAF - always in their newest version, fresh from GitHub.' + #13#10 + #13#10 +
    'Q needs an internet connection.');
end;
