# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2025-2026 QueMusic Contributors
#
# 校验一个 Windows 运行目录是否自包含：安装包构建前检查 build/bin，
# 静默安装后再对安装目录执行同一份检查，避免把缺 DLL / 缺 QML 模块的包发出去。
param(
    [Parameter(Mandatory = $true)]
    [string]$Path
)

$ErrorActionPreference = 'Stop'

$root = (Resolve-Path -LiteralPath $Path).Path
if (-not (Test-Path -LiteralPath $root -PathType Container)) {
    throw "verify-runtime: 目录不存在：$Path"
}

# 主程序 + Qt/FFmpeg/编译器运行时 + 平台/图像/多媒体/SQL 插件。
# 清单与 build-windows.yml 的构建产物、cmake/slim_deployment.cmake 的裁剪规则保持一致。
$requiredFiles = @(
    'QueMusic.exe',
    'Qt6Core.dll', 'Qt6Gui.dll', 'Qt6Qml.dll', 'Qt6Quick.dll', 'Qt6Widgets.dll',
    'Qt6Network.dll', 'Qt6Sql.dll', 'Qt6Multimedia.dll',
    'Qt6QuickControls2.dll', 'Qt6QuickLayouts.dll', 'Qt6QmlModels.dll',
    'platforms/qwindows.dll',
    'imageformats/qjpeg.dll',
    'multimedia/ffmpegmediaplugin.dll',
    'sqldrivers/qsqlite.dll',
    'libc++.dll', 'libunwind.dll', 'opengl32sw.dll',
    'avcodec-63.dll', 'avformat-63.dll', 'avutil-61.dll', 'swresample-7.dll'
)

# QML 模块来自 main.qml / components / pages / lyricsui 的实际 import；
# 这些目录缺失时，即使 exe 能启动也会出现空白窗口或控件加载失败。
$requiredQmlModules = @(
    'qml/QtQuick/qmldir',
    'qml/QtQuick/Controls/qmldir',
    'qml/QtQuick/Controls/Basic/qmldir',
    'qml/QtQuick/Window/qmldir',
    'qml/QtQuick/Layouts/qmldir',
    'qml/QtQuick/Effects/qmldir',
    'qml/QtQuick/Dialogs/qmldir',
    'qml/QtQuick/Shapes/qmldir',
    'qml/QtQuick/Templates/qmldir',
    'qml/QtQml/Models/qmldir',
    'qml/QtMultimedia/qmldir',
    'qml/Qt/labs/folderlistmodel/qmldir'
)

$missing = New-Object System.Collections.Generic.List[string]
foreach ($rel in $requiredFiles + $requiredQmlModules) {
    $full = Join-Path $root $rel
    if (-not (Test-Path -LiteralPath $full -PathType Leaf)) {
        $missing.Add($rel)
    }
}

$qtConf = Join-Path $root 'qt.conf'
if (-not (Test-Path -LiteralPath $qtConf -PathType Leaf)) {
    $missing.Add('qt.conf')
} else {
    $qtConfText = Get-Content -LiteralPath $qtConf -Raw
    if ($qtConfText -notmatch '(?m)^\s*QmlImports\s*=\s*qml\s*$') {
        $missing.Add('qt.conf: QmlImports 未指向相对目录 qml')
    }
    if ($qtConfText -match '(?m)^\s*[^#\r\n]*[A-Za-z]:[\\/]') {
        $missing.Add('qt.conf: 含构建机绝对路径（换电脑会失效）')
    }
}

$exe = Join-Path $root 'QueMusic.exe'
if (Test-Path -LiteralPath $exe -PathType Leaf) {
    $bytes = [IO.File]::ReadAllBytes($exe)
    if ($bytes.Length -lt 0x40 -or $bytes[0] -ne 0x4D -or $bytes[1] -ne 0x5A) {
        $missing.Add('QueMusic.exe: 不是有效的 PE 可执行文件')
    } else {
        $peOffset = [BitConverter]::ToInt32($bytes, 0x3C)
        if ($peOffset -lt 0 -or $peOffset + 6 -gt $bytes.Length -or
            $bytes[$peOffset] -ne 0x50 -or $bytes[$peOffset + 1] -ne 0x45) {
            $missing.Add('QueMusic.exe: PE 头无效')
        } else {
            $machine = [BitConverter]::ToUInt16($bytes, $peOffset + 4)
            if ($machine -ne 0x8664) {
                $missing.Add(('QueMusic.exe: 不是 x64 可执行文件（machine=0x{0:X4}）' -f $machine))
            }
        }
    }
}

if ($missing.Count -gt 0) {
    throw ("运行目录不自包含，缺少或无效：`n  - " + ($missing -join "`n  - "))
}

Write-Host ("[verify-runtime] OK: {0} files + {1} QML modules + qt.conf, root={2}" -f $requiredFiles.Count, $requiredQmlModules.Count, $root)
