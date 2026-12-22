module;

#include "../../LEPCommon/LEPMacros.hpp"
#include <Windows.h>

export module LEP.Gui.InstalledAppDialog;

export import std.compat;
export import LEPCommon;

export NAMESPACE_BEGIN(lep::gui)

namespace fs = std::filesystem;

// 打开「已安装应用与游戏注册表管理」独立对话框
void showInstalledAppDialog(
    HWND owner,
    const fs::path& appDir,
    const I18n& i18n,
    const fs::path& targetPath);

NAMESPACE_END(lep::gui)
