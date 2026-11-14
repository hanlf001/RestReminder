<#
.SYNOPSIS
  把已打好的安装包发布到自建更新服务器，并同步重写 version.json。

.DESCRIPTION
  1. 计算安装包 SHA256
  2. scp 上传安装包 / 更新清单到服务器
  3. 维护 RestReminder-latest-win64-setup.exe 软链（给手动下载用固定地址）
  4. 回读服务器上的 sha256 与 HTTP 状态，确认真正生效

.EXAMPLE
  .\installer\publish-update.ps1 -Version 1.0.1 -Notes "1. 修复 xxx"

.EXAMPLE
  .\installer\publish-update.ps1 -Version 1.0.1 -SkipUpload   # 只重写清单，用已有文件
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string]$Version,

    [string]$Notes = '',

    [string]$ServerHost = '8.163.42.23',
    [int]$ServerPort = 8090,
    [string]$RemoteDir = '/var/www/restreminder',
    [string]$SshKey = (Join-Path $env:USERPROFILE '.ssh\ycll_deploy'),

    [string]$SetupPath,
    [switch]$SkipUpload
)

$ErrorActionPreference = 'Stop'

$repoRoot = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
if (-not $SetupPath) {
    $SetupPath = Join-Path $repoRoot "dist\RestReminder-$Version-win64-setup.exe"
}

$ssh = 'C:\Program Files\Git\usr\bin\ssh.exe'
$scp = 'C:\Program Files\Git\usr\bin\scp.exe'
foreach ($exe in @($ssh, $scp)) {
    if (-not (Test-Path -LiteralPath $exe)) { throw "找不到 $exe" }
}
if (-not (Test-Path -LiteralPath $SshKey)) { throw "找不到 SSH 私钥 $SshKey" }

$fileName = "RestReminder-$Version-win64-setup.exe"
$baseUrl  = "http://${ServerHost}:${ServerPort}/"
$sha256   = $null

if (-not $SkipUpload) {
    if (-not (Test-Path -LiteralPath $SetupPath)) { throw "安装包不存在：$SetupPath" }
    $sha256 = (Get-FileHash -LiteralPath $SetupPath -Algorithm SHA256).Hash.ToLower()
    $size   = (Get-Item -LiteralPath $SetupPath).Length
    Write-Host ("上传 {0}（{1:N1} MB）→ {2}" -f $fileName, ($size / 1MB), $baseUrl) -ForegroundColor Cyan

    & $scp -i $SshKey -o StrictHostKeyChecking=accept-new $SetupPath "root@${ServerHost}:${RemoteDir}/${fileName}"
    if ($LASTEXITCODE -ne 0) { throw "scp 上传失败，退出码 $LASTEXITCODE" }
}
else {
    Write-Host '跳过上传，沿用服务器上的安装包' -ForegroundColor Yellow
}

# 服务器端文件名兜底：只重写清单时也要拿到真实 hash
$remoteHash = (& $ssh -i $SshKey -o StrictHostKeyChecking=accept-new "root@${ServerHost}" "sha256sum '${RemoteDir}/${fileName}' | cut -d' ' -f1").Trim()
if ($LASTEXITCODE -ne 0 -or -not $remoteHash) { throw "服务器上没有 ${fileName}，或以 -SkipUpload 运行时有误" }
if ($sha256 -and $remoteHash -ne $sha256) {
    throw "上传后校验不一致：本地 $sha256 / 服务器 $remoteHash"
}
$sha256 = $remoteHash

$manifest = [ordered]@{
    version = $Version
    url     = "$baseUrl$fileName"
    sha256  = $sha256
    notes   = $Notes
    date    = (Get-Date -Format 'yyyy-MM-dd')
}
$json = $manifest | ConvertTo-Json -Depth 3
$utf8 = New-Object Text.UTF8Encoding($false)
$tmp  = Join-Path $env:TEMP "rr-version-$Version.json"
[IO.File]::WriteAllText($tmp, $json, $utf8)

& $scp -i $SshKey -o StrictHostKeyChecking=accept-new $tmp "root@${ServerHost}:${RemoteDir}/version.json"
if ($LASTEXITCODE -ne 0) { throw "scp 上传 version.json 失败" }

$remoteCmd = @"
chmod 644 '${RemoteDir}/version.json' '${RemoteDir}/${fileName}'
ln -sf '${fileName}' '${RemoteDir}/RestReminder-latest-win64-setup.exe'
echo === version.json
curl -s 'http://127.0.0.1:${ServerPort}/version.json'
echo
echo === 安装包
curl -s -o /dev/null -w 'HTTP %{http_code}  %{size_download} bytes\n' 'http://127.0.0.1:${ServerPort}/${fileName}'
echo === 最新版固定地址
curl -s -o /dev/null -w 'HTTP %{http_code}  %{size_download} bytes\n' 'http://127.0.0.1:${ServerPort}/RestReminder-latest-win64-setup.exe'
"@
& $ssh -i $SshKey -o StrictHostKeyChecking=accept-new "root@${ServerHost}" $remoteCmd
if ($LASTEXITCODE -ne 0) { throw "服务器端校验失败" }

Write-Host ''
Write-Host "发布完成：$baseUrl$fileName" -ForegroundColor Green
Write-Host "更新清单：${baseUrl}version.json" -ForegroundColor Green
Write-Host "手动下载：${baseUrl}RestReminder-latest-win64-setup.exe" -ForegroundColor Green
Write-Host "SHA256：$sha256"
