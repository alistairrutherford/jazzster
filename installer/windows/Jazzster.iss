; Inno Setup script for the Windows installer: the VST3 and the standalone app.
; Built by CI:  iscc /DAppVersion=1.0.0 /DBuildDir=<...>\Jazzster_artefacts\Release /O<output dir> Jazzster.iss

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef BuildDir
  #define BuildDir "..\..\build\plugin\plugin\Jazzster_artefacts\Release"
#endif

[Setup]
AppId={{6B3C2E1A-7F4D-4E8B-9A21-4C5D6E7F8A90}
AppName=Jazzster
AppVersion={#AppVersion}
AppPublisher=Jazzster
DefaultDirName={autopf}\Jazzster
DefaultGroupName=Jazzster
DisableProgramGroupPage=yes
OutputBaseFilename=Jazzster-{#AppVersion}-Windows
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
UninstallDisplayName=Jazzster {#AppVersion}

[Types]
Name: "full"; Description: "VST3 plug-in and standalone app"
Name: "custom"; Description: "Choose"; Flags: iscustom

[Components]
Name: "vst3"; Description: "VST3 plug-in (Ableton Live, Cubase, Reaper, FL Studio, ...)"; Types: full custom
Name: "app"; Description: "Standalone app"; Types: full custom

[Files]
Source: "{#BuildDir}\VST3\Jazzster.vst3\*"; DestDir: "{commoncf64}\VST3\Jazzster.vst3"; Components: vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#BuildDir}\Standalone\Jazzster.exe"; DestDir: "{app}"; Components: app; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\Jazzster"; Filename: "{app}\Jazzster.exe"; Components: app

[Run]
Filename: "{app}\Jazzster.exe"; Description: "Open Jazzster"; Components: app; Flags: nowait postinstall skipifsilent
