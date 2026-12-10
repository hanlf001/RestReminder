<#
生成 RestReminder 发布包（一条命令走完 编译 → 组装 → 打包）：

    powershell -ExecutionPolicy Bypass -File installer\build-release.ps1

可选参数：
    -Compression lzma2/fast   压缩快、包更大，用于验证
    -SkipBuild                跳过编译，直接用上次的产物
    -SkipDeploy               跳过 windeployqt

流程：
    1) MSBuild 编译 Release|x64，输出到 dist\stage
    2) windeployqt 补齐 Qt 运行库与插件
    3) 补 MSVC 运行库（windeployqt 找不到 VS 目录时不会拷，必须自己补）
    4) 补 libmpv-2.dll / vulkan-1.dll 这类非 Qt 依赖
    5) Inno Setup 打包成安装程序，输出到 dist\
#>
param(
    [string]$Compression = 'lzma2/max',
    [switch]$SkipBuild,
    [switch]$SkipDeploy
)

$ErrorActionPreference = 'Stop'

$root      = Split-Path -Parent $PSScriptRoot
$stage     = Join-Path $root 'dist\stage'
$msbuild   = 'C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe'
$qtBin     = 'C:\QT\QT5.12.12\5.12.12\MSVC2017_64\bin'
$windeploy = Join-Path $qtBin 'windeployqt.exe'
$iscc      = 'C:\Program Files (x86)\Inno Setup 6\ISCC.exe'

function Assert-Exists {
    param([string]$Path, [string]$What)
    if (-not (Test-Path -LiteralPath $Path)) {
        throw "$What 不存在：$Path"
    }
}

Assert-Exists $msbuild   'MSBuild'
Assert-Exists $windeploy 'windeployqt'
Assert-Exists $iscc      'Inno Setup 的 ISCC.exe'

# ---- 1. 干净的 staging 目录 ----
if (Test-Path -LiteralPath $stage) {
    $full = (Resolve-Path -LiteralPath $stage).Path
    # 只允许删除项目目录内的路径，避免误删
    if (-not $full.StartsWith($root, [StringComparison]::OrdinalIgnoreCase)) {
        throw "拒绝删除不位于项目内的目录：$full"
    }
    Remove-Item -LiteralPath $full -Recurse -Force
}
New-Item -ItemType Directory -Force -Path $stage | Out-Null

if (-not $SkipBuild) {
    Write-Host '[1/5] 编译 Release|x64 ...'
    & $msbuild (Join-Path $root 'RestReminder.sln') /p:Configuration=Release /p:Platform=x64 "/p:OutDir=$stage\" /m /nologo /v:m
    if ($LASTEXITCODE -ne 0) {
        throw "编译失败，MSBuild 退出码 $LASTEXITCODE"
    }
}

$exe = Join-Path $stage 'RestReminder.exe'
Assert-Exists $exe '编译产物 RestReminder.exe'

# 编译会顺带把 .lib/.exp/.pdb 写到 OutDir，这些不能进安装包
Get-ChildItem -LiteralPath $stage -File |
    Where-Object { $_.Extension -in '.lib', '.exp', '.pdb', '.ilk', '.obj', '.tlog' } |
    Remove-Item -Force

# ---- 2. windeployqt ----
if (-not $SkipDeploy) {
    Write-Host '[2/5] windeployqt 补齐 Qt 运行库 ...'
    & $windeploy --release --compiler-runtime --no-translations $exe
    if ($LASTEXITCODE -ne 0) {
        throw "windeployqt 失败，退出码 $LASTEXITCODE"
    }
}

# ---- 3. MSVC 运行库 ----
# windeployqt 需要 VCINSTALLDIR 才能拷运行库，在普通 PowerShell 里通常拿不到，
# 不补的话目标机器没装 VC++ 运行库就会直接启动失败。
Write-Host '[3/5] 补充 MSVC 运行库 ...'
$vsRoots = @(
    'C:\Program Files\Microsoft Visual Studio\2022\Community',
    'C:\Program Files\Microsoft Visual Studio\2022\Professional',
    'C:\Program Files\Microsoft Visual Studio\2022\Enterprise',
    'C:\Program Files\Microsoft Visual Studio\2022\BuildTools'
)
$crtCandidates = @()
foreach ($vs in $vsRoots) {
    $redistRoot = Join-Path $vs 'VC\Redist\MSVC'
    if (-not (Test-Path -LiteralPath $redistRoot)) { continue }
    $crtCandidates += Get-ChildItem -LiteralPath $redistRoot -Directory |
        ForEach-Object {
            $x64 = Join-Path $_.FullName 'x64'
            if (Test-Path -LiteralPath $x64) {
                Get-ChildItem -LiteralPath $x64 -Directory |
                    Where-Object { $_.Name -like 'Microsoft.VC14*.CRT' } |
                    # vcruntime140_1.dll 是 VS2019+ 编译产物必需的，VC141 那套没有
                    Where-Object {
                        (Test-Path -LiteralPath (Join-Path $_.FullName 'vcruntime140.dll')) -and
                        (Test-Path -LiteralPath (Join-Path $_.FullName 'vcruntime140_1.dll'))
                    }
            }
        }
}

if ($crtCandidates.Count -eq 0) {
    throw "找不到 MSVC x64 运行库目录（VC\Redist\MSVC\*\x64\Microsoft.VC14*.CRT，且含 vcruntime140_1.dll）"
}
# 优先 VC143（与工程工具集一致），同组里取版本号最大的
$crtDir = $crtCandidates |
    Sort-Object `
        @{ Expression = { if ($_.FullName -match 'VC143') { 0 } else { 1 } } }, `
        @{ Expression = { $_.FullName }; Descending = $true } |
    Select-Object -First 1
Write-Host "  来源：$($crtDir.FullName)"
Get-ChildItem -LiteralPath $crtDir.FullName -Filter '*.dll' | ForEach-Object {
    Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $stage $_.Name) -Force
}
$copied = (Get-ChildItem -LiteralPath $stage -File |
    Where-Object { $_.Name -match '^(MSVC|VCRUNTIME|CONCRT)' }).Count
Write-Host "  已复制 $copied 个运行库 DLL"

# ---- 3. 非 Qt 依赖 ----
Write-Host '[4/5] 补充非 Qt 依赖 ...'
$extra = @(
    @{ Name = 'libmpv-2.dll'; From = @(
        (Join-Path $root 'ThirdParty\mpv\libmpv-2.dll'),
        (Join-Path $root 'dist\RestReminder\libmpv-2.dll')) },
    @{ Name = 'vulkan-1.dll'; From = @(
        (Join-Path $root 'dist\RestReminder\vulkan-1.dll')) },
    # 备份功能的内核：kopia.exe（约 62 MB，装包会变大）
    @{ Name = 'kopia.exe'; From = @(
        (Join-Path $root 'ThirdParty\kopia\kopia.exe'),
        'D:\00 Develop\AI Code\Kopia\kopia.exe') }
)

foreach ($item in $extra) {
    $target = Join-Path $stage $item.Name
    if (Test-Path -LiteralPath $target) {
        Write-Host "  已有 $($item.Name)"
        continue
    }
    $src = $item.From | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
    if (-not $src) {
        throw "缺少 $($item.Name)：请放到 ThirdParty\mpv\ 或 dist\RestReminder\ 下（获取方式见 docs\BUILD.md）"
    }
    Copy-Item -LiteralPath $src -Destination $target
    Write-Host "  复制 $($item.Name) <- $src"
}

# ---- 4. 打包 ----
Write-Host '[5/5] Inno Setup 打包 ...'
& $iscc "/DMyCompression=$Compression" (Join-Path $PSScriptRoot 'RestReminder.iss')
if ($LASTEXITCODE -ne 0) {
    throw "ISCC 失败，退出码 $LASTEXITCODE"
}

$setup = Get-ChildItem -LiteralPath (Join-Path $root 'dist') -Filter '*-setup.exe' |
    Sort-Object LastWriteTime -Descending | Select-Object -First 1
if ($setup) {
    $sizeMb = [math]::Round($setup.Length / 1MB, 1)
    Write-Host ''
    Write-Host "打包完成：$($setup.FullName)（$sizeMb MB）"
} else {
    Write-Host '没有找到生成的安装包，请检查 ISCC 输出。'
}
