; ROTOR - Windows installer, for Inno Setup 6.
;
; Built and called by CI (.github/workflows/windows.yml), which passes the
; version and the artefact folder. It packs what the build produced; it never
; builds anything itself, so an installer can never ship a binary nobody
; compiled. Same discipline as the ISO installer this is adapted from.

#ifndef AppVersion
  #define AppVersion "0.1.0"
#endif

#ifndef SrcRoot
  #define SrcRoot "..\build-win\Rotor_artefacts\Release"
#endif

#define AppName      "ROTOR"
#define AppPublisher "Naaman"
#define AppAuthor    "Gussa Naaman"

#if VER < EncodeVer(6,0,0)
  #error ROTOR's installer needs Inno Setup 6. Get it from https://jrsoftware.org/isdl.php
#endif

; --- compile-time proof that there is something to pack ----------------------
; The bundle FOLDER existing proves nothing - a build that died half way leaves
; an empty one, and it installs perfectly and then fails to load.
#if !DirExists(SrcRoot + "\VST3\ROTOR.vst3")
  #error The VST3 bundle is missing - the build did not run.
#endif
#if !FileExists(SrcRoot + "\VST3\ROTOR.vst3\Contents\x86_64-win\ROTOR.vst3")
  #error The VST3 bundle is empty - the build did not finish.
#endif
#if !FileExists(SrcRoot + "\Standalone\ROTOR.exe")
  #error The standalone was not built.
#endif

[Setup]
AppId={{B7E91D24-6A5F-4C83-8E07-ROTOR000A001}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppPublisher}
AppCopyright={#AppAuthor}
VersionInfoVersion={#AppVersion}
VersionInfoCompany={#AppPublisher}
VersionInfoDescription=ROTOR - per-band phase correlation meter
DefaultDirName={autopf}\{#AppPublisher}\{#AppName}
DefaultGroupName={#AppPublisher}
DisableProgramGroupPage=yes
OutputDir=..\dist
OutputBaseFilename=ROTOR-{#AppVersion}-windows
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
InfoBeforeFile=INFO-BEFORE.txt
#ifdef RotorIcon
SetupIconFile={#RotorIcon}
#endif
UninstallDisplayName={#AppName} {#AppVersion}
UninstallDisplayIcon={app}\ROTOR.exe

; Writing to Common Files needs elevation. Asking for it up front is honest;
; discovering it half way through a copy is not.
PrivilegesRequired=admin

; Refuse rather than corrupt: a VST3 folder that is half replaced because the
; DAW had it open is a plug-in that crashes on the next scan.
CloseApplications=yes
RestartApplications=no

[Types]
Name: "full";   Description: "Everything"
Name: "custom"; Description: "Choose what to install"; Flags: iscustom

[Components]
Name: "vst3"; Description: "VST3 plug-in (Cubase, Live, Reaper, Bitwig)"; Types: full custom; Flags: checkablealone
Name: "app";  Description: "Standalone application";                      Types: full custom

[Files]
; The VST3 is a BUNDLE - a folder, not a file. recursesubdirs is what makes it
; arrive intact.
Source: "{#SrcRoot}\VST3\ROTOR.vst3\*"; \
    DestDir: "{commoncf64}\VST3\ROTOR.vst3"; \
    Components: vst3; \
    Flags: ignoreversion recursesubdirs createallsubdirs

Source: "{#SrcRoot}\Standalone\ROTOR.exe"; \
    DestDir: "{app}"; \
    Components: app; \
    Flags: ignoreversion

Source: "..\docs\DESIGN.md"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\ROTOR.exe"; Components: app

[UninstallDelete]
Type: dirifempty; Name: "{commoncf64}\VST3\ROTOR.vst3"

[Code]
// Verify, do not assume - an installer that reports success while leaving the
// plug-in folder empty is the most expensive kind of silent failure.
procedure CurStepChanged(CurStep: TSetupStep);
var
  Target: String;
begin
  if CurStep = ssPostInstall then
  begin
    if WizardIsComponentSelected('vst3') then
    begin
      Target := ExpandConstant('{commoncf64}\VST3\ROTOR.vst3\Contents\x86_64-win\ROTOR.vst3');
      if not FileExists(Target) then
        MsgBox('INSTALL FAILED: the plug-in is not at' + #13#10 + Target + #13#10#13#10 +
               'Nothing usable was installed for Cubase. Try running this ' +
               'installer again as administrator, with your DAW closed.',
               mbCriticalError, MB_OK);
    end;
  end;
end;
