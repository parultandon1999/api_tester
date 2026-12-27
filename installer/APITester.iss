; API Tester (C++ / Qt 6) — Full Modern Branded Windows x64 Installer (Inno Setup 6.7+)
; Build: ISCC.exe "d:\repair_apps\api_tester\cpp\installer\APITester.iss"

#define MyAppName      "API Tester"
#define MyAppVersion   "4.0.0"
#define MyAppPublisher "API Tester"
#define MyAppExeName   "APITester.exe"
#define MyAppId        "{{9D4B6C2A-8F13-4E7B-B102-3A5D7E9C4F01}"
#define MyAppAumid     "APITester.Desktop.Cpp"
#define WV2ClientId    "{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}"
#define WV2SetupExe    "MicrosoftEdgeWebview2Setup.exe"
#define WV2DownloadUrl "https://go.microsoft.com/fwlink/p/?LinkId=2124703"

[Setup]
AppId={#MyAppId}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
DisableWelcomePage=no
DisableProgramGroupPage=yes
DisableReadyPage=no
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
OutputDir=.
OutputBaseFilename=API-Tester-Setup-4.0
SetupIconFile=..\src\resources\app.ico
UninstallDisplayIcon={app}\{#MyAppExeName}
UninstallDisplayName={#MyAppName} {#MyAppVersion}
; Modern adaptive Windows 11 Light/Dark Fluent styling (NO stock Win32 classic gray boxes)
WizardStyle=modern dynamic polar
WizardSizePercent=115,112
WizardBackColor=#f6f7fb
WizardBackColorDynamicDark=#14151c
WizardImageFile=assets\wizard_sidebar.bmp
WizardImageFileDynamicDark=assets\wizard_sidebar.bmp
WizardSmallImageFile=assets\wizard_header.bmp
WizardSmallImageFileDynamicDark=assets\wizard_header_dark.bmp
WizardImageStretch=yes
WizardImageBackColor=$2A170F
WizardSmallImageBackColor=$FBF7F6
LicenseFile=LICENSE.txt
InfoBeforeFile=INFO_BEFORE.txt
InfoAfterFile=INFO_AFTER.txt
Compression=lzma2/max
SolidCompression=yes
CloseApplications=yes
RestartApplications=no
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=dialog
VersionInfoVersion={#MyAppVersion}.0
VersionInfoProductName={#MyAppName}
VersionInfoDescription={#MyAppName} 4.0 Setup

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Messages]
WelcomeLabel1=Welcome to [name]
WelcomeLabel2=This wizard installs [name/ver], a fast native C++ / Qt 6 desktop client for testing REST, GraphQL, SSE, WebSocket, and Socket.IO APIs.%n%nIt is completely self-contained (no GCC, Qt, Python, or Visual C++ Redistributable required).
FinishedHeadingLabel=API Tester is ready!
FinishedLabelNoIcons=Setup has finished installing [name] on your computer.
FinishedLabel=Setup has finished installing [name] on your computer. You can launch it anytime from the Start Menu or Desktop shortcut.

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"
Name: "installwv2"; Description: "Download && install Microsoft Edge WebView2 Runtime (required for Web Runner)"; GroupDescription: "Optional runtime component:"; Check: NeedWebView2
Name: "addtopath"; Description: "Add API Tester to system PATH (for running collections from terminal)"; GroupDescription: "Developer options:"; Flags: unchecked

[Files]
; Keep Qt6Qml.dll (required by APITester.exe for QJSEngine!).
; Exclude ONLY proven-unused Qt6QmlMeta/Models/WorkerScript, Qt6Quick*, and qmltooling debug plugins (~11 MB saved).
Source: "..\dist\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs; Excludes: "qml\*,qmltooling\*,Qt6QmlMeta.dll,Qt6QmlModels.dll,Qt6QmlWorkerScript.dll,Qt6Quick.dll,Qt6Quick3DUtils.dll"

[Icons]
Name: "{autoprograms}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; AppUserModelID: "{#MyAppAumid}"; IconFilename: "{app}\{#MyAppExeName}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon; IconFilename: "{app}\{#MyAppExeName}"

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "Launch {#MyAppName} now"; Flags: nowait postinstall skipifsilent

[Code]
const
  WM_SETTINGCHANGE = $001A;
  SMTO_ABORTIFHUNG = $0002;
  WV2_KEY_WOW64    = 'SOFTWARE\WOW6432Node\Microsoft\EdgeUpdate\Clients\{#WV2ClientId}';
  WV2_KEY_NATIVE   = 'SOFTWARE\Microsoft\EdgeUpdate\Clients\{#WV2ClientId}';
  ENV_KEY_SYSTEM   = 'SYSTEM\CurrentControlSet\Control\Session Manager\Environment';
  ENV_KEY_USER     = 'Environment';

var
  DownloadPage: TDownloadWizardPage;
  WV2Downloaded: Boolean;

function SendMessageTimeout(hWnd: HWND; Msg: UINT; wParam: Longint; lParam: string;
  fuFlags, uTimeout: UINT; var lpdwResult: DWORD): Longint;
  external 'SendMessageTimeoutW@user32.dll stdcall';

function HasValidVersion(const RootKey: Integer; const SubKey: string): Boolean;
var
  Ver: string;
begin
  Result := False;
  if RegQueryStringValue(RootKey, SubKey, 'pv', Ver) then
  begin
    Ver := Trim(Ver);
    Result := (Ver <> '') and (Ver <> '0.0.0.0');
  end;
end;

function IsWebView2Installed(): Boolean;
begin
  Result :=
    HasValidVersion(HKLM64, WV2_KEY_WOW64) or
    HasValidVersion(HKLM64, WV2_KEY_NATIVE) or
    HasValidVersion(HKLM32, WV2_KEY_NATIVE) or
    HasValidVersion(HKCU,   WV2_KEY_NATIVE);
end;

function NeedWebView2(): Boolean;
begin
  Result := not IsWebView2Installed();
end;

function OnDownloadProgress(const Url, FileName: string; const Progress, ProgressMax: Int64): Boolean;
begin
  if ProgressMax > 0 then
    Log(Format('WebView2 download: %d / %d bytes', [Progress, ProgressMax]));
  Result := True;
end;

procedure InitializeWizard();
begin
  WV2Downloaded := False;
  DownloadPage := CreateDownloadPage(
    'Downloading WebView2 Runtime',
    'Please wait while Setup downloads the official Microsoft Edge WebView2 bootstrapper (~2 MB) for the built-in Web Runner.',
    @OnDownloadProgress);
end;

function UpdateReadyMemo(Space, NewLine, MemoUserInfoInfo, MemoDirInfo, MemoTypeInfo,
  MemoComponentsInfo, MemoGroupInfo, MemoTasksInfo: string): string;
var
  S: string;
begin
  S := '';
  if MemoDirInfo <> '' then
    S := S + MemoDirInfo + NewLine + NewLine;
  if MemoGroupInfo <> '' then
    S := S + MemoGroupInfo + NewLine + NewLine;
  if MemoTasksInfo <> '' then
    S := S + MemoTasksInfo + NewLine + NewLine;

  S := S + 'Runtime check:' + NewLine;
  S := S + Space + 'App bundle: All required standalone files included (no external Qt/GCC/VC++ needed).' + NewLine;
  if IsWebView2Installed() then
    S := S + Space + 'WebView2 Runtime: Already installed — ready for Web Runner.'
  else if WizardIsTaskSelected('installwv2') then
    S := S + Space + 'WebView2 Runtime: Missing — Setup will download (~2 MB) with live progress and open the visible Microsoft installer.'
  else
    S := S + Space + 'WebView2 Runtime: Missing — skipped (all features except Web Runner will still work).';

  Result := S;
end;

function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := True;
  if (CurPageID = wpReady) and NeedWebView2() and WizardIsTaskSelected('installwv2') then
  begin
    DownloadPage.Clear;
    DownloadPage.Add('{#WV2DownloadUrl}', '{#WV2SetupExe}', '');
    DownloadPage.Show;
    try
      try
        DownloadPage.Download;
        WV2Downloaded := FileExists(ExpandConstant('{tmp}\{#WV2SetupExe}'));
      except
        if DownloadPage.AbortedByUser then
        begin
          MsgBox(
            'WebView2 download was cancelled. API Tester will continue installing normally ' +
            '(you can install Microsoft Edge WebView2 Runtime later to enable Web Runner).',
            mbInformation, MB_OK);
        end
        else
        begin
          MsgBox(
            'Could not download Microsoft Edge WebView2 Runtime:' + #13#10 + #13#10 +
            AddPeriod(GetExceptionMessage) + #13#10 + #13#10 +
            'API Tester will continue installing normally (Web Runner requires WebView2).',
            mbInformation, MB_OK);
        end;
        WV2Downloaded := False;
      end;
    finally
      DownloadPage.Hide;
    end;
  end;
end;

procedure BroadcastEnvChange();
var
  Dummy: DWORD;
begin
  SendMessageTimeout(HWND_BROADCAST, WM_SETTINGCHANGE, 0, 'Environment',
    SMTO_ABORTIFHUNG, 5000, Dummy);
end;

function NormalizePathEntry(const P: string): string;
begin
  Result := RemoveBackslashUnlessRoot(Trim(P));
end;

function PathContainsDir(const PathVal, Dir: string): Boolean;
var
  NormDir, Remaining, Entry: string;
  SepPos: Integer;
begin
  Result := False;
  NormDir := Uppercase(NormalizePathEntry(Dir));
  Remaining := PathVal;
  while Remaining <> '' do
  begin
    SepPos := Pos(';', Remaining);
    if SepPos > 0 then
    begin
      Entry := Copy(Remaining, 1, SepPos - 1);
      Delete(Remaining, 1, SepPos);
    end
    else
    begin
      Entry := Remaining;
      Remaining := '';
    end;
    if Uppercase(NormalizePathEntry(Entry)) = NormDir then
    begin
      Result := True;
      Exit;
    end;
  end;
end;

procedure AddDirToPath(const Dir: string);
var
  RootKey: Integer;
  SubKey, CurPath, NewPath: string;
begin
  if IsAdminInstallMode then
  begin
    RootKey := HKLM;
    SubKey := ENV_KEY_SYSTEM;
  end
  else
  begin
    RootKey := HKCU;
    SubKey := ENV_KEY_USER;
  end;

  CurPath := '';
  RegQueryStringValue(RootKey, SubKey, 'Path', CurPath);
  if PathContainsDir(CurPath, Dir) then
    Exit;

  if (CurPath <> '') and (CurPath[Length(CurPath)] <> ';') then
    NewPath := CurPath + ';' + Dir
  else
    NewPath := CurPath + Dir;

  if RegWriteExpandStringValue(RootKey, SubKey, 'Path', NewPath) then
    BroadcastEnvChange();
end;

procedure RemoveDirFromPath(const Dir: string);
var
  RootKey: Integer;
  SubKey, CurPath, Remaining, Entry, NewPath, NormDir: string;
  SepPos: Integer;
  Changed: Boolean;
begin
  if IsAdminInstallMode then
  begin
    RootKey := HKLM;
    SubKey := ENV_KEY_SYSTEM;
  end
  else
  begin
    RootKey := HKCU;
    SubKey := ENV_KEY_USER;
  end;

  if not RegQueryStringValue(RootKey, SubKey, 'Path', CurPath) then
    Exit;

  NormDir := Uppercase(NormalizePathEntry(Dir));
  Remaining := CurPath;
  NewPath := '';
  Changed := False;

  while Remaining <> '' do
  begin
    SepPos := Pos(';', Remaining);
    if SepPos > 0 then
    begin
      Entry := Copy(Remaining, 1, SepPos - 1);
      Delete(Remaining, 1, SepPos);
    end
    else
    begin
      Entry := Remaining;
      Remaining := '';
    end;

    if Uppercase(NormalizePathEntry(Entry)) = NormDir then
      Changed := True
    else if Trim(Entry) <> '' then
    begin
      if NewPath <> '' then
        NewPath := NewPath + ';' + Entry
      else
        NewPath := Entry;
    end;
  end;

  if Changed then
  begin
    if RegWriteExpandStringValue(RootKey, SubKey, 'Path', NewPath) then
      BroadcastEnvChange();
  end;
end;

procedure RunWebView2Visible();
var
  SetupPath: string;
  ResultCode: Integer;
begin
  if (not WV2Downloaded) or IsWebView2Installed() then
    Exit;

  SetupPath := ExpandConstant('{tmp}\{#WV2SetupExe}');
  if not FileExists(SetupPath) then
    Exit;

  // Launch VISIBLY (SW_SHOWNORMAL, NO /silent flag) so the user sees Microsoft's installer window
  if not Exec(SetupPath, '/install', '', SW_SHOWNORMAL, ewWaitUntilTerminated, ResultCode) then
  begin
    MsgBox(
      'Could not start the Microsoft Edge WebView2 installer (error ' + IntToStr(ResultCode) + ').' + #13#10 +
      'API Tester is installed; you can install WebView2 Runtime later for Web Runner.',
      mbError, MB_OK);
    Exit;
  end;

  if not IsWebView2Installed() then
  begin
    MsgBox(
      'Microsoft Edge WebView2 Runtime installation did not finish (exit code ' + IntToStr(ResultCode) + ').' + #13#10 +
      'API Tester is installed and works normally except for Web Runner.',
      mbInformation, MB_OK);
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then
  begin
    if WizardIsTaskSelected('addtopath') then
      AddDirToPath(ExpandConstant('{app}'));
    RunWebView2Visible();
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  UserDataDir: string;
begin
  if CurUninstallStep = usPostUninstall then
  begin
    RemoveDirFromPath(ExpandConstant('{app}'));
    UserDataDir := ExpandConstant('{%USERPROFILE}\.api_tester');
    if DirExists(UserDataDir) then
    begin
      if MsgBox(
           'Do you also want to delete your saved API Tester data?' + #13#10 + #13#10 +
           UserDataDir + #13#10 + #13#10 +
           '(Collections, environments, globals, cookies, settings, and Web Runner data.)',
           mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
      begin
        DelTree(UserDataDir, True, True, True);
      end;
    end;
  end;
end;
