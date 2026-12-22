# LocaleEmulatorPlus

简体中文 | [English](README.EN.md)

<img src="img/icon.png" width="128" alt="LocaleEmulatorPlus" />

LocaleEmulatorPlus（LEP）是一款面向 Windows 的按应用区域、代码页、字体、界面语言与时区模拟启动工具。

3.0.0 起彻底告别 .NET Framework 遗留代码，底层重写为**纯原生 C++23**（`/MT` 静态链接、零外部运行库依赖），提供 **Microsoft Store 版（Fluent / WinUI 3）**、**Fluent 便携版（WinUI 3）** 与 **原生 Win32 便携版** 三种发行形态。原生进程注入核心位于 [LocaleEmulatorPlus-Core](https://github.com/julixian/LocaleEmulatorPlus-Core)。

本项目源自 [Locale Emulator](https://github.com/xupefei/Locale-Emulator) 与 [Locale Emulator Core](https://github.com/xupefei/Locale-Emulator-Core)，本 Fork 对应核心仓库位于 [Cosmos01/LocaleEmulatorPlus-Core](https://github.com/Cosmos01/LocaleEmulatorPlus-Core)。

---

## 本分支新增功能（Fork 增强版）

在原版双架构（x86 + x64）转区能力基础上，本 Fork 针对 Galgame / 单机游戏日常游玩痛点新增了以下 7 项功能（均支持 x86 & x64 子进程继承）：

1. **存档目录重定向（按需惰性创建）**
   - 在全局配置中一键启用，将游戏写入 `Documents`、`AppData`（`Roaming`/`Local`/`LocalLow`）、`ProgramData`、`Public\Documents`、`Saved Games` 的存档统一重定向到自定义目录（留空默认 `%GAME_DIR%\LE_SaveData`，支持 `%GAME_DIR%` / `%GAME_NAME%` 模板与环境变量）。
   - 支持在「程序专属配置」中单独勾选**禁用存档重定向**；**按需惰性创建**，不预先生成空文件夹；自动将 `NVIDIA`、`Intel`、`AMD`、`D3DSCache`、`Microsoft`、`Temp` 等显卡驱动/系统缓存透明回弹回真实 C 盘，避免污染游戏存档目录。
2. **旧存档自动迁移（含乱码旧档自动转正）**
   - 首次访问重定向目录时自动迁移该游戏在 C 盘已有的旧存档，**默认采用安全复制（保留原档）**，也提供「自动移动已有旧存档」开关；严格隔离同社团其他游戏目录、跳过 `desktop.ini`/`thumbs.db`、不覆盖新档、并通过 `.lep_migrated` 防止删档后复活。
   - 若旧存档此前因未转区运行导致目录名或文件名变成 Shift-JIS 乱码，可自动反推识别并在迁移时经双向无损校验**还原为正确日文名**。
3. **程序专属伪造时间**
   - 在「程序专属配置」中可指定起始本地时间（`YYYY-MM-DD HH:MM:SS`），支持偏移走时模式，且跨架构子进程自动继承。
4. **禁用全屏模式（防乱改桌面分辨率）**
   - 全局配置与程序专属配置均支持勾选，同时拦截 Win32 `ChangeDisplaySettingsA/W/ExA/W`、Direct3D 9、DirectDraw 与 DXGI 的独占全屏与分辨率切换请求，防止老游戏误触全屏把桌面分辨率和图标布局弄乱。
5. **便携版 Magpie 窗口放大联动**
   - 可在「设置与关于」中指定便携版 `Magpie.exe` 路径（默认自动探测 `<LEP目录>\Magpie\Magpie.exe`），全局/专属配置勾选后在游戏主窗口响应就绪时自动触发 Magpie **窗口模式缩放**（可自由拖拽调整大小），并自动跳过已最大化或已撑满工作区的窗口，避免无效报错弹窗。
6. **单进程网络代理（SOCKS5 / HTTP）**
   - 全局配置、程序专属配置与 CLI（`--proxy`）均支持按进程配置 `SOCKS5` 或 `HTTP` 代理（含 Winsock2 `connect`/`WSAConnect` + `198.18.x.y` Fake-IP 远端 DNS 解析 + WinHTTP / WinINet + `HTTP_PROXY`/`HTTPS_PROXY`/`ALL_PROXY` 环境变量），自动放行 `127.0.0.1`、局域网私网段与代理自身地址，跨架构子进程自动继承。
7. **游戏「已安装应用」列表清理 & 注册表备份 / 免安装绿化 / 彻底清理工具**
   - 集成于 `.exe` 右键子菜单 **「清理已安装列表 / 备份注册表...」**，提供两个核心操作：
     - **从已安装应用列表中移除**：自动扫描 4 处标准 `Uninstall` 注册表（支持路径、图标、卸载程序、PE 元数据及 Shift-JIS 乱码匹配，并支持全部已安装应用筛选），仅删除系统卸载列表项，不删除游戏文件（`HKLM` 项自动 UAC 提权）。
     - **生成备份与清理脚本**：结合静态扫描与核心层 **`NtSetValueKey` 运行时注册表写入捕获**（精确抓出免安装游戏的注册表存档，自动隔离共享厂商父键与解码器/输入法/覆盖层杂项），一键输出 `01_完整注册表备份.reg`、`02_免安装绿化导入.bat`（换盘/重装自动适配当前游戏目录路径）与 `03_彻底清除游戏注册表.bat`。

---

## 版本对比

三个版本底层共用同一套原生组件（`LEP.exe` 启动器、`LEPShellExt.dll` 右键菜单、`LEPHelper_x86.exe` 32 位桥接器、Core DLL）、同一份 TOML 配置格式和语言包。通过右键菜单直接运行目标程序时均由原生 `LEP.exe` 直接启动，无需拉起 WinUI 3 界面。

| 对比项 | Microsoft Store 版（Fluent / WinUI 3） | Fluent 便携版（WinUI 3） | 原生便携版（Win32） |
| :--- | :--- | :--- | :--- |
| **适用系统** | Windows 10 (2004+) / Windows 11 (x64) | Windows 10 (2004+) / Windows 11 (x64) | Windows 7 SP1 – Windows 11 (x64) |
| **界面与体积** | WinUI 3 + Mica 云母材质，随系统深浅色 | WinUI 3 + Mica，自包含运行库，压缩包约 `67 MB` | 纯原生 Win32，压缩包约 `1.6 MB`，零依赖 |
| **Win11 一级右键菜单** | 安装即自动托管，免证书、免稀疏包 | 一键启用（内置 MSIX 稀疏包） | 一键启用（内置 MSIX 稀疏包） |
| **配置文件位置** | `%LOCALAPPDATA%\Packages\...\LocalState\config.toml` | 默认程序同目录 `config.toml`（只读时回退 LocalAppData） | 默认程序同目录 `config.toml`（只读时回退 LocalAppData） |
| **更新方式** | Microsoft Store 自动更新 | 「设置与关于」内手动检查 GitHub Releases | 「设置与关于」内手动检查 GitHub Releases |

### 界面预览

**WinUI 3 Fluent 版（Microsoft Store / Fluent 便携版）**

<img src="img/ui_fluent_cn.png" width="760" alt="LocaleEmulatorPlus WinUI 3 Fluent UI" />

**原生便携版（Win32）**

<img src="img/ui_win32.png" width="680" alt="LocaleEmulatorPlus Native Win32 UI" />

---

## 核心特性

- **x64 主体 + 全架构目标支持**：主程序与 Shell 扩展均为 x64 原生实现，通过极简 32 位桥接器 `LEPHelper_x86.exe` 无缝启动 x86 目标程序。
- **Windows 7 – Windows 11 右键菜单全覆盖**：原生 COM `IExplorerCommand` 实现，支持 Win7/10 经典菜单与 Win11 新版一级右键菜单（含 Windows 11 26H2「个性化 → 上下文菜单」开关自动置顶）。
- **清晰直觉的每程序配置流程**：
  - 右键菜单动态感知目标是否已有专属配置：未创建时仅显示「为此程序创建专属配置...」，创建后自动切换为「使用此程序的专属配置运行」与「编辑此程序的专属配置...」。
  - 编辑器严格分离「保存配置」「保存并运行」「创建快捷方式」，保存不会意外启动目标程序。
  - 目标目录位于只读介质（ISO 镜像、光盘）时提示回退保存到全局 `config.toml`；位于受 UAC 保护的本地目录（如 `Program Files`）时支持**原地按需提权写入/删除** `.lep.toml`，不关闭编辑窗口。
- **TOML 配置与多语言**：使用人类可读的 `config.toml` 与 `<程序>.lep.toml`，内置简体中文、English、日本語语言包（`locales/*.toml`），支持自定义扩展。
- **默认挡位开箱即用**：默认注册表重定向 2 档（高级）、界面语言模拟 1 档（Win32 API 模拟），预置日本语、简体中文、繁體中文 (台灣)、한국어四套配置。

<img src="img/menu_win11.png" width="520" alt="Windows 11 Context Menu" />

<img src="img/menu_classic.png" width="520" alt="Classic Context Menu" />

> **提示（Windows on ARM）**：在 Windows on ARM 设备上转区 x86 程序时，需要为 `LEPHelper_x86.exe` 和目标 x86 程序开启「禁用混合执行模式」。

<img src="img/Disable_Mixed_Execution_Mode.png" width="450" alt="Disable Mixed Execution Mode" />

> **提示（老版 InstallShield 安装程序乱码 / `????`）**：部分老游戏使用的 InstallShield InstallScript MSI 安装程序（`ScriptDriven=1`）会通过 COM `LocalServer32` 由系统 `svchost.exe` 拉起进程外宿主 `IDriver.exe`，脱离 `setup.exe` 进程树，导致向导中的半角片假名在 GBK 下全部变成 `?`。可先用 LEP 提前拉起带 `-Embedding` 参数的 `IDriver.exe`（版本号目录如 `7` 视具体安装器而定，权限需与 `setup.exe` 一致），再运行 `setup.exe`：
>
> ```powershell
> LEP.exe run --profile "日本语" --admin "C:\Program Files (x86)\Common Files\InstallShield\Driver\7\Intel 32\IDriver.exe" -- -Embedding
> ```

<img src="img/installshield_idriver_garbled.jpg" width="520" alt="InstallShield IDriver Garbled Example" />

---

## 命令行用法

`LEP.exe` 既是便携版 GUI 入口，也是完整的命令行启动器：

```powershell
# 使用指定全局配置启动程序（支持 -- 透传参数给目标）
LEP.exe run --profile "日本语" "C:\Games\App.exe" -- --windowed

# 使用该程序指定名称的专属配置启动（支持单程序多专属配置）
LEP.exe run --app-profile "窗口模式" "C:\Games\App.exe"

# 按优先级运行（程序首个专属配置 > 第一个全局配置）
LEP.exe run "C:\Games\App.exe"

# 打开某程序的专属配置管理窗口
LEP.exe manage "C:\Games\App.exe"

# 创建指向 LEP 启动目标程序的 .lnk 快捷方式（支持 --profile 或 --app-profile）
LEP.exe shortcut "C:\Games\App.exe" --profile "日本语" --out "C:\Users\Me\Desktop\App.lnk"

# 列出所有全局配置
LEP.exe list-profiles

# 注册 / 卸载右键菜单（默认当前用户经典菜单；--all-users 所有用户；--win11 为 Win11 一级稀疏包菜单）
LEP.exe install
LEP.exe install --win11
LEP.exe uninstall
```

---

## 仓库结构

- `LEPCommon/`：共享 C++23 模块（TOML 配置、系统区域/时区枚举、多语言、快捷方式、进程启动器）。
- `LEP/`：原生主程序 `LEP.exe`（Win32 GUI、CLI、WinHTTP GitHub Release 更新检查、右键菜单安装器）。
- `LEPWinUI/`：Fluent 2 前端 `LEPWinUI.exe`（WinUI 3 + .NET 10 + Mica，用于 Microsoft Store 版与 Fluent 便携版）。
- `LEPShellExt/`：原生 COM `IExplorerCommand` 右键菜单扩展 `LEPShellExt.dll`（运行直达 `LEP.exe`，UI 自动路由至 `LEPWinUI.exe` 或 `LEP.exe`）。
- `LEPHelper/`：轻量 32 位启动桥接器 `LEPHelper_x86.exe`（仅链接 `kernel32.dll`，负责调用 `LoaderDll_x86.dll`）。
- `assets/`：程序图标、PerMonitorV2 / LongPath 清单与 `locales/*.toml` 语言文件。
- `packaging/`：Win11 稀疏包（`AppxManifest.sparse.xml`）、Microsoft Store（`AppxManifest.store.xml`）清单及图标资产。

---

## 从源码构建

### 环境要求

- Windows x64，Python 3.10+
- [mcpp](https://github.com/mcpp-community/mcpp)（自动管理 `llvm@23.1.3` 工具链与 `julixian.tomlkitpp` 依赖）
- Visual Studio（MSVC v143 / `14.44` sysroot，兼容 Windows 7）及 Windows 10/11 SDK（含 `makeappx.exe`、`signtool.exe`）
- .NET 10 SDK（仅构建 WinUI 3 Fluent 版 `--store-msix` / `--fluent-zip` 时需要）
- 相邻目录的 [LocaleEmulatorPlus-Core](https://github.com/julixian/LocaleEmulatorPlus-Core) 构建产物（`out/x86` 与 `out/x64`），也可通过 `--core-dir` 或 `CORE_DIR` 指定

### 构建命令

```powershell
# 构建原生便携版（含 Win11 稀疏包与便携 zip）
python .\build.py --profile release --zip

# 全量构建：原生便携 zip + Fluent 便携 zip + Microsoft Store MSIX
python .\build.py --profile release --store-msix --fluent-zip --zip

# 仅修改 LEPWinUI 时，复用已有原生产物快速重打 Store MSIX 与 Fluent 便携版
python .\build.py --skip-native --store-msix --fluent-zip

# 开发期快速构建（跳过 LTO 与稀疏包）
python .\build.py --profile fast-release --skip-sparse
```

主要构建产物：

- `out/dist/`：原生便携版可直接运行目录（`LEP.exe`、`LEPShellExt.dll`、`LEPHelper_x86.exe`、`LEPShellExt.msix` / `.cer`、`Assets/`、`locales/` 及 4 个 Core DLL）
- `out/fluent-dist/`：Fluent 便携版可直接运行目录（在 `out/dist/` 基础上合并自包含 `LEPWinUI.exe` 及运行库）
- `out/LocaleEmulatorPlus-<version>-x64.zip`：原生 Win32 便携版压缩包
- `out/LocaleEmulatorPlus-<version>-Fluent-x64.zip`：WinUI 3 Fluent 便携版压缩包
- `out/LocaleEmulatorPlus-<version>-x64.msix`：Microsoft Store 未签名提交包（含 `LEPWinUI.exe` 与完整原生引擎）

---

## 许可证与隐私

- 开源协议：[GNU General Public License v3.0](LICENSE.txt)（`GPL-3.0-or-later`）
- 隐私政策：[PRIVACY.md](PRIVACY.md)（纯本地运行，不收集任何用户数据）

## 乞讨

从原分支那里继承修复并彻底重写消耗了我大量的精力（和 token orz），如果你愿意大发慈悲帮我回点血，我可以艾特[某位大神](https://github.com/SuQiandYing)或者它的星怒们给你们免费卖屁股()。

![donate](img/donate.png?raw=true)

Paypal: [paypal.me/julixian](https://www.paypal.com/paypalme/julixian)
