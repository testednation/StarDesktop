; Inno Setup 6.3 or newer (https://jrsoftware.org/isinfo.php).  Build with ..\build-installer.bat, or open this file in the Inno Setup compiler.
; Expects the program built next to this folder: StarDesktop.exe (64-bit) and / or StarDesktop32.exe (32-bit).

#ifndef AppVer
  #define AppVer "4.82.1"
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
; Upgrade in place over an existing install (same AppId): no uninstall-first prompt, settings/config/
; cache in HKCU and %LOCALAPPDATA%\StarDesktop are never touched by setup, and silent installs
; (/SILENT /VERYSILENT) behave the same. When StarDesktop is the shell it holds {app}\StarDesktop.exe
; open, which would otherwise make the file copy fail: PrepareToInstall closes it gracefully first
; (so dimmed windows are restored), force-kills shell+watchdog if needed, waits for file unlock,
; and CurStepChanged relaunches the new version if it was running or is the registered shell.
CloseApplications=force
RestartApplications=yes
#if Have64 && !Have32
ArchitecturesAllowed=x64compatible
#endif
#if Have64
ArchitecturesInstallIn64BitMode=x64compatible
#endif
MinVersion=10.0

[Tasks]
Name: "desktopicon"; Description: "Create a &desktop shortcut"; Flags: unchecked
Name: "defaultshell"; Description: "Use StarDesktop as the default Windows shell for this user at next sign-in"; Flags: unchecked

[Files]
#if Have64 && Have32
Source: "..\StarDesktop.exe";   DestDir: "{app}"; DestName: "{#AppExe}"; Check: Is64BitInstallMode;     Flags: ignoreversion
Source: "..\StarDesktop32.exe"; DestDir: "{app}"; DestName: "{#AppExe}"; Check: not Is64BitInstallMode; Flags: ignoreversion
#elif Have64
Source: "..\StarDesktop.exe";   DestDir: "{app}"; DestName: "{#AppExe}"; Flags: ignoreversion
#else
Source: "..\StarDesktop32.exe"; DestDir: "{app}"; DestName: "{#AppExe}"; Flags: ignoreversion
#endif
Source: "..\README.md";        DestDir: "{app}"; Flags: ignoreversion
Source: "..\CHANGELOG.md";     DestDir: "{app}"; Flags: ignoreversion
Source: "..\LICENSE";          DestDir: "{app}"; Flags: ignoreversion
Source: "..\assets\StarDesktop-512.png"; DestDir: "{app}\assets"; Flags: ignoreversion
Source: "..\assets\StarDesktop.ico"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\extension\*"; DestDir: "{app}\extension"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\{#AppExe}"; IconFilename: "{app}\StarDesktop.ico"
Name: "{group}\Uninstall {#AppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; IconFilename: "{app}\StarDesktop.ico"; Tasks: desktopicon

[Run]
Filename: "{app}\{#AppExe}"; Description: "Start {#AppName} now (it opens as a shell next to, or instead of, Explorer - see the README)"; Flags: nowait postinstall skipifsilent unchecked; Check: not StarDesktopRunning

[InstallDelete]
; 4.48.0: an upgrade over an older install removes the previous version's executables left in {app}
; (build.bat names its output StarDesktop-v<version>.exe, and a copy sometimes ended up here). They are
; closed by PrepareToInstall first, and a shell registration that named one is repointed at {#AppExe}
; in CurStepChanged, so nothing dangles after the files are gone.
Type: files; Name: "{app}\StarDesktop-v*.exe"
Type: files; Name: "{app}\StarDesktop32-v*.exe"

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

function IsStarDesktopShell(const Value: String): Boolean;
var
  Name: String;
begin
  Name := LowerCase(ExtractFileName(RemoveQuotes(Trim(Value))));
  Result := (Name = 'stardesktop.exe') or (Name = 'stardesktop32.exe') or
            ((ExtractFileExt(Name) = '.exe') and
             ((Pos('stardesktop-v', Name) = 1) or (Pos('stardesktop32-v', Name) = 1)));
end;

function RegisteredAsShell: Boolean;
var
  v: String;
  root: Integer;
begin
  Result := False;
  if RegQueryStringValue(HKCU, WinlogonKey, 'Shell', v) and IsStarDesktopShell(v) then
    Result := True;
  if IsWin64 then root := HKLM64 else root := HKLM;
  if RegQueryStringValue(root, WinlogonKey, 'Shell', v) and IsStarDesktopShell(v) then
    Result := True;
end;

function InitializeSetup(): Boolean;
begin
  Result := True;
  ShellWasRunning := StarDesktopRunning;
end;

{ Auto-close every running StarDesktop (shell and watchdog, from any folder) before copying files so
  upgrade-on-top never hits locked files. The desktop and taskbar windows get a clean WM_CLOSE first;
  the watchdog may respawn the shell between the kill and the copy, so we keep killing and re-checking
  until no instance is left - only then does the file copy start. }
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  hDesk, hBar: THandle;
  ResCode: Integer;
  Wait: Integer;
begin
  Result := '';
  ShellWasRunning := ShellWasRunning or StarDesktopRunning;
  hDesk := FindWindow('StarDesktopDesktop', '');
  if hDesk <> 0 then PostMessage(hDesk, $0010, 0, 0);
  hBar := FindWindow('StarDesktopTaskbar', '');
  if hBar <> 0 then PostMessage(hBar, $0010, 0, 0);
  // Give the graceful close up to ~3 s so the exit path runs (restores dimmed
  // windows, saves state) before resorting to force-kill.
  for Wait := 1 to 30 do
  begin
    if not StarDesktopRunning then Break;
    Sleep(100);
  end;
  Exec('cmd.exe', '/c taskkill /F /IM StarDesktop.exe /IM StarDesktop32.exe /IM StarDesktop-v*.exe /IM StarDesktop32-v*.exe 2>nul', '', SW_HIDE, ewWaitUntilTerminated, ResCode);
  Sleep(250);
  for Wait := 1 to 20 do
  begin
    Exec('cmd.exe', '/c tasklist /FO CSV 2>nul | find /i "StarDesktop.exe" >nul', '', SW_HIDE, ewWaitUntilTerminated, ResCode);
    if ResCode <> 0 then Break;                        // matches StarDesktop.exe and StarDesktop32.exe: nothing left
    Exec('cmd.exe', '/c taskkill /F /IM StarDesktop.exe /IM StarDesktop32.exe /IM StarDesktop-v*.exe /IM StarDesktop32-v*.exe 2>nul', '', SW_HIDE, ewWaitUntilTerminated, ResCode);
    Sleep(300);
  end;
  Sleep(200);
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  ResCode: Integer;
  v: String;
  app: String;
  root: Integer;
  CanRegister: Boolean;
begin
  if CurStep = ssPostInstall then
  begin
    // 4.48.0: an old registration may name a versioned exe inside {app} that this upgrade just removed
    // (StarDesktop-v4.47.0.exe and friends are cleaned out below) - point it at the installed exe instead,
    // so the next sign-in cannot land on a file that is no longer there.
    app := ExpandConstant('{app}');
    if RegQueryStringValue(HKCU, WinlogonKey, 'Shell', v) then
      if (Pos(LowerCase(app), LowerCase(v)) > 0) and ((Pos('stardesktop-v', LowerCase(v)) > 0) or (Pos('stardesktop32-v', LowerCase(v)) > 0)) then
        RegWriteStringValue(HKCU, WinlogonKey, 'Shell', app + '\{#AppExe}');
    if IsWin64 then root := HKLM64 else root := HKLM;
    if RegQueryStringValue(root, WinlogonKey, 'Shell', v) then
      if (Pos(LowerCase(app), LowerCase(v)) > 0) and ((Pos('stardesktop-v', LowerCase(v)) > 0) or (Pos('stardesktop32-v', LowerCase(v)) > 0)) then
        RegWriteStringValue(root, WinlogonKey, 'Shell', app + '\{#AppExe}');
    if WizardIsTaskSelected('defaultshell') then
    begin
      v := '';
      RegQueryStringValue(HKCU, WinlogonKey, 'Shell', v);
      CanRegister := True;
      if not IsStarDesktopShell(v) then
        CanRegister := RegWriteStringValue(HKCU, AppKey, 'PrevShell', v);
      if CanRegister then
      begin
        if not RegWriteStringValue(HKCU, WinlogonKey, 'Shell', '"' + app + '\{#AppExe}"') then
          SuppressibleMsgBox('Setup could not register StarDesktop as the default Windows shell.', mbError, MB_OK, IDOK);
      end
      else
        SuppressibleMsgBox('Setup could not save your previous shell. Your shell selection was kept.', mbError, MB_OK, IDOK);
    end;
    // If the shell was closed during the upgrade, or StarDesktop is the registered shell,
    // relaunch the new version automatically so the user is never left shell-less. If it was
    // not running and is not the shell, respect that and do not force-launch.
    if ShellWasRunning or RegisteredAsShell then
      Exec(ExpandConstant('{app}\{#AppExe}'), '', '', SW_SHOWNORMAL, ewNoWait, ResCode);
  end;
end;

{ If StarDesktop is registered as the Windows shell, the machine would show a black screen after it is removed: put Explorer back first. }
procedure RestoreExplorerShell;
var
  v: String;
  previous: String;
  root: Integer;
begin
  if RegQueryStringValue(HKCU, WinlogonKey, 'Shell', v) then
    if IsStarDesktopShell(v) then
    begin
      if RegQueryStringValue(HKCU, AppKey, 'PrevShell', previous) and (previous <> '') and
         not IsStarDesktopShell(previous) then
        RegWriteStringValue(HKCU, WinlogonKey, 'Shell', previous)
      else
        RegDeleteValue(HKCU, WinlogonKey, 'Shell');
    end;
  if IsWin64 then root := HKLM64 else root := HKLM;
  if RegQueryStringValue(root, WinlogonKey, 'Shell', v) then
    if IsStarDesktopShell(v) then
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
