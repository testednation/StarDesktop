; Inno Setup 6.3 or newer (https://jrsoftware.org/isinfo.php).  Build with ..\build-installer.bat, or open this file in the Inno Setup compiler.
; Expects the program built next to this folder: StarDesktop.exe (64-bit) and / or StarDesktop32.exe (32-bit).

#ifndef AppVer
  #define AppVer "4.20.0"
#endif
#define AppName "StarDesktop"
#define AppExe  "StarDesktop.exe"

#define Have64 0
#define Have32 0
#if FileExists(SourcePath + "..\StarDesktop.exe")
  #undef Have64
  #define Have64 1
#endif
#if FileExists(SourcePath + "..\StarDesktop32.exe")
  #undef Have32
  #define Have32 1
#endif
#if !Have64 && !Have32
  #error Build StarDesktop first (build.bat or build32.bat): StarDesktop.exe / StarDesktop32.exe not found.
#endif

[Setup]
AppId={{E937E36B-C7CA-4563-85D9-5B30E5D4FFAE}}
AppName={#AppName}
AppVersion={#AppVer}
AppVerName={#AppName} {#AppVer}
AppPublisher=Nossy Drelich
; Authenticode signing is opt-in: build-installer.bat passes /DSIGN=1 and defines the
; "stardesktop" sign tool (it points back at ..\sign.bat) only when a certificate is set up.
#ifdef SIGN
SignTool=stardesktop
SignedUninstaller=yes
#endif
VersionInfoVersion={#AppVer}
VersionInfoProductName={#AppName}
VersionInfoProductVersion={#AppVer}
VersionInfoDescription={#AppName} {#AppVer} setup
VersionInfoCompany=Nossy Drelich
VersionInfoCopyright=Nossy Drelich
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
OutputDir=..\dist
OutputBaseFilename=StarDesktop-Setup-{#AppVer}
SetupIconFile=..\assets\StarDesktop.ico
UninstallDisplayIcon={app}\{#AppExe}
UninstallDisplayName={#AppName} {#AppVer}
WizardImageFile=..\assets\wizard-large.bmp
WizardSmallImageFile=..\assets\wizard-small.bmp
WizardStyle=modern
Compression=lzma2/max
SolidCompression=yes
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=dialog
; 4.17.0: upgrade in place over a version that is still running. When StarDesktop is the shell it holds
; {app}\StarDesktop.exe open, which would otherwise make the file copy fail. The Restart Manager closes
; what it has to, the files are swapped, and RestartApplications brings the shell back automatically.
CloseApplications=force
RestartApplications=yes
#if Have64
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
#endif
MinVersion=10.0

[Tasks]
Name: "desktopicon"; Description: "Create a &desktop shortcut"; Flags: unchecked

[Files]
#if Have64 && Have32
Source: "..\StarDesktop.exe";   DestDir: "{app}"; DestName: "{#AppExe}"; Check: Is64BitInstallMode;     Flags: ignoreversion
Source: "..\StarDesktop32.exe"; DestDir: "{app}"; DestName: "{#AppExe}"; Check: not Is64BitInstallMode; Flags: ignoreversion
#elif Have64
Source: "..\StarDesktop.exe";   DestDir: "{app}"; DestName: "{#AppExe}"; Flags: ignoreversion
#else
Source: "..\StarDesktop32.exe"; DestDir: "{app}"; DestName: "{#AppExe}"; Flags: ignoreversion
#endif
; The voidtools SDK DLL (file search). Optional: StarDesktop downloads it when it is missing.
Source: "..\Everything64.dll"; DestDir: "{app}"; Check: Is64BitInstallMode;     Flags: ignoreversion skipifsourcedoesntexist
Source: "..\Everything32.dll"; DestDir: "{app}"; Check: not Is64BitInstallMode; Flags: ignoreversion skipifsourcedoesntexist
Source: "..\README.md";        DestDir: "{app}"; Flags: ignoreversion
Source: "..\CHANGELOG.md";     DestDir: "{app}"; Flags: ignoreversion
Source: "..\assets\StarDesktop.ico"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\{#AppExe}"; IconFilename: "{app}\StarDesktop.ico"
Name: "{group}\Uninstall {#AppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; IconFilename: "{app}\StarDesktop.ico"; Tasks: desktopicon

[Run]
Filename: "{app}\{#AppExe}"; Description: "Start {#AppName} now (it opens as a shell next to, or instead of, Explorer - see the README)"; Flags: nowait postinstall skipifsilent unchecked; Check: not StarDesktopRunning

[Code]
const
  WinlogonKey = 'Software\Microsoft\Windows NT\CurrentVersion\Winlogon';
  AppKey = 'Software\StarDesktop';

function FindWindow(lpClassName, lpWindowName: String): THandle;
  external 'FindWindowW@user32.dll stdcall';

function PostMessage(hWnd: THandle; Msg: Cardinal; wParam, lParam: Longint): Boolean;
  external 'PostMessageW@user32.dll stdcall';

var
  ShellWasRunning: Boolean;

{ True when a StarDesktop shell is already running. Its desktop window always carries the unique class
  name "StarDesktopDesktop", so we can see it without a process walk. }
function StarDesktopRunning: Boolean;
begin
  Result := (FindWindow('StarDesktopDesktop', '') <> 0) or
            (FindWindow('StarDesktopTaskbar', '') <> 0);
end;

function InitializeSetup(): Boolean;
begin
  Result := True;
  ShellWasRunning := StarDesktopRunning;
end;

{ Auto-close running shell instances before copying files so upgrade-on-top never hits locked files. }
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  hDesk, hBar: THandle;
  ResCode: Integer;
begin
  Result := '';
  if StarDesktopRunning then
  begin
    ShellWasRunning := True;
    // Send WM_CLOSE ($0010) cleanly to shell windows first
    hDesk := FindWindow('StarDesktopDesktop', '');
    if hDesk <> 0 then PostMessage(hDesk, $0010, 0, 0);
    hBar := FindWindow('StarDesktopTaskbar', '');
    if hBar <> 0 then PostMessage(hBar, $0010, 0, 0);
    Sleep(200);

    // Force close any remaining instances or watchdog processes
    Exec('cmd.exe', '/c taskkill /F /IM StarDesktop.exe /IM StarDesktop32.exe 2>nul', '', SW_HIDE, ewWaitUntilTerminated, ResCode);
    Sleep(300);
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  ResCode: Integer;
begin
  // If the shell was closed during the upgrade, restart it automatically now that the new files are in place.
  if (CurStep = ssPostInstall) and ShellWasRunning then
  begin
    Exec(ExpandConstant('{app}\{#AppExe}'), '', '', SW_SHOWNORMAL, ewNoWait, ResCode);
  end;
end;

{ If StarDesktop is registered as the Windows shell, the machine would show a black screen after it is removed: put Explorer back first. }
procedure RestoreExplorerShell;
var
  v: String;
  root: Integer;
begin
  if RegQueryStringValue(HKCU, WinlogonKey, 'Shell', v) then
    if Pos('stardesktop', LowerCase(v)) > 0 then
      RegDeleteValue(HKCU, WinlogonKey, 'Shell');
  if IsWin64 then root := HKLM64 else root := HKLM;
  if RegQueryStringValue(root, WinlogonKey, 'Shell', v) then
    if Pos('stardesktop', LowerCase(v)) > 0 then
      RegWriteStringValue(root, WinlogonKey, 'Shell', 'explorer.exe');
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  ResCode: Integer;
begin
  if CurUninstallStep = usUninstall then
  begin
    RestoreExplorerShell;
    Exec('cmd.exe', '/c taskkill /F /IM StarDesktop.exe /IM StarDesktop32.exe 2>nul', '', SW_HIDE, ewWaitUntilTerminated, ResCode);
    Sleep(200);
  end;
  if CurUninstallStep = usPostUninstall then
  begin
    if not UninstallSilent then
      if MsgBox('Also remove your StarDesktop settings, logs and cached data?' + #13#10 + #13#10 +
                'Choose No to keep them for a later reinstall.', mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
      begin
        RegDeleteKeyIncludingSubkeys(HKCU, AppKey);
        DelTree(ExpandConstant('{localappdata}\StarDesktop'), True, True, True);
      end;
  end;
end;
