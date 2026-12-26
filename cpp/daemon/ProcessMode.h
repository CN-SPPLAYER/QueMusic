// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 QueMusic Contributors

#pragma once

#include <QString>
#include <QtGlobal>

enum class ProcessMode {
    SingleProcess,
    Daemon,
    UiClient,
};

inline ProcessMode &processModeRef()
{
    static ProcessMode s_mode = ProcessMode::SingleProcess;
    return s_mode;
}

inline ProcessMode processMode()
{
    return processModeRef();
}

inline void setProcessMode(ProcessMode mode)
{
    processModeRef() = mode;
}

inline bool isDaemon()
{
    return processMode() == ProcessMode::Daemon;
}

inline bool isUiClient()
{
    return processMode() == ProcessMode::UiClient;
}

inline bool isSingleProcess()
{
    return processMode() == ProcessMode::SingleProcess;
}

struct LaunchOptions
{
    bool selfCheck = false;
    bool ipcSelfTest = false;
    bool singleProcess = false;
    bool daemon = false;
    bool ui = false;
    // 强制 Qt Quick 软件后端：老旧显卡、远程桌面、虚拟机或希沃白板等
    // 无法稳定创建 D3D11/OpenGL 上下文时，可绕过 GPU 驱动启动界面。
    bool softwareRender = false;
    // 仅供 CI / 安装后冒烟：启动完整 QML 界面，确认窗口可见后自动退出。
    bool uiSmoke = false;
    QString startupFile;
};

inline LaunchOptions parseLaunchOptions(int argc, char *argv[])
{
    LaunchOptions opts;
    if (!argv)
        return opts;

    for (int i = 1; i < argc; ++i) {
        if (!argv[i])
            continue;
        if (qstrcmp(argv[i], "--self-check") == 0) {
            opts.selfCheck = true;
        } else if (qstrcmp(argv[i], "--ipc-self-test") == 0) {
            opts.ipcSelfTest = true;
        } else if (qstrcmp(argv[i], "--single-process") == 0) {
            opts.singleProcess = true;
        } else if (qstrcmp(argv[i], "--daemon") == 0) {
            opts.daemon = true;
        } else if (qstrcmp(argv[i], "--ui") == 0) {
            opts.ui = true;
        } else if (qstrcmp(argv[i], "--software") == 0) {
            opts.softwareRender = true;
        } else if (qstrcmp(argv[i], "--ui-smoke") == 0) {
            opts.uiSmoke = true;
        } else {
            const QString arg = QString::fromLocal8Bit(argv[i]).trimmed();
            if (!arg.isEmpty() && !arg.startsWith(QLatin1Char('-')) && opts.startupFile.isEmpty())
                opts.startupFile = arg;
        }
    }
    return opts;
}
