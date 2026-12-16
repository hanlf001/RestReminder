#ifndef RESTREMINDER_VERSION_H
#define RESTREMINDER_VERSION_H

// ============================================================
// 版本与开发者信息（单一来源）
// 改这里会同时影响：exe 文件属性里的版本信息、关于对话框、自动更新的版本比较。
// 发版流程：改下面的版本号 → 重新编译 → 打包。
// ============================================================

#define APP_VERSION_MAJOR 1
#define APP_VERSION_MINOR 3
#define APP_VERSION_PATCH 0
#define APP_VERSION_BUILD 0

#define APP_VERSION_STR   "1.3.0"
#define APP_VERSION_STR4  "1.3.0.0"   // 写进 exe 属性面板的四段式版本

// 数值型版本，给 VERSIONINFO 用（逗号分隔，不能是字符串）
#define APP_FILEVERSION   APP_VERSION_MAJOR, APP_VERSION_MINOR, APP_VERSION_PATCH, APP_VERSION_BUILD

// ---- 开发者 / 产品信息（写进 exe 的文件属性）----
#define APP_PRODUCT_NAME      "RestReminder"
#define APP_FILE_DESCRIPTION  "RestReminder - break reminder, music & video player, password vault, file backup, remote power"
#define APP_COMPANY_NAME      "hank"
#define APP_COPYRIGHT         "Copyright (C) 2026 hank"
#define APP_ORIGINAL_FILENAME "RestReminder.exe"

// 仓库地址：开源后填上，关于对话框会自动显示；留空则不显示这一行
#define APP_REPO_URL "https://github.com/hanlf001/RestReminder"

// 自动更新：version.json 所在目录，例如 "https://example.com/restreminder/"
// 程序会请求 <该地址>/version.json；留空则"检查更新"提示未配置。
#define APP_UPDATE_URL "http://8.163.42.23:8090/"

#endif // RESTREMINDER_VERSION_H
