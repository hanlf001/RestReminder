; ============================================================
; RestReminder 安装包脚本（Inno Setup 6）
;
; 用法一（推荐）：powershell -ExecutionPolicy Bypass -File installer\build-release.ps1
; 用法二（只打包）：ISCC.exe installer\RestReminder.iss
;
; 注意：MyAppVersion 必须与 RestReminder\version.h 里的 APP_VERSION_STR 保持一致。
; 装的是用户级目录（%LOCALAPPDATA%\Programs），不需要管理员权限，也不弹 UAC。
; ============================================================

#define MyAppName "RestReminder"
#define MyAppVersion "1.0.0"
#define MyAppVersion4 "1.0.0.0"
#define MyAppPublisher "hank"
#define MyAppExeName "RestReminder.exe"
#define StageDir "..\dist\stage"

; 想临时换压缩级别（例如快速验证）可传：ISCC /DMyCompression=lzma2/fast
#ifndef MyCompression
  #define MyCompression "lzma2/max"
#endif

[Setup]
AppId={{B7E4C2A1-9F3D-4A6E-8C51-2D7F0E9A4B33}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppCopyright=Copyright (C) 2026 hank
DefaultDirName={localappdata}\Programs\RestReminder
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
OutputDir=..\dist
OutputBaseFilename=RestReminder-{#MyAppVersion}-win64-setup
Compression={#MyCompression}
SolidCompression=yes
WizardStyle=modern
LicenseFile=..\LICENSE
SetupIconFile=..\RestReminder\Resources\icon.ico
UninstallDisplayIcon={app}\{#MyAppExeName}
UninstallDisplayName={#MyAppName} {#MyAppVersion}
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
CloseApplications=yes
RestartApplications=no
VersionInfoVersion={#MyAppVersion4}
VersionInfoCompany={#MyAppPublisher}
VersionInfoDescription={#MyAppName} 安装程序
VersionInfoProductName={#MyAppName}
VersionInfoProductVersion={#MyAppVersion4}

[Languages]
Name: "chinesesimplified"; MessagesFile: "{#SourcePath}\Languages\ChineseSimplified.isl"

[Tasks]
Name: "desktopicon"; Description: "创建桌面快捷方式"; GroupDescription: "附加任务："

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "运行 RestReminder"; Flags: nowait

[Code]

{ 卸载收尾：清掉程序自己写的注册表项，并按用户意愿处理数据目录 }
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  DataDir, LocalDir, AskText: String;
begin
  if CurUninstallStep <> usPostUninstall then
    Exit;

  { 开机自启项是程序运行后写进去的，安装包里没有对应条目，这里显式删除 }
  RegDeleteValue(HKEY_CURRENT_USER,
    'Software\Microsoft\Windows\CurrentVersion\Run', 'RestReminder');

  { QSettings 的组织名/应用名，与程序里 QSettings("MyCompany", "RestReminderApp") 对应 }
  RegDeleteKeyIncludingSubkeys(HKEY_CURRENT_USER,
    'Software\MyCompany\RestReminderApp');

  DataDir := ExpandConstant('{userappdata}\Rest Reminder');
  LocalDir := ExpandConstant('{localappdata}\Rest Reminder');
  if not (DirExists(DataDir) or DirExists(LocalDir)) then
    Exit;

  { 静默卸载（/SILENT 或 /VERYSILENT）不弹窗，也绝不删用户数据 }
  if UninstallSilent() then
    Exit;

  AskText := '是否同时删除本机上的用户数据？' + #13#10 + #13#10
    + '包括：设置、播放列表、最近播放、音乐扫描缓存，以及密码库 vault.dat（如果有）。' + #13#10
    + '密码库删除后无法恢复，除非你自己备份过。' + #13#10 + #13#10
    + '建议先选「否」，备份好密码库之后再手动删除。';

  if MsgBox(AskText, mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
  begin
    DelTree(DataDir, True, True, True);
    DelTree(LocalDir, True, True, True);
  end;
end;
