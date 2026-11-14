# 第三方组件与授权说明

本项目（RestReminder）以 GPL-3.0 发布。下列第三方组件随程序分发或在构建时使用，各自的授权条款如下。

## 随发行包分发的组件

| 组件 | 版本 | 许可证 | 用途 | 上游 |
| --- | --- | --- | --- | --- |
| Qt | 5.12.12 (msvc2017_64) | LGPL-3.0 | GUI、多媒体、网络基础库 | <https://www.qt.io/> / <https://download.qt.io/archive/qt/5.12/5.12.12/> |
| libmpv (mpv) | v0.41.0-1095-g413ff0b1c | GPL-2.0-or-later | 视频解封装、解码与渲染 | <https://github.com/mpv-player/mpv> |
| Argon2 参考实现 | 上游 master 分支子集 | CC0-1.0 或 Apache-2.0（二选一） | 主密码密钥派生 | <https://github.com/P-H-C/phc-winner-argon2> |
| Vulkan Loader | 系统/驱动提供 | Apache-2.0（Khronos） | libmpv 的 GPU 渲染后端 | <https://www.vulkan.org/> |
| MSVC 运行库 | 14.x | Microsoft 可再分发组件条款 | C/C++ 运行库 | Microsoft |

图标（`Resources/icon.ico`）与背景图（`Resources/bjt.png`）为本项目作者原创，随本项目一并按 GPL-3.0 授权。

## GPL 合规说明

**源码可得性**
本仓库即本程序的完整对应源码（Corresponding Source）。发行二进制与本仓库同一版本构建，构建方法见 `docs/BUILD.md`。

**Qt（LGPL-3.0）**
- 以动态链接方式使用，未修改 Qt 源码。
- Qt 的 DLL 原样随包分发，未做加壳、加密或静态合并。
- 用户可自行用编译好的替换版 DLL 覆盖同目录下的 Qt DLL，程序仍可运行，满足 LGPL-3.0 关于"可替换库"的要求。
- LGPL-3.0 全文见 `licenses/LGPL-3.0.txt`。

**libmpv（GPL-2.0-or-later）**
- 以动态链接方式使用 `libmpv-2.dll`，未修改。
- GPL-2.0 全文见 `licenses/GPL-2.0.txt`。
- 对应源码即上游 mpv 项目在 `v0.41.0-1095-g413ff0b1c` 这一提交的代码，可从 <https://github.com/mpv-player/mpv> 获取。如需该版本源码的独立副本，请开 Issue 索取。
- 二进制取自 mpv 官方 Windows 分发渠道（mpv-dev 包），未经二次修改。

**Argon2**
- 仅编译了参考实现的必需子集（`argon2.c`、`core.c`、`ref.c`、`encoding.c`、`blake2/blake2b.c`），未修改。
- 授权为 CC0-1.0 或 Apache-2.0 双选，本项目按 CC0-1.0 使用，全文见 `licenses/argon2.txt`。

## 合规提示

如果你要基于本项目再分发（包括打包进自己的产品、上传到软件下载站、放进应用商店），请注意：

1. 必须同样以 GPL-3.0 提供完整对应源码，并保留 `LICENSE`、`THIRD-PARTY-NOTICES.md` 与各许可证全文。
2. 不得对 `libmpv-2.dll` 与 Qt DLL 加壳、混淆或改造后分发。
3. 不得移除程序内的版权声明。
