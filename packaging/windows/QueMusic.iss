; QueMusic Inno Setup 脚本（Windows 安装版）
;
; 与旧版 GREEN 压缩包不同：安装程序会把完整运行库、Qt 平台插件、QML 模块、
; FFmpeg 多媒体后端与软件渲染后备一起安装到 {app}，并在开始菜单提供
; “QueMusic（软件渲染）”入口，适合老旧显卡、远程桌面、虚拟机和希沃白板。
;
; 用法（通常由 packaging/windows/build-installer.ps1 调用）：
;   iscc /DBuildDir="D:\path\to\deployed\bin" /DMyAppVersion=0.9.2 /DOutputDir="D:\path\to\dist" packaging\windows\QueMusic.iss
;
; BuildDir 应是已执行 windeployqt 的目录（包含 QueMusic.exe 与 Qt 运行库）。
; 签名：先签 build\bin 里的 exe/dll，再编译安装包，最后签安装包。

#define MyAppName "QueMusic"
#ifndef MyAppVersion
  // 兜底默认值：GitHub Actions / build-installer.ps1 会用 /DMyAppVersion= 注入 CMakeLists 的真实版本
  #define MyAppVersion "0.9.2"
#endif
#define MyAppPublisher "BroNekoX"
#define MyAppURL "https://quemusic.top"
#define MyAppExeName "QueMusic.exe"

#ifndef BuildDir
  #define BuildDir "..\..\build\Desktop_Qt_6_12_1_llvm_mingw_64_bit_Release\bin"
#endif

#ifndef OutputDir
  #define OutputDir "..\..\dist"
#endif

[Setup]
; 保持原安装器的 AppId，已装用户可原地升级
AppId={{EE637251-3796-4B03-A25B-2060B00E221E}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}
AppUpdatesURL={#MyAppURL}
VersionInfoVersion={#MyAppVersion}.0
VersionInfoCompany={#MyAppPublisher}
VersionInfoDescription={#MyAppName} Setup
VersionInfoProductName={#MyAppName}
VersionInfoProductVersion={#MyAppVersion}

; Qt 6.12 官方最低支持 Windows 10 1809（build 17763）64 位；提前在安装向导拦截，
; 避免安装完成后才在加载 Qt6Core.dll 时失败。
MinVersion=10.0.17763
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible

; 默认按当前用户安装（无需管理员权限，落到用户可写的 Programs 目录），
; 需要安装给所有用户时可在向导中选择或使用 /ALLUSERS。
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog commandline
DefaultDirName={autopf}\{#MyAppName}
DisableProgramGroupPage=yes
AllowNoIcons=yes
LicenseFile=..\..\LICENSE
InfoBeforeFile=..\..\NOTICE
OutputDir={#OutputDir}
OutputBaseFilename=QueMusic-{#MyAppVersion}-win64-setup
SetupIconFile=..\..\resources\icon.ico
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes
CloseApplicationsFilter=*.exe,*.dll
RestartApplications=no
SetupLogging=yes

[Languages]
; 简体中文翻译随仓库分发（取自 jrsoftware/issrc 官方 main 分支）：
; choco 的 innosetup 包只装英文 Default.isl、不带任何语言包，CI 上
; compiler:Languages\Chinese.isl 会直接找不到；本地以前也是靠手工放置的
; Chinese.isl。相对路径按本 .iss 所在目录解析，本地/CI 行为一致。
Name: "chinesesimplified"; MessagesFile: "ChineseSimplified.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
; 运行目录里的 logs/data/Account.ini 是运行期残留，不封进安装包。
Source: "{#BuildDir}\*"; DestDir: "{app}"; Excludes: "*.pdb,*.ilk,*.exp,*.lib,logs\*,data\*,Account.ini"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "README-installed.txt"; DestDir: "{app}"; DestName: "使用说明.txt"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"
Name: "{autoprograms}\{#MyAppName}（软件渲染）"; Filename: "{app}\{#MyAppExeName}"; Parameters: "--software"; WorkingDir: "{app}"; Comment: "强制使用 CPU 软件渲染，适合老旧显卡、远程桌面或虚拟机"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(MyAppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent
