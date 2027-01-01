; The setup file: installs for the current user, or unpacks a portable copy. Built by packaging\package.ps1.
; Silent use:  /VERYSILENT /SUPPRESSMSGBOXES [/DIR="..."] [/RELAUNCH=1]            install
;              /VERYSILENT /SUPPRESSMSGBOXES /PORTABLE=1 /DIR="..." [/RELAUNCH=1]  portable copy
;              unins000.exe /VERYSILENT [/REMOVESETTINGS=1]                        uninstall
#ifndef Branding
  #error Build this with packaging\package.ps1
#endif
#include Branding
#define ExeName AppName + ".exe"
; What the app was called before. An update removes the program file and the icons with this name.
#ifndef OldAppName
  #define OldAppName "Whiteboard"
#endif
#define OldExeName OldAppName + ".exe"
#define FileType AppId + ".Board"
; Identifies the app to updates and must never change, not even when the app gets another name.
#ifndef SetupId
  #define SetupId "D70B897F-A47B-4337-9B2A-DD406AE740B5"
#endif

#ifndef SetupBaseName
  #define SetupBaseName AppName + "-Setup"
#endif

[Setup]
AppId={{{#SetupId}}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
VersionInfoVersion={#AppVersion}
OutputBaseFilename={#SetupBaseName}
SetupIconFile={#AppIcon}
UninstallDisplayIcon={app}\{#ExeName}
PrivilegesRequired=lowest
SetupArchitecture=x64
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
DefaultDirName={autopf}\{#AppName}
DisableDirPage=no
DirExistsWarning=no
DisableProgramGroupPage=yes
Uninstallable=not IsPortable
CreateUninstallRegKey=not IsPortable
ChangesAssociations=not IsPortable
; A running app is found by the code below, which asks and never closes it.
CloseApplications=no
; Protects administrators from folders of other users. Here it would only block a user's own linked folders.
RedirectionGuard=no
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern dynamic

[Tasks]
Name: desktopicon; Description: "Add an icon to the desktop"; Flags: unchecked; Check: not IsPortable

[InstallDelete]
; When updating: parts of the old version that the new one may no longer have. Never "Data".
Type: filesandordirs; Name: "{app}\qml"; Check: IsUpdate
Type: filesandordirs; Name: "{app}\plugins"; Check: IsUpdate
Type: filesandordirs; Name: "{app}\licenses"; Check: IsUpdate
Type: files; Name: "{app}\Qt6*.dll"; Check: IsUpdate
Type: files; Name: "{app}\{#OldExeName}"; Check: IsUpdate
Type: files; Name: "{autoprograms}\{#OldAppName}.lnk"; Check: IsUpdate and not IsPortable
Type: files; Name: "{autodesktop}\{#OldAppName}.lnk"; Check: IsUpdate and not IsPortable

[Files]
Source: "{#AppFiles}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "portable.ini"; DestDir: "{app}"; Flags: ignoreversion; Check: IsPortable

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#ExeName}"; Check: not IsPortable
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#ExeName}"; Tasks: desktopicon

[Registry]
Root: HKCU; Subkey: "Software\Classes\.{#FileExtension}"; ValueType: string; ValueData: "{#FileType}"; Flags: uninsdeletevalue uninsdeletekeyifempty; Check: not IsPortable
Root: HKCU; Subkey: "Software\Classes\.{#FileExtension}\OpenWithProgids"; ValueType: string; ValueName: "{#FileType}"; Flags: uninsdeletevalue uninsdeletekeyifempty; Check: not IsPortable
Root: HKCU; Subkey: "Software\Classes\{#FileType}"; ValueType: string; ValueData: "{#AppName} board"; Flags: uninsdeletekey; Check: not IsPortable
Root: HKCU; Subkey: "Software\Classes\{#FileType}\DefaultIcon"; ValueType: string; ValueData: "{app}\{#ExeName},0"; Check: not IsPortable
Root: HKCU; Subkey: "Software\Classes\{#FileType}\shell\open\command"; ValueType: string; ValueData: """{app}\{#ExeName}"" ""%1"""; Check: not IsPortable

[Run]
Filename: "{app}\{#ExeName}"; Description: "Start {#AppName}"; Flags: nowait postinstall skipifsilent
Filename: "{app}\{#ExeName}"; Flags: nowait skipifnotsilent; Check: ShouldSilentRelaunch

[Code]
var
  ModePage: TInputOptionWizardPage;
  InstallDir, PortableDir: String;
  Installed, Updating: Boolean;

function IsPortable: Boolean;
begin
  Result := ModePage.Values[1];
end;

function IsUpdate: Boolean;
begin
  Result := Updating;
end;

function ShouldSilentRelaunch: Boolean;
begin
  Result := ExpandConstant('{param:RELAUNCH|0}') = '1';
end;

// The app, under its present or its earlier name.
function HasApp(const Dir: String): Boolean;
begin
  Result := FileExists(AddBackslash(Dir) + '{#ExeName}') or FileExists(AddBackslash(Dir) + '{#OldExeName}');
end;

// The program file cannot be opened for writing while the program runs.
function IsInUse(const FileName: String): Boolean;
var
  F: TFileStream;
begin
  Result := False;
  if not FileExists(FileName) then Exit;
  try
    F := TFileStream.Create(FileName, fmOpenReadWrite or fmShareExclusive);
    F.Free;
  except
    Result := True;
  end;
end;

function IsRunning(const Dir: String): Boolean;
begin
  Result := IsInUse(AddBackslash(Dir) + '{#ExeName}') or IsInUse(AddBackslash(Dir) + '{#OldExeName}');
end;

// Asks until the program is closed. False: the user gave up, or nobody can be asked.
function WaitUntilClosed(const Dir: String): Boolean;
var
  Name: String;
  Tries: Integer;
begin
  // Give a freshly launched auto-update a moment to finish flushing and exit cleanly.
  Tries := 0;
  while IsRunning(Dir) and (Tries < 40) do begin
    Sleep(250);
    Tries := Tries + 1;
  end;
  Result := True;
  while Result and IsRunning(Dir) do begin
    Name := '{#AppName}';
    if IsInUse(AddBackslash(Dir) + '{#OldExeName}') then Name := '{#OldAppName}';
    Result := SuppressibleMsgBox(Name + ' is open. Close it, then try again.', mbError, MB_RETRYCANCEL, IDCANCEL) = IDRETRY;
  end;
end;

function IsEmptyFolder(const Dir: String): Boolean;
var
  F: TFindRec;
begin
  Result := True;
  if FindFirst(AddBackslash(Dir) + '*', F) then
  try
    repeat
      if (F.Name <> '.') and (F.Name <> '..') then Result := False;
    until not Result or not FindNext(F);
  finally
    FindClose(F);
  end;
end;

// Installed and portable copies must not be mixed: portable.ini would hide the installed copy's settings.
function FolderProblem(const Dir: String): String;
begin
  Result := '';
  if IsPortable and FileExists(AddBackslash(Dir) + 'unins000.exe') then
    Result := 'This folder contains an installed copy of {#AppName}. Choose another folder for the portable copy.'
  else if not IsPortable and FileExists(AddBackslash(Dir) + 'portable.ini') then
    Result := 'This folder contains a portable copy of {#AppName}. Choose another folder, or go back and choose "Portable" to update it.';
end;

procedure InitializeWizard;
var
  Old: String;
begin
  ModePage := CreateInputOptionPage(wpWelcome, 'How do you want to use {#AppName}?', 'Neither choice needs administrator rights.',
    '', True, False);
  ModePage.Add('Install for me'#13#10'Adds {#AppName} to the Start menu and opens .{#FileExtension} files with it. Boards are kept in your documents.');
  ModePage.Add('Portable'#13#10'Puts everything into one folder, for example on a USB drive. Settings and boards stay in that folder.');

  InstallDir := WizardDirValue;
  Installed := RegQueryStringValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{' + '{#SetupId}' + '}_is1', 'Inno Setup: App Path', Old)
    and HasApp(Old);
  if ExpandConstant('{param:DIR|}') <> '' then
    PortableDir := WizardDirValue
  else if FileExists(ExpandConstant('{src}\portable.ini')) then
    PortableDir := ExpandConstant('{src}')
  else
    PortableDir := ExpandConstant('{src}\{#AppName}');
  if ExpandConstant('{param:PORTABLE|0}') = '1' then ModePage.SelectedValueIndex := 1 else ModePage.SelectedValueIndex := 0;
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := (PageID = wpSelectDir) and not IsPortable and Installed;  // an update stays where the app is
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var
  Dir, Problem: String;
begin
  Result := True;
  if CurPageID = ModePage.ID then begin
    if IsPortable then WizardForm.DirEdit.Text := PortableDir else WizardForm.DirEdit.Text := InstallDir;
  end else if CurPageID = wpSelectDir then begin
    Dir := WizardDirValue;
    if IsPortable then PortableDir := Dir else InstallDir := Dir;
    Problem := FolderProblem(Dir);
    if Problem <> '' then begin
      SuppressibleMsgBox(Problem, mbError, MB_OK, IDOK);
      Result := False;
    end else if not HasApp(Dir) and not IsEmptyFolder(Dir) then
      Result := SuppressibleMsgBox('This folder already contains other files:'#13#10#13#10 + Dir + #13#10#13#10'Put {#AppName} there anyway?',
        mbConfirmation, MB_YESNO, IDYES) = IDYES;
  end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Dir: String;
begin
  Dir := ExpandConstant('{app}');
  Result := FolderProblem(Dir);
  if (Result = '') and not WaitUntilClosed(Dir) then
    Result := '{#AppName} is still open, so nothing was changed. Close it and start the setup again.';
  Updating := HasApp(Dir);
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  if (CurPageID = wpFinished) and IsPortable then begin
    WizardForm.FinishedLabel.Caption := 'The portable copy is ready. To start it, open {#ExeName} in this folder:'#13#10#13#10 + ExpandConstant('{app}') + #13#10;
    WizardForm.IncTopDecHeight(WizardForm.RunList, WizardForm.AdjustLabelHeight(WizardForm.FinishedLabel));
  end;
end;

function InitializeUninstall: Boolean;
begin
  Result := WaitUntilClosed(ExpandConstant('{app}'));
end;

// Boards are never touched, and neither is anything needed to restore them: backups, rescued boards, the note about
// an unfinished move of the boards folder (move.json), and library.json, which tells which backup belongs to a damaged board.
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Roaming, Local, Exe: String;
  Remove: Boolean;
begin
  if CurUninstallStep = usPostUninstall then begin
    // Names Windows itself noted for this program when it was started.
    Exe := ExpandConstant('{app}\{#ExeName}');
    RegDeleteValue(HKCU, 'Software\Classes\Local Settings\Software\Microsoft\Windows\Shell\MuiCache', Exe + '.FriendlyAppName');
    RegDeleteValue(HKCU, 'Software\Classes\Local Settings\Software\Microsoft\Windows\Shell\MuiCache', Exe + '.ApplicationCompany');
    RegDeleteValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Search\JumplistData', Exe);
  end;
  if CurUninstallStep <> usUninstall then Exit;
  Roaming := ExpandConstant('{userappdata}\{#AppId}');
  Local := ExpandConstant('{localappdata}\{#AppId}');
  if UninstallSilent then
    Remove := ExpandConstant('{param:REMOVESETTINGS|0}') = '1'
  else
    Remove := DirExists(Roaming) and
      (MsgBox('Also remove your settings and pen presets?'#13#10#13#10'Your boards are kept in either case.', mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES);
  DelTree(Local + '\cache', True, True, True);  // made by Qt for speed only
  RemoveDir(Local + '\Temp');  // RemoveDir removes only empty folders
  RemoveDir(Local + '\Rescued');
  RemoveDir(Local + '\Backups');
  if not DirExists(Local + '\Backups') then DeleteFile(Local + '\library.json');
  RemoveDir(Local);
  if Remove then begin
    DelTree(Roaming + '\*.json*', False, True, False);
    RemoveDir(Roaming);
  end;
end;
