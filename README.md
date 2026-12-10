# RestReminder · 休息提醒器

一个常驻 Windows 系统托盘的小工具，把久坐提醒、音乐播放、视频播放、密码库、文件备份放在同一个入口。
不要账号，没有统计上报；数据都留在本机，只有两处会走网络——检查更新（可关闭），以及你自己指定的备份仓库（本地磁盘或局域网共享）。

[![License: GPL-3.0](https://img.shields.io/badge/license-GPL--3.0-blue.svg)](LICENSE)

## 功能

| 模块 | 说明 |
| --- | --- |
| 定时休息提醒 | 默认每 60 分钟弹出提醒窗口，间隔与休息时长可调；设置里实时显示下次休息倒计时，可暂停 / 开始、重置计时；连续 N 分钟无人操作自动暂停，有操作后自动恢复 |
| 休息背景 | 可在设置里指定一个图片目录（png / jpg / jpeg / bmp / gif），每次休息随机取一张；目录留空则用内置图 |
| 退出全屏提醒 | 强制结束休息的快捷键可自定义（默认 `Ctrl+Alt+Shift+Del`）；设置时校验必须带修饰键，并试注册检测是否被占用 |
| 音乐播放器 | 基于 Qt Multimedia，播放列表、播放模式（顺序 / 循环 / 单曲 / 随机）持久化，支持全局多媒体键 |
| 视频播放器 | 基于 libmpv，GPU 硬解（`hwdec=auto-safe`），支持音轨切换、变速、音量调节 |
| 密码库 | AES-256-GCM 加密存储，Argon2id 派生密钥（t=3, m=64 MiB, p=1），支持 TOTP 动态码、分类、CSV 导出 |
| 备份与恢复 | 内置 Kopia 内核（`kopia.exe`），把指定目录增量备份到你指定的仓库（本地磁盘或局域网共享），支持快照列表、整目录恢复、进快照逐项挑文件恢复、按目录设排除规则与保留份数、查看备份/恢复进度 |
| 托盘常驻 | 右键托盘菜单直达各模块；菜单里哪些入口显示可在设置 →「托盘菜单」勾选，保存后立即生效，"设置""关于""退出"始终保留；开机自启可在设置里开关 |
| 自动更新 | 可选。配置更新地址后启动静默检查新版本，托盘菜单也能手动检查；下载完成校验 SHA256，再静默安装并重启 |
| 窗口记忆 | 每个窗口自动记住上次拖动后的位置与大小 |

## 界面

备份与恢复：左边挑目录、右边看它的历史快照，挑一条就能整条恢复，或者进去只捡回几个文件。

![备份与恢复](docs/新界面-备份与恢复.png)

排除规则：写法与 `.gitignore` 一致，按备份源分别生效，附带四个常用预设和「预估大小」。

![排除规则](docs/新界面-规则.png)

逐项勾选：勾上=备份，取消=不扫描也不上传；可以一层层进子目录继续勾。

![勾选要备份的内容](docs/新界面-勾选.png)

## 系统要求

- Windows 10 / 11，x64
- 不需要单独安装 Qt、VC++ 运行库、Vulkan 运行时（发行包已内置）
- 磁盘空间：安装后约 250 MB（`libmpv-2.dll` 120 MB + `kopia.exe` 59 MB 占了大头）

## 下载

发行包见本仓库的 [Releases](../../releases) 页面。

国内访问 GitHub 慢或打不开时，用项目自建的分发地址（与 GitHub 上的安装包内容一致）：

- 最新安装包：<http://8.163.42.23:8090/RestReminder-latest-win64-setup.exe>
- 更新清单：<http://8.163.42.23:8090/version.json>

程序默认就从该地址检查更新；如果你自己搭了镜像，可在注册表 `HKCU\Software\MyCompany\RestReminderApp` 下新建字符串值 `updateUrl` 指向你的 `version.json` 目录。

**安装版**（推荐）：下载 `RestReminder-<版本>-win64-setup.exe` 双击安装。装在当前用户目录 `%LOCALAPPDATA%\Programs\RestReminder`，不请求管理员权限；卸载走"设置 → 应用"，会自动清掉注册表里的自启项与设置项。

**绿色版**：解压后直接运行 `RestReminder.exe`，程序常驻托盘，不弹主窗口。

## 从源码构建

见 [docs/BUILD.md](docs/BUILD.md)。简要说明：需要 VS2022 + Qt 5.12.12 (msvc2017_64)；`libmpv-2.dll`（120 MB）和 `kopia.exe`（59 MB）因为体积原因不入库，需自行下载放到 `ThirdParty\mpv\` 与 `ThirdParty\kopia\`。

## 数据与隐私

- **不采集、不上报**：没有账号体系，没有统计与崩溃上报，不访问任何第三方服务器。
- 会主动联网的只有两种情况：一是检查自动更新（可在设置里关掉，或把更新地址清空）；二是备份/恢复时连接你自己填的仓库——仓库填本地路径时完全不联网。

| 数据 | 位置 |
| --- | --- |
| 设置 | 注册表 `HKCU\Software\MyCompany\RestReminderApp`（`QSettings` 默认存储） |
| 密码库 | 默认 `%APPDATA%\Rest Reminder\vault.dat`，可在设置里改到其他盘（路径记在注册表 `vaultPath`）；每次保存前自动生成同目录的 `vault.dat.bak` |
| 密码库路径指针 | `%APPDATA%\Rest Reminder\vault_path.txt`，记录自定义密码库位置；设置被清掉时程序靠它找回原库 |
| 播放列表 | `%APPDATA%\Rest Reminder\music_playlists.json` |
| 最近播放 | `%APPDATA%\Rest Reminder\music_recent.json` |
| 音乐扫描缓存 | `%LOCALAPPDATA%\Rest Reminder\music_scan_cache.json` |
| 备份仓库位置与密码 | 注册表 `HKCU\Software\MyCompany\RestReminderApp`（密码只保存在本机，用于自动重连） |
| 备份数据本身 | 你自己指定的仓库目录（本地磁盘或局域网共享），不在程序安装目录内，卸载不会删除 |

- **主密码不可恢复**：主密码经 Argon2id 派生密钥，忘记主密码则 `vault.dat` 无法解密。请定期自行备份该文件。
- **卸载**：安装版直接走"设置 → 应用"卸载。卸载程序会把程序目录整个删掉、移除开机自启项，然后询问是否清理播放列表与缓存。
  **密码库不会被卸载程序删除**：`vault.dat`、`vault.dat.bak` 以及你放在自定义位置（比如 `D:\...\vault.dat`）的库都原样保留，界面设置和密码库路径也保留，重装后直接接着用。
  绿色版删掉程序目录后，需要手动清理 `%APPDATA%\Rest Reminder`、`%LOCALAPPDATA%\Rest Reminder` 和注册表 `HKCU\Software\MyCompany\RestReminderApp`、`HKCU\Software\Microsoft\Windows\CurrentVersion\Run` 下的 `RestReminder`——手动删除前请先备份 `vault.dat`。

## 已知问题

1. **杀毒软件可能误报** `Behavior:Win32/Persistence.A!ml`。程序会写入开机自启注册表项（可在设置里关闭）、隐藏窗口常驻托盘；媒体键优先用系统级 `RegisterHotKey`，只有在按键被其他程序占用时才启用全局低级键盘钩子（也可设环境变量 `RESTREMINDER_FORCE_KEYHOOK=1` 强制使用）。这些行为与某些恶意软件的持久化手法相似，容易被启发式规则命中。如果你确认版本来自本仓库，可在 Windows 安全中心的"保护历史记录"里选择允许，或把程序目录加入排除项。
2. **仅支持 x64**，没有 32 位与 ARM64 构建。
3. **发行包体积较大**：`libmpv-2.dll` 约 120 MB、`kopia.exe` 约 59 MB，安装包接近 120 MB。计划后续把视频组件与备份内核拆成可选下载。
4. **备份仓库密码同样不可恢复**：仓库密码用于解密备份内容，忘了就打不开自己之前的快照。请在创建仓库时自行记牢，并单独保存一份。

## 授权

本项目以 **GNU General Public License v3.0** 发布，全文见 [LICENSE](LICENSE)。

之所以选择 GPL-3.0 而非 MIT / Apache 这类宽松许可：本程序动态链接了以 `GPL-2.0-or-later` 分发的 libmpv，作为衍生作品整体必须按 GPL 兼容的许可发布。

你可以自由使用、修改、再分发，包括商业用途；但再分发（含修改后的版本）必须同样以 GPL-3.0 开放源代码，并保留版权声明与免责声明。

第三方组件、版本与合规说明见 [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md)。

## 免责声明

密码库涉及你的账号凭据。请务必自行备份 `vault.dat` 并牢记主密码。作者不对数据丢失、泄露、或硬件故障造成的任何损失承担责任。使用本软件即表示你已理解并接受这一点。

## 参与贡献

Issue 和 Pull Request 都欢迎。提交代码即表示你同意该部分代码以 GPL-3.0 授权。

---

## English

RestReminder is a Windows tray utility that combines a periodic break reminder, a music player, a libmpv-based video player, and a local-only encrypted password vault. No cloud, no telemetry, no network requests.

Licensed under **GPL-3.0** — required because the app dynamically links libmpv, which is distributed under GPL-2.0-or-later.

Build instructions: [docs/BUILD.md](docs/BUILD.md). Tested on Windows 10/11 x64 with MSVC 2022 (v143) and Qt 5.12.12.
