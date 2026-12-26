; SPDX-License-Identifier: GPL-3.0-or-later
; Omega Graphics Studio — Offline Windows x64 Installer (Inno Setup 6)
; Bundles GPL-3.0 LICENSE, NOTICE.md, CycloneDX SBOM, desktop app, CLI, and Rust VTracer worker.
; Zero network dependency; Ghostscript (AGPL-3.0-or-later) is NOT bundled (see ADR-001).

#define AppName "Omega Graphics Studio"
#define AppVersion "0.1.0"
#define AppPublisher "Omega Graphics Studio Contributors"
#define AppURL "https://github.com/pastemedia/Omega-Graphics-Studio-"
#define AppExeName "omega-desktop.exe"
#ifndef DistDir
  #define DistDir "..\build\win-msvc-x64\portable"
#endif

[Setup]
AppId={{7E8A54E2-3B61-4F29-9A40-9E154E4B91D0}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppPublisher}
AppPublisherURL={#AppURL}
AppSupportURL={#AppURL}
LicenseFile=..\LICENSE
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
ChangesAssociations=yes
OutputDir=..\build\installer
OutputBaseFilename=OmegaGraphicsStudio-{#AppVersion}-win-x64-offline
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
UninstallDisplayIcon={app}\{#AppExeName}
#ifdef SignToolCmd
SignTool=omega_sign {#SignToolCmd}
SignedUninstaller=yes
#endif

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"
Name: "assoc_ogd"; Description: "Associate .ogd documents with {#AppName}"; GroupDescription: "File Associations:"

[Files]
; Core binaries (offline-ready, no runtime downloader)
Source: "{#DistDir}\{#AppExeName}"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#DistDir}\omega-cli.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#DistDir}\omega-vtracer-worker.exe"; DestDir: "{app}"; Flags: ignoreversion skipifsourcedoesntexist
Source: "{#DistDir}\*.dll"; DestDir: "{app}"; Flags: ignoreversion skipifsourcedoesntexist
Source: "{#DistDir}\platforms\*"; DestDir: "{app}\platforms"; Flags: ignoreversion recursesubdirs createallsubdirs skipifsourcedoesntexist
Source: "{#DistDir}\styles\*"; DestDir: "{app}\styles"; Flags: ignoreversion recursesubdirs createallsubdirs skipifsourcedoesntexist
Source: "{#DistDir}\imageformats\*"; DestDir: "{app}\imageformats"; Flags: ignoreversion recursesubdirs createallsubdirs skipifsourcedoesntexist
; Governance, license, and SBOM artifacts (mandatory GPL-3.0-or-later compliance)
Source: "..\LICENSE"; DestDir: "{app}\licenses"; Flags: ignoreversion
Source: "..\NOTICE.md"; DestDir: "{app}\licenses"; Flags: ignoreversion
Source: "{#DistDir}\sbom.cdx.json"; DestDir: "{app}\licenses"; Flags: ignoreversion skipifsourcedoesntexist

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\{#AppExeName}"
Name: "{group}\Omega CLI"; Filename: "{app}\omega-cli.exe"
Name: "{group}\Uninstall {#AppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExeName}"; Tasks: desktopicon

[Registry]
; .ogd file association
Root: HKA; Subkey: "Software\Classes\.ogd"; ValueType: string; ValueName: ""; ValueData: "OmegaGraphicsStudio.Document"; Flags: uninsdeletevalue; Tasks: assoc_ogd
Root: HKA; Subkey: "Software\Classes\.ogd\OpenWithProgids"; ValueType: string; ValueName: "OmegaGraphicsStudio.Document"; ValueData: ""; Flags: uninsdeletevalue; Tasks: assoc_ogd
Root: HKA; Subkey: "Software\Classes\OmegaGraphicsStudio.Document"; ValueType: string; ValueName: ""; ValueData: "Omega Graphics Document"; Flags: uninsdeletekey; Tasks: assoc_ogd
Root: HKA; Subkey: "Software\Classes\OmegaGraphicsStudio.Document\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\{#AppExeName},0"; Tasks: assoc_ogd
Root: HKA; Subkey: "Software\Classes\OmegaGraphicsStudio.Document\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExeName}"" ""%1"""; Tasks: assoc_ogd

[Run]
Filename: "{app}\{#AppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(AppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent
