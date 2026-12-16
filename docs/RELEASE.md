# 发布与更新

本文说明怎么把一个新版本从源码变成安装包、怎么放到服务器上、以及自动更新是怎么工作的。

## 一、发版流程

### 1. 改版本号

只改 `RestReminder/version.h` 一处：

```cpp
#define APP_VERSION_MAJOR 1
#define APP_VERSION_MINOR 0
#define APP_VERSION_PATCH 1          // 新版本改成 1
#define APP_VERSION_STR   "1.0.1"    // 必须和上面三个数字一致
#define APP_VERSION_STR4  "1.0.1.0"
```

同时把 `installer/RestReminder.iss` 里的 `MyAppVersion` / `MyAppVersion4` 改成一样的值（两处写死是刻意的：安装包脚本不依赖 ISPP 去解析 C++ 头文件）。

### 2. 一条命令打包

```powershell
powershell -ExecutionPolicy Bypass -File installer\build-release.ps1
```

它会依次做四件事：

1. MSBuild 编译 Release|x64，输出到 `dist\stage\`
2. `windeployqt` 补齐 Qt 运行库与插件
3. 补 `libmpv-2.dll`（约 120 MB）、`vulkan-1.dll` 和 `kopia.exe`（约 59 MB，备份内核）
4. Inno Setup 打包，输出 `dist\RestReminder-<版本>-win64-setup.exe`

产物体积约 120 MB（`libmpv-2.dll` 与 `kopia.exe` 占了绝大部分），上传前先确认网络能给住。

只验证流程、不想等压缩，可以加 `-Compression lzma2/fast`。

### 3. 打包后的检查

- 双击安装包，确认：中文界面、许可协议页有 GPLv3 全文、装到 `%LOCALAPPDATA%\Programs\RestReminder`、不弹 UAC
- 装完托盘出现图标，右键菜单分隔线下方是"设置 / 关于 / 退出"；打开 设置 →「软件更新」点「检查更新」，有结果提示
- 右键「备份与恢复」能正常打开，说明 `kopia.exe` 已随包装上；随便建个本地仓库跑一次小目录备份，确认能出快照
- 控制面板卸载，确认程序目录被整个删掉、`Run` 键被清掉；`HKCU\Software\MyCompany\RestReminderApp` 和两个数据目录默认**保留**，选"是"才一起删

## 二、安装包做了什么

| 项目 | 行为 |
| --- | --- |
| 安装位置 | `%LOCALAPPDATA%\Programs\RestReminder`，用户级，**不请求管理员权限** |
| 快捷方式 | 开始菜单固定创建；桌面由用户勾选 |
| 卸载 | 程序目录整个删除（含程序自己写进去的文件、绿色版覆盖安装留下的旧文件）；自动清 `HKCU\...\CurrentVersion\Run` 下的 `RestReminder` 值 |
| 设置 | `HKCU\Software\MyCompany\RestReminderApp`（`QSettings`）**永不删除**，因为里面存着用户自定义的密码库路径 `vaultPath` |
| 密码库 | **卸载绝不删除**：`vault.dat`、`vault.dat.bak`，以及用户放在自定义位置的密码库，全部原样保留（即使界面选"清理数据"也不删） |
| 可再生数据 | 播放列表 `music_playlists.json`、最近播放 `music_recent.json`、扫描缓存 `music_scan_cache.json` 先询问后清理，默认"否"；自动更新的 `updates` 下载缓存无条件清掉 |
| 静默卸载 | `/VERYSILENT` 不弹窗、什么数据都不清，只清程序目录和自启项 |
| 覆盖升级 | `CloseApplications=yes`，Setup 用 Restart Manager 关闭占用文件的进程 |

> **密码库保护规则（脚本里写死的硬约束）**：卸载流程只删除上面列出的可再生文件，删除动作一律按文件名白名单执行，不做整目录 `DelTree`；数据目录用 `RemoveDir` 收尾，目录里还有文件（例如密码库）时会失败并保留，因此 `vault.dat` 在任何路径下都不会被卸载程序删掉。
>
> 教训（1.0.0 期间踩过）：早期版本在卸载时无条件 `RegDeleteKeyIncludingSubkeys` 掉整个 `QSettings` 键，用户把密码库放到了自定义路径的话，重装后程序回退到默认空库，看起来像"密码全丢了"。现在这个键永不删除，程序还会额外写 `vault_path.txt` 指针做兜底。
>
> 实测验证：用一个数据目录指向 `Rest Reminder-TEST` 的测试构建，强制走"清理数据"分支，结果播放列表/最近播放/扫描缓存/更新包全部删除，`vault.dat`（18 B 假数据）与 `vault.dat.bak`（17 B）内容不变、原样保留。
> 密码库默认在 `%APPDATA%\Rest Reminder\vault.dat`；改过位置的，实际文件在设置里显示的路径（注册表 `vaultPath`）。卸载对话框的默认按钮是"否"。

## 三、自动更新

### 客户端行为

- 启动 15 秒后静默检查一次；没有配置更新地址就直接跳过，不联网
- 设置 →「软件更新」里的「检查更新」手动触发，任何结果都会给提示；弹窗挂在设置窗口上（设置中途关掉则改挂主窗口），检查进行中按钮禁用
- 发现新版本 → 弹窗显示版本号与 `notes` → 用户同意后下载到 `%LOCALAPPDATA%\Rest Reminder\updates\`
- 下载完如果有 `sha256` 就校验，不一致直接删文件并报错
- 校验通过后静默调起安装包（`/SILENT /CLOSEAPPLICATIONS /RESTARTAPPLICATIONS`）然后自己退出，安装包负责覆盖文件并重新拉起程序

网络层用 Windows 自带的 WinHTTP，**不依赖 Qt 的 OpenSSL 运行库**，也不需要额外 DLL。HTTPS 证书由系统校验，走系统代理设置。

### 更新地址怎么配

优先级从高到低：

1. 注册表 `HKCU\Software\MyCompany\RestReminderApp` 下的字符串值 `updateUrl`（不改代码就能换服务器，调试用）
2. `RestReminder/version.h` 里的 `APP_UPDATE_URL`

值可以是目录地址（程序会拼 `/version.json`），也可以直接写 `version.json` 的完整地址：

```
https://your-bucket.oss-cn-hangzhou.aliyuncs.com/restreminder/
```

如果手里还没有正式域名，先用 OSS 默认域名也能跑 HTTPS。

### version.json

放在更新地址指向的目录下：

```json
{
  "version": "1.0.1",
  "url": "https://your-bucket.oss-cn-hangzhou.aliyuncs.com/restreminder/RestReminder-1.0.1-win64-setup.exe",
  "sha256": "把安装包的 sha256 小写十六进制串粘这里",
  "notes": "1. 修复音乐删除不進回收站的问题\n2. 新增开机自启开关"
}
```

- `version`：必须能被 `split('.')` 成数字逐段比较（`1.0.10` > `1.0.9`）
- `url`：安装包直链，支持 302 跳转
- `sha256`：推荐必填。留空则跳过校验，只靠 HTTPS 传输层
- `notes`：纯文本，弹窗里原样显示

生成 sha256：

```powershell
(Get-FileHash -Algorithm SHA256 -LiteralPath 'dist\RestReminder-1.0.1-win64-setup.exe').Hash.ToLower()
```

`docs/version.json.example` 是一份可直接改的模板。

### 回滚

把 `version.json` 的 `version` 和 `url` 改回旧版本即可。注意旧版本号比当前低时客户端会认为"已是最新"，所以回滚通常靠重新发一个更高版本号的旧功能包，或者手动发通知让用户重装。**别把 version.json 直接删掉**，否则客户端只会报"检查更新失败"。

## 四、更新分发（自建服务器）

发布包只上传到这里的自建服务器，**不再往 GitHub 上传安装包**：GitHub 仓库只留源码，Releases 页面不再发布二进制。历史上传过的老版本也不再补传。

当前实现：安装包和 `version.json` 放在自有服务器的 nginx 静态站上，端口 `8090`，目录 `/var/www/restreminder`。

```
http://8.163.42.23:8090/version.json                            更新清单，不缓存
http://8.163.42.23:8090/RestReminder-1.0.1-win64-setup.exe      当前版本安装包
http://8.163.42.23:8090/RestReminder-latest-win64-setup.exe     软链，手动下载用固定地址
```

nginx 站点是**独立配置文件** `/etc/nginx/conf.d/restreminder.conf`，与同机其他站点互不影响：

```nginx
server {
    listen 8090;
    server_name _;
    root /var/www/restreminder;
    charset utf-8;
    location = /version.json {
        default_type application/json;
        charset_types application/json;
        add_header Cache-Control "no-cache, no-store, must-revalidate";
        try_files $uri =404;
    }
    location / {
        add_header Cache-Control "public, max-age=600";
        try_files $uri =404;
    }
}
```

发版一条命令，自动算 SHA256、上传、重写清单、维护 latest 软链并回读校验：

```powershell
.\installer\publish-update.ps1 -Version 1.0.1 -Notes "1. 修复 xxx`n2. 新增 yyy"
```

几个要点：

- 下载速度取决于服务器出网带宽。1–5 Mbps 时 67 MB 的包要 2–9 分钟，多人同时下会互相拖慢；流量真起来了再换 OSS + CDN，客户端只认 `APP_UPDATE_URL` 和 `version.json`，换源不用改代码。
- 目前是 **HTTP**（没有域名和证书）。配置里的 `sha256` 是防中间人篡改的兜底。拿到已备案域名后换成 443 + 证书，再把 `version.json` 的 `url` 改 https 即可。
- 云安全组必须放行 8090，否则客户端"检查更新"会超时（程序会引导用户去下载页）。
- **服务器上只保留最近 2 个版本的安装包**：脚本发完版会自动清理更老的（`RestReminder-1.2.3-win64-setup.exe` 这种严格命名的文件才会被删，latest 软链和其它文件不动）。想多留几版用 `-KeepVersions 5`，本次不清理用 `-SkipPrune`。GitHub 上不存档安装包，需要长期保留的版本自己另存到本地或网盘。

### 可选：换 OSS + CDN

1. 安装包和 `version.json` 都传 **OSS**，用 OSS 自带域名 + CDN 回源
2. CDN 缓存 `version.json` 设成**不缓存或极短缓存**（60 秒），否则发版后客户端要等缓存过期才看到新版本
3. 安装包文件设成公共读，`Cache-Control` 可以长一些
4. 域名没做 ICP 备案时，先用 OSS 默认域名，别绑自定义域名

上传示例（ossutil）：

```powershell
ossutil cp dist\RestReminder-1.0.1-win64-setup.exe oss://your-bucket/restreminder/ --meta "Cache-Control:max-age=86400"
ossutil cp docs\version.json.example oss://your-bucket/restreminder/version.json --meta "Cache-Control:no-cache"
```

## 五、关于代码签名

不签名也能发布，代价是：

- SmartScreen 首次运行会拦一下"未知发布者"
- 部分杀软会提高启发式等级

真要做签名，2023 年之后私钥必须放在硬件令牌里，拿不到 `.pfx` 文件；OV 证书大约 2000–4000 元/年，EV 4000–8000 元/年。没有企业主体的话可以看 Certum 的开源项目/个人开发者代码签名。

**不要加壳。** UPX、Themida、VMProtect 都是杀软的重点特征，加了之后不仅更容易被报毒，还因为哈希不稳定、静态解不开，连误报申诉都提交不了。

如果被误报，走微软的 [误报提交入口](https://www.microsoft.com/en-us/wdsi/filesubmission) 提交，附上尚未签名的 exe 和源码仓库地址，说明是开源 GPLv3 项目。
