module;

#include "../LEPCommon/LEPMacros.hpp"
#include <Windows.h>

export module LEP.InstalledAppManager;

export import std.compat;
export import LEPCommon;

export NAMESPACE_BEGIN(lep)

namespace fs = std::filesystem;

struct InstalledAppEntry
{
    HKEY rootKey = nullptr;       // HKEY_LOCAL_MACHINE or HKEY_CURRENT_USER
    std::wstring subKey;          // Canonical 64-bit subkey path (e.g. SOFTWARE\WOW6432Node\...\Uninstall\Foo)
    std::wstring fullRegPath;     // HKEY_LOCAL_MACHINE\SOFTWARE\...
    std::wstring shortRegPath;    // HKLM (32-bit)\Uninstall\Foo
    std::wstring keyName;
    std::wstring displayName;
    std::wstring publisher;
    std::wstring installLocation;
    std::wstring displayIcon;
    std::wstring uninstallString;
    std::wstring quietUninstallString;
    std::wstring installDate;
    bool needsAdmin = false;
    int matchScore = 0;
    std::wstring matchReason;
};

struct RelatedRegKeyEntry
{
    HKEY rootKey = nullptr;
    std::wstring subKey;          // Canonical 64-bit subkey path
    std::wstring fullRegPath;     // HKEY_CURRENT_USER\Software\...
    std::wstring shortRegPath;    // HKCU\Software\...
    std::wstring matchReason;
    std::wstring valuePreview;
    int matchScore = 0;
    bool defaultChecked = true;
    bool isUninstallKey = false;
    bool isSharedVendorParent = false;
};

struct GeneratedScriptsResult
{
    fs::path outputDir;
    fs::path backupRegPath;
    fs::path portableBatPath;
    fs::path cleanupBatPath;
    size_t backupKeyCount = 0;
    size_t portableKeyCount = 0;
    size_t cleanupKeyCount = 0;
};

// 扫描系统 4 个标准 Uninstall 注册表位置，按与目标程序的匹配度降序排列
std::vector<InstalledAppEntry> scanInstalledApps(const fs::path& targetExe);

// 扫描与目标程序（及当前选中的 Uninstall 项）关联的其他业务注册表项（合并运行时捕获 + 静态扫描）
std::vector<RelatedRegKeyEntry> scanRelatedRegistryKeys(
    const fs::path& appDir,
    const fs::path& targetExe,
    const InstalledAppEntry* selectedUninstall);

// 删除单条 Uninstall 注册表项（如为 HKLM 且当前非管理员，自动 UAC 提权）
std::expected<void, std::wstring> removeInstalledAppEntry(
    const InstalledAppEntry& entry,
    HWND owner = nullptr);

// 供内部提权子进程调用：仅允许删除标准 Uninstall 路径下的单个子键
std::expected<void, std::wstring> executeElevatedDeleteUninstallKey(
    const std::wstring& hiveName,
    const std::wstring& subKey);

// 生成三件套：
//   01_完整注册表备份.reg（完整原样备份：选中 Uninstall 项 + 勾选的关联项）
//   02_免安装绿化导入.bat（仅勾选的非 Uninstall 业务项，运行时自动将旧目录替换为当前游戏目录）
//   03_彻底清除游戏注册表.bat（选中 Uninstall 项 + 勾选的所有关联项，带确认且不伤空外父键）
std::expected<GeneratedScriptsResult, std::wstring> generateRegScripts(
    const fs::path& targetExe,
    const fs::path& outputDir,
    const InstalledAppEntry* selectedUninstall,
    const std::vector<RelatedRegKeyEntry>& checkedRelatedKeys);

NAMESPACE_END(lep)
