QueMusic Windows 安装版使用说明
================================

【系统要求】
Windows 10 1809（内部版本 17763）或更高版本，64 位；Windows 11 64 位。
不支持 Windows 7 / 8 / 8.1，也不支持 32 位 Windows。
安装包已经包含 Qt、FFmpeg 与 LLVM-MinGW 运行库，不需要另外安装 VC++ 运行库。

【启动】
1. 安装完成后，从开始菜单或桌面快捷方式启动 QueMusic。
2. 如果电脑显卡较旧、使用远程桌面/虚拟机，或在希沃白板上出现黑屏、白屏、
   界面异常、启动闪退，请从开始菜单运行“QueMusic（软件渲染）”，
   或先完全退出 QueMusic，再执行：QueMusic.exe --software
3. 软件渲染使用 Qt Quick 软件后端，不依赖 D3D11/OpenGL 驱动，界面特效会简化，
   但可以在没有可用 GPU 驱动的电脑上正常显示主窗口。
4. 如果之前运行的是绿色版，请先完全退出旧版（包括托盘中的后台进程），再安装本版本；
   不要从压缩包内直接双击 QueMusic.exe，以免资源管理器因解压大文件而暂时未响应。

【数据与日志】
数据库、缓存和日志位于：
  %APPDATA%\BroNekoX\QueMusic
日志位于：
  %APPDATA%\BroNekoX\QueMusic\logs
主配置文件位于：
  %LOCALAPPDATA%\BroNekoX\QueMusic.ini

【卸载】
在 Windows 设置 -> 应用 -> 已安装的应用 中找到 QueMusic 卸载，
或使用安装目录下的 unins000.exe。
