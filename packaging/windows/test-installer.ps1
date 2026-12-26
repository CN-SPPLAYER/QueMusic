# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2025-2026 QueMusic Contributors
#
# 对真实安装包做端到端冒烟：
#   1. 静默安装到指定目录（CI 使用 runner 临时目录，本地可传 D 盘目录）
#   2. 对安装目录执行与 build/bin 相同的自包含校验
#   3. 运行 --self-check / --ipc-self-test / --software --ui-smoke / --ui-smoke
#   4. 默认卸载并确认主程序已移除（-KeepInstall 可保留现场）
param(
    [Parameter(Mandatory = $true)]
    [string]$Installer,
    [Parameter(Mandatory = $true)]
    [string]$InstallDir,
    [switch]$SkipAppSmoke,
    [switch]$KeepInstall
)

$ErrorActionPreference = 'Stop'

$installerPath = (Resolve-Path -LiteralPath $Installer).Path
$installRoot = [IO.Path]::GetFullPath($InstallDir)
$volumeRoot = [IO.Path]::GetPathRoot($installRoot)
if ([string]::IsNullOrWhiteSpace($volumeRoot) -or $installRoot.TrimEnd('\') -eq $volumeRoot.TrimEnd('\')) {
    throw "test-installer: 拒绝使用磁盘根目录作为安装目录：$installRoot"
}
if (Test-Path -LiteralPath $installRoot) {
    Remove-Item -LiteralPath $installRoot -Recurse -Force
}
New-Item -ItemType Directory -Force -Path $installRoot | Out-Null

$logDir = Join-Path ([IO.Path]::GetTempPath()) ("quemusic-install-smoke-" + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $logDir | Out-Null

function Show-LogTail([string]$path, [int]$lines = 60) {
    if (Test-Path -LiteralPath $path -PathType Leaf) {
        Get-Content -LiteralPath $path -Tail $lines | ForEach-Object { Write-Host $_ }
    }
}

Write-Host "[test-installer] installing $installerPath -> $installRoot"
$installLog = Join-Path $logDir 'install.log'
$installArgs = @(
    '/VERYSILENT',
    '/SUPPRESSMSGBOXES',
    '/NORESTART',
    '/SP-',
    '/NOICONS',
    '/TASKS=',
    ('/DIR="{0}"' -f $installRoot),
    ('/LOG="{0}"' -f $installLog)
)
$installProc = Start-Process -FilePath $installerPath -ArgumentList $installArgs -Wait -PassThru
$null = $installProc.Handle
if ($installProc.ExitCode -ne 0) {
    Show-LogTail $installLog
    throw "test-installer: 安装失败，退出码 $($installProc.ExitCode)"
}
if (-not (Test-Path -LiteralPath (Join-Path $installRoot 'QueMusic.exe') -PathType Leaf)) {
    Show-LogTail $installLog
    throw "test-installer: 安装后未找到 QueMusic.exe"
}

& (Join-Path $PSScriptRoot 'verify-runtime.ps1') -Path $installRoot
if (-not (Test-Path -LiteralPath (Join-Path $installRoot '使用说明.txt') -PathType Leaf)) {
    throw 'test-installer: 安装目录缺少使用说明.txt'
}
Write-Host '[test-installer] installed runtime verified'

if (-not $SkipAppSmoke) {
    $exe = Join-Path $installRoot 'QueMusic.exe'
    $oldForceStderr = $env:QT_FORCE_STDERR_LOGGING
    $oldQpa = $env:QT_QPA_PLATFORM
    $env:QT_FORCE_STDERR_LOGGING = '1'
    Remove-Item Env:QT_QPA_PLATFORM -ErrorAction SilentlyContinue

    function Invoke-AppCheck([string]$name, [string[]]$appArgs, [int]$timeoutSec) {
        $out = Join-Path $logDir "$name.out.txt"
        $err = Join-Path $logDir "$name.err.txt"
        $proc = Start-Process -FilePath $exe -ArgumentList $appArgs -WorkingDirectory $installRoot -PassThru `
            -RedirectStandardOutput $out -RedirectStandardError $err
        # Windows PowerShell 5.1 的 Start-Process -PassThru 在重定向输出时，
        # 若未先访问 Handle，进程退出后 ExitCode 会是空值；先取 Handle 再等待。
        $null = $proc.Handle
        if (-not $proc.WaitForExit($timeoutSec * 1000)) {
            try { $proc.Kill() } catch { }
            throw "test-installer: $name 超过 $timeoutSec 秒未退出"
        }
        $proc.Refresh()
        $code = $proc.ExitCode
        $stdoutText = ''
        $stderrText = ''
        if (Test-Path -LiteralPath $out) {
            $stdoutText = [IO.File]::ReadAllText($out, [Text.Encoding]::UTF8)
            if ($stdoutText) { Write-Host $stdoutText }
        }
        if (Test-Path -LiteralPath $err) {
            $stderrText = [IO.File]::ReadAllText($err, [Text.Encoding]::UTF8)
            if ($stderrText) { Write-Host $stderrText }
        }
        if ($null -eq $code -or $code -ne 0) {
            throw "test-installer: $name 失败（退出码 $code）"
        }
        $combined = $stdoutText + "`n" + $stderrText
        switch ($name) {
            'self-check' {
                if ($combined -notmatch '\[self-check\] PASS') {
                    throw 'test-installer: self-check 输出中没有 PASS 标记'
                }
            }
            'ipc-self-test' {
                if ($combined -notmatch '\[ipc-self-test\] PASS') {
                    throw 'test-installer: ipc-self-test 输出中没有 PASS 标记'
                }
            }
            'software-ui-smoke' {
                if ($combined -notmatch '\[ui-smoke\] PASS visibleQmlWindow= true software= true') {
                    throw 'test-installer: 软件渲染 UI 冒烟未确认软件后端与可见主窗口'
                }
            }
            'default-ui-smoke' {
                if ($combined -notmatch '\[ui-smoke\] PASS visibleQmlWindow= true') {
                    throw 'test-installer: 默认渲染 UI 冒烟未确认可见主窗口'
                }
            }
        }
        Write-Host "[test-installer] $name OK"
    }

    try {
        Invoke-AppCheck 'self-check' @('--self-check') 60
        Invoke-AppCheck 'ipc-self-test' @('--ipc-self-test') 60
        Invoke-AppCheck 'software-ui-smoke' @('--software', '--single-process', '--ui-smoke') 45
        Invoke-AppCheck 'default-ui-smoke' @('--single-process', '--ui-smoke') 45
    } finally {
        if ($null -eq $oldForceStderr) { Remove-Item Env:QT_FORCE_STDERR_LOGGING -ErrorAction SilentlyContinue }
        else { $env:QT_FORCE_STDERR_LOGGING = $oldForceStderr }
        if ($null -ne $oldQpa) { $env:QT_QPA_PLATFORM = $oldQpa }
    }
}

if (-not $KeepInstall) {
    $uninstaller = Join-Path $installRoot 'unins000.exe'
    if (-not (Test-Path -LiteralPath $uninstaller -PathType Leaf)) {
        throw 'test-installer: 未找到卸载程序 unins000.exe'
    }
    $uninstallLog = Join-Path $logDir 'uninstall.log'
    $uninstallProc = Start-Process -FilePath $uninstaller -ArgumentList @(
        '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', ('/LOG="{0}"' -f $uninstallLog)
    ) -Wait -PassThru
    $null = $uninstallProc.Handle
    if ($uninstallProc.ExitCode -ne 0) {
        Show-LogTail $uninstallLog
        throw "test-installer: 卸载失败，退出码 $($uninstallProc.ExitCode)"
    }
    if (Test-Path -LiteralPath (Join-Path $installRoot 'QueMusic.exe')) {
        throw 'test-installer: 卸载后 QueMusic.exe 仍然存在'
    }
    Write-Host '[test-installer] uninstall OK'
}

Write-Host "[test-installer] OK: $installRoot"
