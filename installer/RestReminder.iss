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
#define MyAppVersion "1.2.1"
#define MyAppVersion4 "1.2.1.0"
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
; 许可证与第三方声明：GPL-3.0 与 kopia.exe 的 Apache-2.0 都要求随二进制一起分发
Source: "..\LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\THIRD-PARTY-NOTICES.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\licenses\*"; DestDir: "{app}\licenses"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "运行 RestReminder"; Flags: nowait

[UninstallDelete]
; 程序目录整个清掉：除了安装进去的文件，还包括程序自己写进来的东西，
; 以及用户把绿色版覆盖安装到同一目录时留下的旧文件。
Type: filesandordirs; Name: "{app}"
; 自动更新下载的安装包缓存（纯缓存，没有用户价值，每次都是整个 exe）
Type: filesandordirs; Name: "{localappdata}\Rest Reminder\updates"

[Code]

{ 卸载收尾：清程序自写的注册表项 + 清理可再生数据，密码库一律不动 }

procedure DeleteDataFile(const FileName: String);
begin
  if FileExists(FileName) then
    DeleteFile(FileName);
end;

{ 只在目录已经空了才删除：里面还有文件（例如密码库）就原样保留 }
procedure RemoveDirIfEmpty(const Dir: String);
begin
  if DirExists(Dir) then
    RemoveDir(Dir);
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  DataDir, LocalDir, AskText, KeepText: String;
begin
  if CurUninstallStep <> usPostUninstall then
    Exit;

  { 开机自启项是程序运行后写进去的，安装包里没有对应条目，这里显式删除 }
  RegDeleteValue(HKEY_CURRENT_USER,
    'Software\Microsoft\Windows\CurrentVersion\Run', 'RestReminder');

  { ================= 硬规则 =================
    1. 卸载绝不删除任何 vault 文件：vault.dat、vault.dat.bak、
       以及用户放在自定义位置的密码库，全部原样保留。
    2. 卸载绝不删除 QSettings（HKCU\Software\MyCompany\RestReminderApp），
       因为里面存着自定义密码库路径 vaultPath。曾经无条件删掉这个键，
       重装后程序回退到默认空库，用户会以为密码全丢了。
    3. 只清可再生的数据：播放列表、最近播放、扫描缓存、更新下载缓存。
    ========================================= }

  DataDir := ExpandConstant('{userappdata}\Rest Reminder');
  LocalDir := ExpandConstant('{localappdata}\Rest Reminder');
  if not (DirExists(DataDir) or DirExists(LocalDir)) then
    Exit;

  { 静默卸载（/SILENT 或 /VERYSILENT）不弹窗，什么数据都不清 }
  if UninstallSilent() then
    Exit;

  AskText := '是否清理本机上的播放列表、最近播放和音乐扫描缓存？' + #13#10 + #13#10
    + '密码库一律不会被删除：vault.dat、vault.dat.bak 以及放在自定义位置的库都会原样保留。' + #13#10
    + '界面设置和密码库路径也会保留，重新安装后可以接着用。' + #13#10 + #13#10
    + '选「否」则这些文件也全部保留，程序目录照样会清理干净。';

  if MsgBox(AskText, mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
  begin
    DeleteDataFile(DataDir + '\music_playlists.json');
    DeleteDataFile(DataDir + '\music_recent.json');
    DeleteDataFile(LocalDir + '\music_scan_cache.json');
    DelTree(LocalDir + '\updates', True, True, True);
    { 目录里还剩密码库等文件时 RemoveDir 会失败，正好保留 }
    RemoveDirIfEmpty(DataDir);
    RemoveDirIfEmpty(LocalDir);
  end
  else
  begin
    KeepText := '没有删除任何数据，程序目录已经清理干净。' + #13#10 + #13#10
      + '保留的位置：' + #13#10;
    if DirExists(DataDir) then
      KeepText := KeepText + '  ' + DataDir + #13#10;
    if DirExists(LocalDir) then
      KeepText := KeepText + '  ' + LocalDir + #13#10;
    KeepText := KeepText + #13#10 + '密码库在设置里显示的路径上（默认是上面第一个目录里的 vault.dat）。';
    MsgBox(KeepText, mbInformation, MB_OK);
  end;
end;
