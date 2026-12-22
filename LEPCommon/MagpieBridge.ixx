module;

#include "LEPMacros.hpp"
#include <Windows.h>

export module LEPCommon.MagpieBridge;

export import std.compat;

export NAMESPACE_BEGIN(lep)

namespace fs = std::filesystem;

struct MagpieHotkey
{
    UINT modifiers = MOD_WIN | MOD_SHIFT; // Magpie v0.13 windowed-mode default: Win + Shift + Q (0x0C51 = 3153)
    UINT vk = 'Q';
};

// 解析 Magpie.exe 实际路径：优先用户配置路径，否则自动探测 <appDir>\Magpie\Magpie.exe
fs::path resolveMagpiePath(const fs::path& appDir, std::wstring_view configuredPath = {});

// 将 Magpie config.json 的 shortcuts.scale 整数编码解码为修饰键与虚拟键码
MagpieHotkey decodeMagpieShortcutCode(uint32_t code);

// 读取 Magpie 的 config.json（便携模式目录优先，其次 %LOCALAPPDATA%\Magpie\config\config.json）
MagpieHotkey loadMagpieScaleHotkey(const fs::path& magpieExe);

// 检测 Magpie 进程是否已在运行
bool isMagpieRunning();

// 检测 Magpie 当前是否已处于缩放状态（防止重复触发导致取消缩放）
bool isMagpieScalingActive();

// 若 Magpie 未运行，以静默托盘模式（-t）拉起
bool ensureMagpieRunning(const fs::path& magpieExe);

// 派生后台守护子进程（LEP.exe --magpie-watch <pid> <magpieExe>）等待游戏主窗口就绪后自动触发 Magpie 放大
bool spawnMagpieWatchHelper(const fs::path& lepExe, uint32_t targetPid, const fs::path& magpieExe);

// --magpie-watch 子命令入口
int runMagpieWatcher(uint32_t targetPid, const fs::path& magpieExe);

NAMESPACE_END(lep)
