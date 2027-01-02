; The Windows installer, for Inno Setup 6.7 or 7. windows_installer.ps1 checks the package and starts the compiler with the values below.
; Everything is for one person: no administrator, nothing outside the folder of the program and the person's own registry.
#ifndef Package
  #error Use windows_installer.ps1
#endif
#if Ver < EncodeVer(6, 7, 0)
  #error Inno Setup 6.7 or newer is needed
#endif
#define Settings "{localappdata}\Glancelot\Glancelot"
#define Id "4747877F-C36A-4145-B176-21156604E2DA"

[Setup]
; The id makes a newer version replace an older one. Never change it.
AppId={{{#Id}}
AppName=Glancelot
AppVersion={#Version}
AppVerName=Glancelot {#Version}
AppPublisher=The Glancelot project
AppPublisherURL=https://github.com/dvortsis/glancelot
AppSupportURL=https://github.com/dvortsis/glancelot/issues
AppUpdatesURL=https://github.com/dvortsis/glancelot/releases
VersionInfoVersion={#Number}
PrivilegesRequired=lowest
DefaultDirName={autopf}\Glancelot
DisableDirPage=yes
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; Qt 6.8 needs Windows 10 version 1809.
MinVersion=10.0.17763
; The app holds this while it runs (app/main.cpp). Setup and the uninstaller then ask the person to close it.
AppMutex=Glancelot-is-running
OutputDir={#Output}
OutputBaseFilename=Glancelot-windows-x86_64-setup
SetupIconFile={#Repo}\assets\brand\icons\app\favicon.ico
UninstallDisplayIcon={app}\bin\glancelot.exe
UninstallDisplayName=Glancelot
Compression=lzma2
SolidCompression=yes
WizardStyle=modern dynamic

[Languages]
Name: en; MessagesFile: "compiler:Default.isl"

[Tasks]
; Only the first time. After that, the switch in the app's own settings decides.
Name: associations; Description: "Offer Glancelot for photos under ""Open with"" (your default app stays the same)"; Check: not WasInstalled

[InstallDelete]
; What an older version had and this one hasn't, such as a plugin, must go. Only in a folder that holds Glancelot.
Type: filesandordirs; Name: "{app}\bin"; Check: HoldsGlancelot
Type: filesandordirs; Name: "{app}\plugins"; Check: HoldsGlancelot
Type: filesandordirs; Name: "{app}\qml"; Check: HoldsGlancelot
Type: filesandordirs; Name: "{app}\qt-sbom"; Check: HoldsGlancelot
Type: filesandordirs; Name: "{app}\licenses"; Check: HoldsGlancelot
Type: filesandordirs; Name: "{app}\translations"; Check: HoldsGlancelot

[Files]
Source: "{#Package}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#AddBackslash(CompilerPath)}license.txt"; DestDir: "{app}\licenses"; DestName: "Inno-Setup.txt"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\Glancelot"; Filename: "{app}\bin\glancelot.exe"

[Run]
; The app itself writes and removes the entry (src/app/shell_associations.cpp), so that there is one list of file types.
Filename: "{app}\bin\glancelot.exe"; Parameters: "--file-associations add"; Flags: runhidden; Tasks: associations
Filename: "{app}\bin\glancelot.exe"; Parameters: "--file-associations update"; Flags: runhidden; Check: WasInstalled
Filename: "{app}\bin\glancelot.exe"; Description: "{cm:LaunchProgram,Glancelot}"; Flags: nowait postinstall skipifsilent

[UninstallRun]
Filename: "{app}\bin\glancelot.exe"; Parameters: "--file-associations remove"; Flags: runhidden; RunOnceId: "associations"

[UninstallDelete]
; What Qt keeps to start faster. It is made again when it's needed.
Type: filesandordirs; Name: "{#Settings}\cache"

[Code]
var
  Before: Boolean;

function InitializeSetup: Boolean;
begin
  Before := RegKeyExists(HKEY_CURRENT_USER, 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{{#Id}}_is1');
  Result := True;
end;

function WasInstalled: Boolean;
begin
  Result := Before;
end;

function HoldsGlancelot: Boolean;
begin
  Result := FileExists(ExpandConstant('{app}\.glancelot-package-staging'));
end;

procedure CurUninstallStepChanged(Step: TUninstallStep);
var
  Settings: String;
begin
  Settings := ExpandConstant('{#Settings}');
  if (Step <> usPostUninstall) or UninstallSilent or not DirExists(Settings) then
    exit;
  if SuppressibleMsgBox('Keep your Glancelot settings?' + #13#10#13#10 +
      'Select Yes to keep them for the next time you install Glancelot.' + #13#10#13#10 +
      'Select No to delete your settings, favorites and the record of file changes that Undo uses. A portable copy of Glancelot uses the same ones. Your photos stay as they are.',
      mbConfirmation, MB_YESNO, IDYES) = IDNO then
  begin
    DelTree(Settings, True, True, True);
    RemoveDir(ExpandConstant('{localappdata}\Glancelot'));
  end;
end;
