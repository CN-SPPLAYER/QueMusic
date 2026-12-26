> **代码签名 / 首次运行警告**：Windows SmartScreen、macOS 公证、Linux 分发渠道的完整方案见
> [`../doc/code-signing.md`](../doc/code-signing.md)。
>
> **应用商店上架**：Flathub / AUR / Microsoft Store 的完整流程、清单与政策风险，见
> [`../doc/store-publishing.md`](../doc/store-publishing.md)。
> 新增目录：`linux/`（desktop + metainfo）、`flatpak/`（manifest）、`aur/`（PKGBUILD）、
> `windows/`（MSIX / Inno Setup）。

# QueMusic 打包指南

本目录包含 QueMusic 在各平台的打包脚本与配置。

## 一、各平台打包方式一览

| 平台 | 产物 | 打包位置 | 是否需要本机 |
|------|------|----------|--------------|
| **Windows** | `QueMusic-<版本>-win64-setup.exe`（Inno Setup 安装程序） | 本机或 GitHub Actions | ✅ 本机构建需要 Windows；Actions 用 `windows-latest` |
| **Linux** | `QueMusic-x86_64.AppImage` | 本机（任何发行版） | ✅ 需要 Linux |
| **macOS** | `QueMusic-0.1.0-macOS-{arm64,x86_64}.dmg` | GitHub Actions 云端 | ❌ 不需要 Mac！ |

## 二、Windows 安装程序（不再分发 GREEN 压缩包）

### 产物与运行要求

- 只发布 **Inno Setup 安装程序** `QueMusic-<版本>-win64-setup.exe`，并附 SHA-256 校验文件；
  不再构建或发布 GREEN 压缩包。
- 支持 **Windows 10 1809（内部版本 17763）及更高版本、64 位**（含 Windows 11 64 位）；
  不支持 32 位 Windows 与 Windows 7 / 8 / 8.1（Qt 6.12 的官方基线）。
- 安装程序已内含 Qt 6.12.1、FFmpeg 9.0.2、LLVM-MinGW 运行时（`libc++.dll`、`libunwind.dll`）、
  Qt 平台/图像/多媒体/SQL 插件、实际用到的 QML 模块以及软件 OpenGL 后备
  `opengl32sw.dll`，目标电脑无需另装 Qt 或 VC++ 运行库。
- 默认按当前用户安装到 `%LOCALAPPDATA%\Programs\QueMusic`（无需管理员权限）；
  向导中可选择为所有用户安装，命令行可传 `/ALLUSERS`。

### 旧显卡 / 远程桌面 / 希沃白板的启动方式

安装后开始菜单会提供两个入口：

1. **QueMusic**：默认渲染路径（由 Qt 按系统选择 D3D11 / OpenGL 等 GPU 后端）。
2. **QueMusic（软件渲染）**：等价于 `QueMusic.exe --software`，强制使用 Qt Quick
   软件后端，不依赖 D3D11/OpenGL 驱动，界面特效会简化，但老旧显卡、虚拟机、
   远程桌面或希沃白板可以绕过 GPU 驱动问题显示主窗口。

此外 `opengl32sw.dll` 会被保留用于 OpenGL 软件回退；如果之前安装过绿色版，
请先彻底退出旧版（含托盘后台进程），再运行安装程序覆盖安装。

### GitHub Actions 云端构建与发布

工作流：`.github/workflows/build-windows.yml`（名称 **Build Windows Installer**）。

1. 打开仓库 **Actions → Build Windows Installer → Run workflow**。
2. `release_tag` 留空只产出 artifact `QueMusic-windows-installer`（含安装包与 `.sha256`）；
   填写 `v0.9.2` 之类的 tag 则会把安装包直接挂到该 tag 的 GitHub Release。
3. 推送 `v*` tag 时也会自动构建并发布；`.github/workflows/release.yml` 的一键发布
   会复用同一个 Windows 工作流，并把安装包与 `SHA256SUMS.txt` 一起挂到 Release。
4. 工作流会先运行 `--self-check` 与 `--ipc-self-test`，检查运行目录自包含
   （`packaging/windows/verify-runtime.ps1`），再用 `test-installer.ps1` 在干净目录
   静默安装、运行安装目录中的 exe（含 `--software --single-process --ui-smoke`
   与默认渲染冒烟）、验证卸载。未配置代码签名证书时产物为未签名包，Windows
   SmartScreen 可能提示“未知发布者”。

### 本地构建安装程序

需要：Qt 6.12.1 `llvm-mingw_64`、LLVM-MinGW 17.0.6、Ninja、CMake、Inno Setup 6、
静态 zlib（`ZLIB_ROOT`）。本机构建后：

```powershell
pwsh packaging/windows/build-installer.ps1 -BuildDir build/bin -OutputDir dist
```

脚本会自动从 `CMakeLists.txt` 读取版本、先执行运行目录自包含校验，再调用 Inno Setup
生成安装包与 `.sha256`。也可直接用 `ISCC.exe` 指定 `/DBuildDir`、`/DMyAppVersion`、
`/DOutputDir` 编译 `packaging/windows/QueMusic.iss`。

## 三、macOS 打包（无需 Mac，用 GitHub Actions）

本项目内置了 GitHub Actions 工作流：`.github/workflows/build-macos.yml`。

### 工作流会自动完成
1. 在 GitHub 的 macOS 虚拟机（Apple Silicon + Intel 各一台）上安装 Qt 6.12.1
2. 拉取子模块并构建 Release 版
3. 用 `macdeployqt` 把 Qt 库打进 `.app`
4. ad-hoc 签名（无证书也能本机运行）
5. 打包成 `.dmg` 并上传为 artifact

### 应用图标（三端统一）

只有一份设计母版，其它都是 `packaging/make-icons.py` 生成的（**产物全部入库**，
CI 里重新生成一遍做防脱节兜底校验）：

| 文件 | 尺寸 | 用途 |
|------|------|------|
| `resources/originicon.png` | 512 × 512 | 设计原图（**尺寸固定**），所有图标的来源 |
| `resources/icon.png` | 128 × 128 | Linux 等平台的程序窗口图标（qrc） |
| `resources/icon.ico` | 16/20/24/32/40/48/64/128/256 | Windows exe 资源 + Inno Setup `SetupIconFile` |
| `resources/icons/<size>.png` | 16/24/32/48/64/128/256/512 | Linux freedesktop hicolor |
| `resources/app/icon.icns` | 16→512 + @2x | macOS bundle 图标（**modern 全出血样式**） |
| `resources/app/icon-macos-canvas-modern.png` | 512 × 512 | macOS 26+ 全出血画布（未打包运行的 Dock 兜底） |
| `resources/app/icon-macos-canvas-legacy.png` | 512 × 512 | 旧网格留白圆角画布（≤15 运行时兜底 + DMG 卷标图标） |
| `resources/tray-icon.png` / `@2x.png` | 16 / 32 | macOS 菜单栏托盘 template 图标（纯黑 + alpha） |

改完设计稿后重新生成：

```bash
python3 packaging/make-icons.py all     # 全部（两张 macOS 画布 + icns + tray + ico + Linux PNG）
python3 packaging/make-icons.py icns    # 只重做 macOS .icns（需 macOS 的 sips/iconutil）
python3 packaging/make-icons.py tray    # 只重做托盘 template 图标
python3 packaging/make-icons.py ico     # 只重做 Windows .ico
python3 packaging/make-icons.py linux   # 只重做 Linux hicolor PNG
python3 packaging/make-icons.py check   # 校验产物是否完整、是否落后于设计稿
```

> `.ico` 里 ≤128 的档用 32bpp BMP（兼容老 shell / Inno Setup），256 用 PNG 压缩
> （Windows Vista+ 都认），所以既不会像单尺寸那样被 Explorer 放大，也不至于让
> 资源体积翻几倍。

#### macOS 双轨图标样式（macOS 26+ 与旧系统）

macOS 26（Tahoe）起图标规范改为「**全出血方形 + 系统自动裁 squircle + 玻璃质感**」：
带留白/自带圆角的旧式图标会被系统塞进灰色玻璃底板，显得又小又方。但 macOS 15
及更早版本不会自动裁圆角，全出血图会显示成直角方形；DMG 卷标图标同样不会被裁。
因此采用双轨：

| 场景 | 用图 |
|------|------|
| bundle 的 `.icns`（Finder / DMG / 26+ Dock） | modern 全出血（`icns` 子命令逐档合成，跳过 1024 放大档） |
| bundle 运行 + macOS 26+ 的 Dock | 不设置 `windowIcon`，交给系统渲染 icns（`main.cpp`） |
| macOS ≤15 运行时的 Dock / 未打包开发运行 | `setWindowIcon` 兜底：≤15 用 legacy 画布，26+ 用 modern 画布 |
| DMG 卷标图标（`make-dmg.sh` 生成） | legacy 留白圆角画布 |

旧网格参数（legacy 样式，Big Sur ～ 15）：1024 画布 + 居中 824 主体（四周 100px
透明留白）+ 185.4px 主体圆角。铺满整张画布的图在旧系统的 Dock 里会比系统图标大
1024/824 ≈ 24%，四角也更方。

### macOS DMG 本地打包

CI 用 `.github/workflows/build-macos.yml`；本地打一个规范的 DMG（Applications
软链、卷标图标、图标尺寸/定位布局）：

```bash
packaging/make-dmg.sh build/QueMusic.app
# → ./QueMusic-macOS-<arch>.dmg
```

签名与公证仍由 workflow 在 DMG 产物上继续处理（顺序不变）。

### 触发方式

#### 方式 A：手动触发（不发布也能出包）
1. 打开仓库 GitHub 页面 → **Actions** 标签
2. 左侧点 **Build macOS** → 右侧 **Run workflow** → 绿色按钮
3. 等待几分钟，完成后在 workflow 运行页底部 **Artifacts** 下载 `.dmg`

#### 方式 B：打 tag 自动触发（配合 Release）
```bash
git tag v0.1.0
git push origin v0.1.0
```
推送 tag 后，工作流自动跑，并把 `.dmg` 直接挂到对应 Release 上。

### 下载后的 .dmg 使用说明
macOS 用户首次打开若提示"无法验证开发者"：
- 右键点击 App → **打开**（选择仍要打开）
- 或终端执行：`xattr -dr com.apple.quarantine /Applications/QueMusic.app`

> 注：由于没有 Apple Developer 证书，App 未签名/未公证，属正常现象。
> 未来若想消除提示，需要注册 Apple Developer（$99/年）并配置签名与公证。

### 想只出 Apple Silicon 版？
编辑 `.github/workflows/build-macos.yml`，把 matrix 里的 `macos-15-intel` 删掉即可。

> 矩阵用的是 `macos-15`（arm64）和 `macos-15-intel`（x86_64）两个**固定**标签。
> GitHub 会整代下线 macOS runner 镜像（macos-13 于 2025-11、macos-14 于 2026-11-02 退役），
> 标签失效时 job 会在 0 步时被取消并报
> `The configuration 'macos-14-arm64-us-default' is not supported`。
> 遇到这种报错先查 <https://github.com/actions/runner-images> 当前可用的 YAML 标签，改 matrix 即可。

## 四、Linux AppImage 打包

在 Linux 上执行：

```bash
bash packaging/build-linux.sh
```

脚本会自动完成：
1. 检查系统依赖（cmake / ninja / wget / python3-pip）
2. 用 **aqtinstall 安装 Qt 6.12.1**（与 Windows 版完全一致，避免系统 Qt 版本不一致带来的兼容风险）
3. 下载 linuxdeploy + qt 插件
4. 构建 Release 版
5. 打包出自包含的 **`QueMusic-x86_64.AppImage`**

### 试运行

```bash
chmod +x QueMusic-x86_64.AppImage
./QueMusic-x86_64.AppImage
```

> 若 AppImage 无法运行（缺 FUSE）：
> ```bash
> sudo pacman -S fuse2        # Arch
> sudo apt install libfuse2   # Debian/Ubuntu
> ```

## 五、Arch 原生包（Nyarch / Arch）

### 方式 A：makepkg 本地打包

```bash
cd packaging
makepkg -si        # 构建并安装
```

### 方式 B：直接构建（使用当前源码）

```bash
cp PKGBUILD .      # 放到项目根目录
makepkg -si
```

> ⚠️ **注意**：Arch 包使用**系统 Qt 6.12+** 编译，QWindowKit 会针对系统 Qt 重新构建。
> 如果遇到窗口/兼容问题，请优先使用 AppImage 版本。

## 六、发布前必测项（Wayland / macOS）

1. **窗口拖拽**：无边框窗口在 KWin Wayland / macOS 下是否能正常拖动
2. **最小化/最大化/关闭**：QWindowKit 系统按钮是否正常
3. **毛玻璃效果**：Wayland / macOS 下 DWM 模糊可能受限，可退化为普通背景
4. **多媒体播放**：本地文件 + 在线播放是否正常
5. **桌面部件**：QDesktopSpot 桌面部件在不同平台下的行为

> 💡 macOS 上建议在 **Intel + Apple Silicon** 两种机型各测一遍。

## 七、目录结构

```
.github/workflows/
├── build-macos.yml     # macOS 云端打包（GitHub Actions）
packaging/
├── build-linux.sh      # Linux AppImage 一键打包脚本
├── QueMusic.desktop    # Linux 桌面入口文件
├── PKGBUILD            # Arch 原生包脚本
└── README.md           # 本说明
```
