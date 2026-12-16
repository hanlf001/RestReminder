# 构建与打包

## 1. 环境要求

| 项目 | 版本 |
| --- | --- |
| 操作系统 | Windows 10 / 11 x64 |
| 编译器 | Visual Studio 2022，安装"使用 C++ 的桌面开发"工作负载（MSVC v143 + Windows SDK 10.0） |
| Qt | 5.12.12，`msvc2017_64` 组件 |
| 扩展 | Qt VS Tools（Visual Studio 的 Qt 插件） |

Qt 5.12.12 需要注册 Qt 账号后在 <https://download.qt.io/archive/qt/5.12/5.12.12/> 下载在线安装器，勾选 `MSVC 2017 64-bit` 组件。

## 2. 仓库结构

```
RestReminder/
├─ RestReminder.sln                  解决方案
├─ RestReminder/                     VS 工程与源码
│  ├─ *.cpp / *.h
│  ├─ RestReminder.ui / .qrc / .rc
│  └─ Resources/                     图标与背景图
├─ ThirdParty/
│  ├─ argon2/                        Argon2 源码子集（随仓库提供）
│  ├─ kopia/
│  │  └─ kopia.exe                   ★ 不入库，需自行下载（约 59 MB）
│  └─ mpv/
│     ├─ include/mpv/                libmpv 头文件（随仓库提供）
│     ├─ lib/mpv.lib                 libmpv 导入库（随仓库提供，13 KB）
│     ├─ mpv.def                     导出符号表
│     └─ libmpv-2.dll                ★ 不入库，需自行下载（约 120 MB）
├─ docs/
└─ licenses/
```

## 3. 获取 libmpv-2.dll

`libmpv-2.dll` 体积过大，不放进 Git 仓库。需要时：

1. 打开 <https://sourceforge.net/projects/mpv-player-windows/files/libmpv/>，选择 `x86_64` 目录下的 `mpv-dev-*.7z`（最新版即可）。
2. 解压后取出 `libmpv-2.dll`。
3. 放到编译输出目录，与 `RestReminder.exe` 同级（例如 `x64\Release\`）。

> 只取这个 DLL 就够了。`mpv-dev` 压缩包里的头文件与 `.lib` 仓库里已经有，不要覆盖。

## 3b. 获取 kopia.exe

备份与恢复功能靠 `kopia.exe` 这个独立子进程干活，它同样因为体积原因（59 MB）不放进仓库。

1. 打开 <https://github.com/kopia/kopia/releases>，下载对应版本（当前发行版用的是 `0.23.1`）的 `kopia-<版本>-windows-x64.zip`。
2. 解压，取出里面的 `kopia.exe`。
3. 放到 `ThirdParty\kopia\kopia.exe`。

`build-release.ps1` 只从这里取，找不到就直接报错退出。脚本和程序里都不写死本机路径，工程放在哪个目录都行。

不打包、直接跑编译产物也不用另外拷贝。程序找 `kopia.exe` 的顺序是：

1. `RestReminder.exe` 同目录（安装包的布局）；
2. 从 exe 所在目录逐级往上找 `ThirdParty\kopia\kopia.exe`（源码树的布局，`x64\Release` 往上两层就是工程根）。

所以从 Visual Studio 编译完直接运行就能用。只有 exe 目录和 `ThirdParty\kopia` 两处都没有时，「备份与恢复」才会提示找不到备份组件。

## 4. 配置 Qt 版本名（重要）

工程文件里写死了 Qt 安装名，和本地 Qt VS Tools 注册的名字必须一致，否则编译会找不到 Qt：

- `Release|x64` 与 `Debug|x64` 都使用 `5.12.12_msvc2017_64`

打开 `RestReminder/RestReminder.vcxproj`，把两处 `<QtInstall>` 改成你本机 Qt VS Tools 里显示的版本名（菜单 `Qt VS Tools → Qt Versions` 可查看）。

改完第一次编译若报 `C1083: 无法打开包括文件 “QWidget”`，是 QtMsBuild 缓存了旧的版本名，再编译一次即可。

## 5. 编译

用 VS2022 打开 `RestReminder.sln`，选 `Release | x64`，生成。

产物在 `x64\Release\RestReminder.exe`。

第三方依赖已全部在工程里配置好：

- 头文件：`..\ThirdParty\mpv\include`、`..\ThirdParty\argon2\include`、`..\ThirdParty\argon2\src`
- 库目录：`..\ThirdParty\mpv\lib`
- 链接：`mpv.lib`、`bcrypt.lib`、`wtsapi32.lib`、`shell32.lib`、`winhttp.lib`、`mpr.lib`（远程开关机的 `WNetAddConnection2`）、`crypt32.lib`（DPAPI 加密密码）、`advapi32.lib`（远程关机与登录令牌）
- 预处理器：`ARGON2_NO_THREADS`、`_CRT_SECURE_NO_WARNINGS`

## 6. 打包发行版

### 一键打包（推荐）

```powershell
powershell -ExecutionPolicy Bypass -File installer\build-release.ps1
```

脚本会做：编译 Release|x64 到 `dist\stage` → `windeployqt` → 补 MSVC 运行库 → 补 `libmpv-2.dll` / `vulkan-1.dll` / `kopia.exe` → Inno Setup 打包，产物 `dist\RestReminder-<版本>-win64-setup.exe`（约 120 MB）。

需要先装 [Inno Setup 6](https://jrsoftware.org/isdl.php)（默认路径 `C:\Program Files (x86)\Inno Setup 6`）。验证流程时可以加 `-Compression lzma2/fast` 少等压缩时间。

发布流程、`version.json` 与自动更新的说明见 [RELEASE.md](RELEASE.md)。

### 手工打包

```powershell
# 1) 用 windeployqt 收集 Qt 依赖（把路径换成你的 Qt 安装目录；以下命令都在工程根目录执行，用相对路径）
& "C:\Qt\5.12.12\msvc2017_64\bin\windeployqt.exe" `
    --release --no-translations --no-quick-import `
    ".\x64\Release\RestReminder.exe"

# 2) 手工补齐 windeployqt 不处理的依赖
$out = ".\x64\Release"
Copy-Item -LiteralPath ".\ThirdParty\mpv\libmpv-2.dll" -Destination $out
Copy-Item -LiteralPath ".\ThirdParty\kopia\kopia.exe" -Destination $out   # 备份内核
Copy-Item -LiteralPath "C:\Windows\System32\vulkan-1.dll" -Destination $out      # 从系统取正式版，别用 Qt 自带的 dev build
Copy-Item -LiteralPath "C:\Qt\5.12.12\msvc2017_64\bin\D3Dcompiler_47.dll" -Destination $out
```

**windeployqt 只处理 Qt 自己的库**，`libmpv-2.dll`、`vulkan-1.dll`、`D3Dcompiler_47.dll`、`kopia.exe` 必须手工补，否则在别人的机器上会直接报"找不到 xxx.dll"且程序起不来（`libmpv-2.dll` 是隐式链接，缺了进程都无法启动）。少了 `kopia.exe` 程序还能开，但点「备份与恢复」会提示找不到备份组件。

MSVC 运行库必须 app-local 部署：`windeployqt --compiler-runtime` 在普通 PowerShell 里拿不到 `VCINSTALLDIR`，会静默跳过，需要从 `VC\Redist\MSVC\<版本>\x64\Microsoft.VC143.CRT` 手工拷 `msvcp140*.dll`、`vcruntime140.dll`、`vcruntime140_1.dll` 等。`build-release.ps1` 已经处理了这一步。

## 7. 验证打包结果

1. 把整个输出目录**复制到一个全新的临时路径**再启动，不要在编译输出目录里测——那里依赖齐全，会掩盖缺失。
2. 逐个二进制审计导入表，找出既不在包内、也不在 `System32` 的 DLL：

```powershell
$dumpbin = "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Tools\MSVC\<版本号>\bin\HostX64\x64\dumpbin.exe"
$dir = "D:\dist\RestReminder"
$present = @{}
Get-ChildItem -LiteralPath $dir -Recurse -Include *.exe,*.dll | ForEach-Object { $present[$_.Name.ToLower()] = $true }
foreach ($b in Get-ChildItem -LiteralPath $dir -Recurse -Include *.exe,*.dll) {
  & $dumpbin /dependents $b.FullName | Where-Object { $_ -match '^[\s]+([A-Za-z0-9_.-]+\.dll)' } | ForEach-Object {
    $dep = $matches[1]
    if ($dep -like 'api-ms-win-*') { return }                                  # API Set 虚拟 DLL，误报
    if ($present[$dep.ToLower()]) { return }
    if (Test-Path -LiteralPath (Join-Path 'C:\Windows\System32' $dep)) { return }
    "$($b.Name) 缺少 $dep"
  }
}
```

3. 三份空结果才算干净。

## 8. 常见问题

**启动即退出，无任何窗口**
先确认 `libmpv-2.dll` 在 exe 同级目录。缺失时进程加载阶段就失败。

**`vulkan-1.dll` 版本不匹配**
不要用 `C:\Qt\...\bin` 里那个（可能是 `Vulkan Loader - Dev Build`），从 `C:\Windows\System32` 取。

**编译报 `QtMsBuild: could not locate qt.targets`**
Qt VS Tools 没装或 Qt 版本名对不上，见第 4 节。
