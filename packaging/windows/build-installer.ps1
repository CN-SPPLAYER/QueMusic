# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2025-2026 QueMusic Contributors
#
# 本地与 GitHub Actions 共用的 Windows 安装包构建入口：
#   pwsh packaging/windows/build-installer.ps1 -BuildDir build/bin -OutputDir dist
# 可选：-Version 0.9.2 -Iscc "C:\Program Files (x86)\Inno Setup 6\ISCC.exe"
param(
    [string]$BuildDir = (Join-Path $PSScriptRoot '..\..\build\bin'),
    [string]$OutputDir = (Join-Path $PSScriptRoot '..\..\dist'),
    [string]$Version = '',
    [string]$Iscc = ''
)

$ErrorActionPreference = 'Stop'

$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$buildRoot = (Resolve-Path -LiteralPath $BuildDir).Path
if (-not (Test-Path -LiteralPath $buildRoot -PathType Container)) {
    throw "build-installer: BuildDir 不存在：$BuildDir"
}

if ([string]::IsNullOrWhiteSpace($Version)) {
    $cmakeText = Get-Content -LiteralPath (Join-Path $repoRoot 'CMakeLists.txt') -Raw
    if ($cmakeText -match 'project\s*\(\s*QueMusic\s+VERSION\s+(\d+\.\d+\.\d+)') {
        $Version = $Matches[1]
    } else {
        throw 'build-installer: 无法从 CMakeLists.txt 提取版本号（project(QueMusic VERSION x.y.z)）'
    }
}
if ($Version -notmatch '^\d+\.\d+\.\d+$') {
    throw "build-installer: 版本号必须是 x.y.z，实际为：$Version"
}

New-Item -ItemType Directory -Force -Path $OutputDir | Out-Null
$outRoot = (Resolve-Path -LiteralPath $OutputDir).Path

# 先做一次运行时门禁，避免把半成品（缺 DLL/QML 模块）封进安装包。
& (Join-Path $PSScriptRoot 'verify-runtime.ps1') -Path $buildRoot

if ([string]::IsNullOrWhiteSpace($Iscc)) {
    $candidates = @(
        (Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6\ISCC.exe'),
        (Join-Path $env:ProgramFiles 'Inno Setup 6\ISCC.exe'),
        (Join-Path $env:LOCALAPPDATA 'Programs\Inno Setup 6\ISCC.exe')
    )
    $Iscc = $candidates | Where-Object { $_ -and (Test-Path -LiteralPath $_ -PathType Leaf) } | Select-Object -First 1
}
if ([string]::IsNullOrWhiteSpace($Iscc) -or -not (Test-Path -LiteralPath $Iscc -PathType Leaf)) {
    throw 'build-installer: 找不到 ISCC.exe，请安装 Inno Setup 6 或用 -Iscc 指定路径'
}

$iss = Join-Path $PSScriptRoot 'QueMusic.iss'
$outputName = "QueMusic-$Version-win64-setup.exe"
$outputPath = Join-Path $outRoot $outputName
if (Test-Path -LiteralPath $outputPath) {
    Remove-Item -LiteralPath $outputPath -Force
}

Write-Host "[build-installer] ISCC=$Iscc"
Write-Host "[build-installer] version=$Version buildDir=$buildRoot outputDir=$outRoot"
& $Iscc "/DBuildDir=$buildRoot" "/DMyAppVersion=$Version" "/DOutputDir=$outRoot" $iss
if ($LASTEXITCODE -ne 0) {
    throw "build-installer: ISCC 失败（退出码 $LASTEXITCODE）"
}
if (-not (Test-Path -LiteralPath $outputPath -PathType Leaf)) {
    throw "build-installer: 未生成预期安装包：$outputPath"
}

$item = Get-Item -LiteralPath $outputPath
if ($item.Length -lt 10MB) {
    throw ("build-installer: 安装包异常小（{0} bytes），请检查 BuildDir 是否包含完整运行库" -f $item.Length)
}
$productVersion = ("$($item.VersionInfo.ProductVersion)").Trim()
if ($productVersion -and $productVersion -ne $Version) {
    throw "build-installer: 安装包 ProductVersion=$productVersion 与期望版本 $Version 不一致"
}

$hash = (Get-FileHash -LiteralPath $outputPath -Algorithm SHA256).Hash.ToLowerInvariant()
$shaPath = "$outputPath.sha256"
[IO.File]::WriteAllText($shaPath, "$hash  $outputName`r`n", [Text.Encoding]::ASCII)

Write-Host ("[build-installer] OK: {0} ({1:N1} MB) sha256={2}" -f $outputPath, ($item.Length / 1MB), $hash)
