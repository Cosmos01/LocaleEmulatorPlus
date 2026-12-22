# LocaleEmulatorPlus

[简体中文](README.md) | English

<img src="img/icon.png" width="128" alt="LocaleEmulatorPlus" />

LocaleEmulatorPlus (LEP) is a per-application locale, code-page, font, UI-language, and time-zone emulation launcher for Windows.

Starting with 3.0.0, all legacy .NET Framework components have been replaced with a **pure native C++23** core (`/MT` statically linked, zero runtime dependencies), shipped in three editions: **Microsoft Store (Fluent / WinUI 3)**, **Fluent Portable (WinUI 3)**, and **Native Win32 Portable**. The native injection core lives in [LocaleEmulatorPlus-Core](https://github.com/julixian/LocaleEmulatorPlus-Core).

Derived from the original [Locale Emulator](https://github.com/xupefei/Locale-Emulator) and [Locale Emulator Core](https://github.com/xupefei/Locale-Emulator-Core). The matching core fork lives at [Cosmos01/LocaleEmulatorPlus-Core](https://github.com/Cosmos01/LocaleEmulatorPlus-Core).

---

## Fork Enhancements (New Features)

Built on top of LocaleEmulatorPlus's native x86 + x64 locale emulation, this fork adds 7 quality-of-life features for visual novels and Windows games (all inherited across x86/x64 child processes):

1. **Save Directory Redirection (Lazy Creation & GPU Cache Isolation)**
   - Redirects `Documents`, `AppData` (`Roaming`/`Local`/`LocalLow`), `ProgramData`, `Public\Documents`, and `Saved Games` to a configurable folder (defaults to `%GAME_DIR%\LE_SaveData`, supporting `%GAME_DIR%`, `%GAME_NAME%`, and environment variables), with a per-app opt-out toggle.
   - Creates directories lazily only on actual writes or migrations (no empty folder clutter), and transparently bounces GPU driver / system caches (`NVIDIA`, `Intel`, `AMD`, `D3DSCache`, `Microsoft`, `Temp`, etc.) back to the real host drive.
2. **Automatic Old-Save Migration (with Shift-JIS Mojibake Restoration)**
   - Automatically migrates existing saves on first access — **copying by default** (keeping originals safe) with an optional **auto-move** toggle. Strictly isolates sibling games under shared publisher folders, skips `desktop.ini`/`thumbs.db`, never overwrites newer saves, and tracks migrated entries in `.lep_migrated` to prevent deleted saves from resurrecting.
   - Detects garbled folder/file names created when a game was previously run without locale emulation and losslessly restores them to proper Japanese names during migration.
3. **Per-App Fake Time**
   - Configure a custom local start time (`YYYY-MM-DD HH:MM:SS`, ticking offset mode) per application, automatically inherited by child processes.
4. **Disable Fullscreen Mode (Prevent Resolution Changes)**
   - Configurable globally or per app; intercepts Win32 `ChangeDisplaySettingsA/W/ExA/W`, Direct3D 9, DirectDraw, and DXGI exclusive fullscreen / resolution switches so legacy games cannot scramble your desktop resolution.
5. **Portable Magpie Windowed Scaling Integration**
   - Automatically detects `<LEP_DIR>\Magpie\Magpie.exe` (or a custom path in Settings) and triggers Magpie's **Windowed Mode Scaling** once the game window is responsive, automatically skipping maximized or already full-work-area windows to avoid spurious error toasts.
6. **Per-Process Network Proxy (SOCKS5 / HTTP)**
   - Configurable globally, per app, or via CLI (`--proxy`); hooks Winsock2 (`connect`/`WSAConnect` + `198.18.x.y` Fake-IP remote DNS), WinHTTP, WinINet, and injects `HTTP_PROXY`/`HTTPS_PROXY`/`ALL_PROXY` environment variables while bypassing loopback, LAN, and proxy self-addresses.
7. **Installed Apps Removal & Game Registry Backup / Portable / Cleanup Tool**
   - Built directly into the `.exe` Explorer context menu (**"Remove from Installed Apps / Backup Registry..."**) with two primary actions:
     - **Remove from Installed Apps**: Matches entries across all 4 Windows `Uninstall` registry locations (by path, icon, uninstaller, PE metadata, or Shift-JIS mojibake, plus full searchable fallback) and removes only the registry listing without touching game files (auto-UAC for `HKLM`).
     - **Generate Backup & Cleanup Scripts**: Combines static scanning with **runtime `NtSetValueKey` write capture** (capturing portable game registry saves while filtering out shared vendor parents and third-party codec/IME/overlay DLLs) to generate `01_完整注册表备份.reg`, a path-adaptive portable patch `02_免安装绿化导入.bat`, and `03_彻底清除游戏注册表.bat`.

---

## Editions at a Glance

All three editions share the same native components (`LEP.exe` launcher, `LEPShellExt.dll`, `LEPHelper_x86.exe`, Core DLLs), TOML configuration format, and language packs. Launching a target from the context menu always invokes `LEP.exe` directly without starting the WinUI 3 frontend.

| Feature | Microsoft Store (Fluent / WinUI 3) | Fluent Portable (WinUI 3) | Native Portable (Win32) |
| :--- | :--- | :--- | :--- |
| **OS Support** | Windows 10 (2004+) / Windows 11 (x64) | Windows 10 (2004+) / Windows 11 (x64) | Windows 7 SP1 – Windows 11 (x64) |
| **UI & Footprint** | WinUI 3 + Mica backdrop, automatic light/dark | WinUI 3 + Mica, self-contained runtime, ~`67 MB` zip | Pure Win32, ~`1.6 MB` zip, zero dependencies |
| **Win11 Top-Level Menu** | Managed automatically by Microsoft Store | One-click install (bundled MSIX sparse package) | One-click install (bundled MSIX sparse package) |
| **Config Location** | `%LOCALAPPDATA%\Packages\...\LocalState\config.toml` | Alongside `LEPWinUI.exe` (falls back to LocalAppData if read-only) | Alongside `LEP.exe` (falls back to LocalAppData if read-only) |
| **Updates** | Automatic via Microsoft Store | Manual GitHub Releases check in Settings | Manual GitHub Releases check in Settings |

### Screenshots

**WinUI 3 Fluent Edition (Microsoft Store / Fluent Portable)**

<img src="img/ui_fluent_en.png" width="760" alt="LocaleEmulatorPlus WinUI 3 Fluent UI" />

**Native Portable Edition (Win32)**

<img src="img/ui_win32.png" width="680" alt="LocaleEmulatorPlus Native Win32 UI" />

---

## Highlights

- **x64 host, x64 + x86 targets**: Main launcher and shell extension are x64 native; 32-bit applications are bridged seamlessly via the minimal `LEPHelper_x86.exe` helper.
- **Full Explorer context menu coverage (Win7 – Win11)**: Native COM `IExplorerCommand` supporting classic menus and modern Windows 11 top-level menus (including automatic promotion in Windows 11 26H2 *Personalization → Context menu*).
- **Clean per-application profile workflow**:
  - Dynamic context menu: shows only *"Create a profile for this app..."* when none exists, switching to *"Run with this app's profile"* and *"Edit this app's profile..."* once configured.
  - Strictly separated **Save**, **Save & Run**, and **Create Shortcut** actions — saving never unexpectedly launches the target.
  - Read-only media (mounted ISOs / optical drives) prompt to fall back into global `config.toml`; UAC-protected local folders (e.g. `Program Files`) support **in-place elevated write/delete** of `.lep.toml` without closing or restarting the editor.
- **Human-readable TOML & Localization**: `config.toml` and `<app>.lep.toml`, with built-in `zh-CN`, `en-US`, and `ja-JP` language packs (`locales/*.toml`).
- **Sensible defaults**: Registry redirection level 2 (Advanced) and UI language hook level 1 (Win32 APIs), with preset Japanese, Simplified Chinese, Traditional Chinese (Taiwan), and Korean profiles.

<img src="img/menu_win11.png" width="520" alt="Windows 11 Context Menu" />

<img src="img/menu_classic.png" width="520" alt="Classic Context Menu" />

> **Note (Windows on ARM)**: When running x86 applications under locale emulation on Windows on ARM, enable *"Disable hybrid execution mode"* (`禁用混合执行模式`) for both `LEPHelper_x86.exe` and the target x86 executable.

<img src="img/Disable_Mixed_Execution_Mode.png" width="450" alt="Disable Mixed Execution Mode" />

> **Note (Legacy InstallShield installers showing `????`)**: Older InstallShield InstallScript MSI installers (`ScriptDriven=1`) activate the out-of-process COM server `IDriver.exe` via `svchost.exe` (DcomLaunch), outside `setup.exe`'s process tree—causing half-width katakana in wizard dialogs to turn into `?` on non-Japanese hosts. Pre-launch `IDriver.exe` with `-Embedding` under LEP first (adjust the driver version folder such as `7` as needed, matching `setup.exe`'s elevation level), then run `setup.exe`:
>
> ```powershell
> LEP.exe run --profile "日本语" --admin "C:\Program Files (x86)\Common Files\InstallShield\Driver\7\Intel 32\IDriver.exe" -- -Embedding
> ```

<img src="img/installshield_idriver_garbled.jpg" width="520" alt="InstallShield IDriver Garbled Example" />

---

## CLI Usage

`LEP.exe` serves as both the portable GUI and the full CLI launcher:

```powershell
# Launch with a named global profile (arguments after -- are forwarded to the target)
LEP.exe run --profile "日本语" "C:\Games\App.exe" -- --windowed

# Launch with a named per-application profile (multiple profiles per app supported)
LEP.exe run --app-profile "Windowed" "C:\Games\App.exe"

# Launch using the app's first dedicated profile, or fall back to the first global profile
LEP.exe run "C:\Games\App.exe"

# Open the per-application profile manager
LEP.exe manage "C:\Games\App.exe"

# Create a .lnk shortcut launching through LEP (supports --profile or --app-profile)
LEP.exe shortcut "C:\Games\App.exe" --profile "日本语" --out "C:\Users\Me\Desktop\App.lnk"

# List global profiles
LEP.exe list-profiles

# Register / remove context menu (default: classic current user; --all-users; --win11 for sparse package)
LEP.exe install
LEP.exe install --win11
LEP.exe uninstall
```

---

## Repository Layout

- `LEPCommon/`: Shared C++23 modules (TOML config, system locale/timezone enumeration, i18n, shortcuts, launcher).
- `LEP/`: Native `LEP.exe` (Win32 GUI, CLI, WinHTTP GitHub Releases update check, context-menu installer).
- `LEPWinUI/`: Fluent 2 frontend `LEPWinUI.exe` (WinUI 3 + .NET 10 + Mica; shared by Microsoft Store and Fluent Portable editions).
- `LEPShellExt/`: Native COM `IExplorerCommand` shell extension (`LEPShellExt.dll`; runs targets via `LEP.exe` and routes UI actions to `LEPWinUI.exe` when present).
- `LEPHelper/`: Minimal 32-bit launch bridge (`LEPHelper_x86.exe`, imports `kernel32.dll` only) to invoke `LoaderDll_x86.dll`.
- `assets/`: Application icon, PerMonitorV2/LongPath manifest, and `locales/*.toml` translations.
- `packaging/`: Win11 sparse package (`AppxManifest.sparse.xml`), Microsoft Store (`AppxManifest.store.xml`) manifests, and visual assets.

---

## Building from Source

### Requirements

- Windows x64, Python 3.10+
- [mcpp](https://github.com/mcpp-community/mcpp) (manages `llvm@23.1.3` and `julixian.tomlkitpp`)
- Visual Studio with MSVC v143 (`14.44`) sysroot (for Windows 7 compatibility) and Windows 10/11 SDK (`makeappx.exe`, `signtool.exe`)
- .NET 10 SDK (only needed when building WinUI 3 Fluent editions via `--store-msix` / `--fluent-zip`)
- Prebuilt [LocaleEmulatorPlus-Core](https://github.com/julixian/LocaleEmulatorPlus-Core) DLLs in `../LocaleEmulatorPlus-Core/out/{x86,x64}` (or pass `--core-dir` / `CORE_DIR`)

### Commands

```powershell
# Build native portable release (including Win11 sparse package and zip)
python .\build.py --profile release --zip

# Full build: native portable zip + Fluent portable zip + Microsoft Store MSIX
python .\build.py --profile release --store-msix --fluent-zip --zip

# Fast WinUI 3 rebuild reusing existing native binaries
python .\build.py --skip-native --store-msix --fluent-zip

# Fast development build (no LTO, skip sparse package)
python .\build.py --profile fast-release --skip-sparse
```

Outputs:

- `out/dist/`: Ready-to-run native portable directory (`LEP.exe`, `LEPShellExt.dll`, `LEPHelper_x86.exe`, `LEPShellExt.msix`/`.cer`, `Assets/`, `locales/`, and the 4 Core DLLs)
- `out/fluent-dist/`: Ready-to-run Fluent portable directory (`out/dist/` merged with self-contained `LEPWinUI.exe` and runtime)
- `out/LocaleEmulatorPlus-<version>-x64.zip`: Native Win32 portable archive
- `out/LocaleEmulatorPlus-<version>-Fluent-x64.zip`: WinUI 3 Fluent portable archive
- `out/LocaleEmulatorPlus-<version>-x64.msix`: Unsigned Microsoft Store submission package (bundles `LEPWinUI.exe` + full native engine)

---

## License & Privacy

- License: [GNU General Public License v3.0](LICENSE.txt) (`GPL-3.0-or-later`)
- Privacy Policy: [PRIVACY.md](PRIVACY.md) (100% local, zero data collection)

## Buy me a coffee

Paypal: [paypal.me/julixian](https://www.paypal.com/paypalme/julixian)
