module;

#include "LEPMacros.hpp"
#include <Windows.h>
#include <TlHelp32.h>
#include <ShlObj.h>

module LEPCommon.MagpieBridge;

import LEPCommon.StringUtils;

NAMESPACE_BEGIN(lep)

namespace
{
    constexpr PCWSTR kMagpieHotkeyWindowClass = L"Magpie_Hotkey";
    constexpr PCWSTR kMagpieScalingWindowClass = L"Window_Magpie_967EB565-6F73-4E94-AE53-00CC42592A22";
    constexpr WPARAM kMagpieShortcutActionWindowedScale = 1; // Magpie::ShortcutAction::WindowedModeScale

    HWND findMagpieHotkeyWindow()
    {
        return FindWindowExW(HWND_MESSAGE, nullptr, kMagpieHotkeyWindowClass, nullptr);
    }

    bool isWindowResponsive(const HWND hwnd)
    {
        if (!hwnd || !IsWindow(hwnd) || !IsWindowVisible(hwnd)) {
            return false;
        }
        if (IsHungAppWindow(hwnd)) {
            return false;
        }
        DWORD_PTR result = 0;
        return SendMessageTimeoutW(
            hwnd, WM_NULL, 0, 0,
            SMTO_ABORTIFHUNG | SMTO_BLOCK,
            500, &result) != 0;
    }

    // 计算窗口客户区的物理屏幕尺寸（即使目标窗口是 DPI-unaware，在 Per-Monitor-V2 监视进程中
    // 通过 ClientToScreen 换算也能得到与 Magpie / MonitorInfo 一致的物理像素宽高）。
    bool getPhysicalClientSize(const HWND hwnd, LONG& outW, LONG& outH)
    {
        RECT clientRc{};
        if (!GetClientRect(hwnd, &clientRc)) {
            return false;
        }
        POINT tl{ clientRc.left, clientRc.top };
        POINT br{ clientRc.right, clientRc.bottom };
        if (!ClientToScreen(hwnd, &tl) || !ClientToScreen(hwnd, &br)) {
            return false;
        }
        outW = br.x - tl.x;
        outH = br.y - tl.y;
        return outW > 0 && outH > 0;
    }

    // 预检窗口是否具备 Magpie「窗口模式缩放」的基本条件，避免对最大化、透明或已撑满工作区的窗口反复触发报错。
    bool canWindowedModeScale(const HWND hwnd)
    {
        if (!hwnd || !IsWindow(hwnd) || !IsWindowVisible(hwnd) || IsIconic(hwnd)) {
            return false;
        }
        // 已最大化的窗口在 Magpie 窗口模式下会被直接拒绝
        if (IsZoomed(hwnd)) {
            return false;
        }
        // 分层透明窗口在 Magpie 中不被支持
        const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        if ((exStyle & WS_EX_LAYERED) != 0) {
            return false;
        }

        LONG clientW = 0;
        LONG clientH = 0;
        if (!getPhysicalClientSize(hwnd, clientW, clientH)) {
            return false;
        }
        if (clientW < 64 || clientH < 64) {
            return false;
        }

        const HMONITOR hMon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        if (hMon) {
            MONITORINFO mi{};
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoW(hMon, &mi)) {
                const LONG workW = mi.rcWork.right - mi.rcWork.left;
                const LONG workH = mi.rcWork.bottom - mi.rcWork.top;
                // 窗口模式缩放需要为标题栏、边框及放大倍数留出空间；
                // 若源窗口已接近或达到屏幕工作区宽/高，Magpie 的 _CalcWindowedScalingWindowSize 必然失败。
                if (workW > 0 && workH > 0 && (clientW >= workW - 24 || clientH >= workH - 48)) {
                    return false;
                }
            }
        }
        return true;
    }

    void bringWindowToForeground(const HWND targetWnd)
    {
        if (!targetWnd || !IsWindow(targetWnd)) {
            return;
        }
        if (IsIconic(targetWnd)) {
            ShowWindow(targetWnd, SW_RESTORE);
        }
        const HWND fgWnd = GetForegroundWindow();
        if (fgWnd == targetWnd) {
            return;
        }
        const DWORD fgTid = fgWnd ? GetWindowThreadProcessId(fgWnd, nullptr) : 0;
        const DWORD curTid = GetCurrentThreadId();
        const bool attached = (fgTid != 0 && fgTid != curTid) && (AttachThreadInput(curTid, fgTid, TRUE) != FALSE);
        BringWindowToTop(targetWnd);
        SetForegroundWindow(targetWnd);
        if (attached) {
            AttachThreadInput(curTid, fgTid, FALSE);
        }
    }

    std::optional<uint32_t> extractJsonIntInObject(const std::string_view json, const std::string_view objKey, const std::string_view fieldKey)
    {
        const std::string objPattern = "\"" + std::string(objKey) + "\"";
        size_t pos = json.find(objPattern);
        if (pos == std::string_view::npos) {
            return std::nullopt;
        }
        pos = json.find('{', pos + objPattern.size());
        if (pos == std::string_view::npos) {
            return std::nullopt;
        }
        // Find matching closing brace (simple non-string depth scan sufficient for shortcuts object).
        size_t depth = 0;
        size_t end = pos;
        for (; end < json.size(); ++end) {
            if (json[end] == '{') ++depth;
            else if (json[end] == '}') {
                if (--depth == 0) break;
            }
        }
        if (end >= json.size()) {
            return std::nullopt;
        }
        const std::string_view slice = json.substr(pos, end - pos + 1);
        const std::string fieldPattern = "\"" + std::string(fieldKey) + "\"";
        size_t fpos = slice.find(fieldPattern);
        if (fpos == std::string_view::npos) {
            return std::nullopt;
        }
        fpos = slice.find(':', fpos + fieldPattern.size());
        if (fpos == std::string_view::npos) {
            return std::nullopt;
        }
        ++fpos;
        while (fpos < slice.size() && (slice[fpos] == ' ' || slice[fpos] == '\t' || slice[fpos] == '\r' || slice[fpos] == '\n')) {
            ++fpos;
        }
        if (fpos >= slice.size() || slice[fpos] < '0' || slice[fpos] > '9') {
            return std::nullopt;
        }
        uint32_t value = 0;
        while (fpos < slice.size() && slice[fpos] >= '0' && slice[fpos] <= '9') {
            value = value * 10u + (uint32_t)(slice[fpos] - '0');
            ++fpos;
        }
        return value;
    }

    std::string readFileText(const fs::path& path)
    {
        std::error_code ec;
        if (!fs::is_regular_file(path, ec)) {
            return {};
        }
        std::ifstream ifs(path, std::ios::binary);
        if (!ifs) {
            return {};
        }
        return std::string((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    }

    fs::path getLocalAppDataPath()
    {
        PWSTR pPath = nullptr;
        fs::path out;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &pPath)) && pPath) {
            out = pPath;
            CoTaskMemFree(pPath);
        }
        return out;
    }

    std::unordered_set<uint32_t> collectProcessTree(const uint32_t rootPid)
    {
        std::unordered_set<uint32_t> pids;
        pids.insert(rootPid);

        const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap == INVALID_HANDLE_VALUE) {
            return pids;
        }

        std::vector<std::pair<uint32_t, uint32_t>> edges;
        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof(pe);
        if (Process32FirstW(snap, &pe)) {
            do {
                edges.emplace_back(pe.th32ParentProcessID, pe.th32ProcessID);
            } while (Process32NextW(snap, &pe));
        }
        CloseHandle(snap);

        bool grew = true;
        while (grew) {
            grew = false;
            for (const auto& [ppid, pid] : edges) {
                if (pids.contains(ppid) && !pids.contains(pid)) {
                    pids.insert(pid);
                    grew = true;
                }
            }
        }
        return pids;
    }

    bool anyProcessAlive(const std::unordered_set<uint32_t>& pids)
    {
        for (const uint32_t pid : pids) {
            const HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (h) {
                DWORD code = 0;
                const bool alive = GetExitCodeProcess(h, &code) && code == STILL_ACTIVE;
                CloseHandle(h);
                if (alive) {
                    return true;
                }
            }
        }
        return false;
    }

    struct WindowSearchCtx
    {
        const std::unordered_set<uint32_t>* pids = nullptr;
        HWND found = nullptr;
        LONG bestArea = 0;
    };

    BOOL CALLBACK enumTargetWindowsProc(HWND hwnd, LPARAM lParam)
    {
        auto* ctx = (WindowSearchCtx*)lParam;
        if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) {
            return TRUE;
        }
        if (GetWindow(hwnd, GW_OWNER) != nullptr) {
            return TRUE;
        }
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (!ctx->pids->contains(pid)) {
            return TRUE;
        }
        RECT rc{};
        if (!GetClientRect(hwnd, &rc)) {
            return TRUE;
        }
        const LONG w = rc.right - rc.left;
        const LONG h = rc.bottom - rc.top;
        if (w < 160 || h < 120) {
            return TRUE;
        }
        const LONG area = w * h;
        if (area > ctx->bestArea) {
            ctx->bestArea = area;
            ctx->found = hwnd;
        }
        return TRUE;
    }

    HWND findMainWindowForTree(const std::unordered_set<uint32_t>& pids)
    {
        WindowSearchCtx ctx{ .pids = &pids };
        EnumWindows(enumTargetWindowsProc, (LPARAM)&ctx);
        return ctx.found;
    }

    void sendKeyEvent(const WORD vk, const bool keyUp)
    {
        INPUT in{};
        in.type = INPUT_KEYBOARD;
        in.ki.wVk = vk;
        in.ki.wScan = (WORD)MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
        DWORD flags = keyUp ? KEYEVENTF_KEYUP : 0;
        if (vk == VK_LWIN || vk == VK_RWIN || vk == VK_RCONTROL || vk == VK_RMENU ||
            (vk >= VK_PRIOR && vk <= VK_DELETE)) {
            flags |= KEYEVENTF_EXTENDEDKEY;
        }
        in.ki.dwFlags = flags;
        SendInput(1, &in, sizeof(INPUT));
    }

    void sendHotkey(const MagpieHotkey& hk)
    {
        std::vector<WORD> mods;
        if (hk.modifiers & MOD_WIN) mods.push_back(VK_LWIN);
        if (hk.modifiers & MOD_CONTROL) mods.push_back(VK_LCONTROL);
        if (hk.modifiers & MOD_ALT) mods.push_back(VK_LMENU);
        if (hk.modifiers & MOD_SHIFT) mods.push_back(VK_LSHIFT);

        for (const WORD m : mods) {
            sendKeyEvent(m, false);
        }
        Sleep(40);
        sendKeyEvent((WORD)hk.vk, false);
        Sleep(40);
        sendKeyEvent((WORD)hk.vk, true);
        Sleep(30);
        for (auto it = mods.rbegin(); it != mods.rend(); ++it) {
            sendKeyEvent(*it, true);
        }
    }

    void collectVersionedConfigCandidates(const fs::path& configDir, std::vector<fs::path>& out)
    {
        std::error_code ec;
        if (!fs::is_directory(configDir, ec)) {
            return;
        }
        // Check versioned subdirectories (v9 .. v1, e.g. config\v5\config.json in Magpie v0.13) highest first.
        std::vector<std::pair<int, fs::path>> versioned;
        for (const auto& entry : fs::directory_iterator(configDir, ec)) {
            if (!entry.is_directory(ec)) continue;
            const std::wstring name = toLowerW(entry.path().filename().wstring());
            if (name.size() >= 2 && name[0] == L'v') {
                bool allDigits = true;
                int ver = 0;
                for (size_t i = 1; i < name.size(); ++i) {
                    if (name[i] < L'0' || name[i] > L'9') { allDigits = false; break; }
                    ver = ver * 10 + (int)(name[i] - L'0');
                }
                if (allDigits && ver > 0) {
                    const fs::path cfg = entry.path() / L"config.json";
                    if (fs::is_regular_file(cfg, ec)) {
                        versioned.emplace_back(ver, cfg);
                    }
                }
            }
        }
        std::sort(versioned.begin(), versioned.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        for (const auto& [_, p] : versioned) {
            out.push_back(p);
        }
        const fs::path flat = configDir / L"config.json";
        if (fs::is_regular_file(flat, ec)) {
            out.push_back(flat);
        }
    }
}

fs::path resolveMagpiePath(const fs::path& appDir, const std::wstring_view configuredPath)
{
    std::error_code ec;
    const std::wstring trimmed = trimW(configuredPath);
    if (!trimmed.empty()) {
        fs::path p(trimmed);
        if (fs::is_regular_file(p, ec)) {
            return p;
        }
    }
    const fs::path bundled = appDir / L"Magpie" / L"Magpie.exe";
    if (fs::is_regular_file(bundled, ec)) {
        return bundled;
    }
    return {};
}

MagpieHotkey decodeMagpieShortcutCode(const uint32_t code)
{
    const UINT vk = (UINT)(code & 0xFFu);
    const UINT mods = (UINT)((code >> 8) & 0x0Fu);
    if (vk == 0 || mods == 0) {
        return MagpieHotkey{};
    }
    return MagpieHotkey{ .modifiers = mods, .vk = vk };
}

MagpieHotkey loadMagpieScaleHotkey(const fs::path& magpieExe)
{
    std::vector<fs::path> candidates;
    if (!magpieExe.empty()) {
        collectVersionedConfigCandidates(magpieExe.parent_path() / L"config", candidates);
    }
    if (const fs::path localApp = getLocalAppDataPath(); !localApp.empty()) {
        collectVersionedConfigCandidates(localApp / L"Magpie" / L"config", candidates);
    }

    for (const auto& cfgPath : candidates) {
        const std::string text = readFileText(cfgPath);
        if (text.empty()) {
            continue;
        }
        if (const auto code = extractJsonIntInObject(text, "shortcuts", "windowedModeScale")) {
            return decodeMagpieShortcutCode(*code);
        }
    }
    return MagpieHotkey{};
}

bool isMagpieRunning()
{
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) {
        return false;
    }
    bool found = false;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (equalsIgnoreCaseW(pe.szExeFile, L"Magpie.exe")) {
                found = true;
                break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return found;
}

bool isMagpieScalingActive()
{
    return FindWindowW(kMagpieScalingWindowClass, nullptr) != nullptr;
}

bool ensureMagpieRunning(const fs::path& magpieExe)
{
    if (findMagpieHotkeyWindow() != nullptr) {
        return true;
    }
    if (!isMagpieRunning()) {
        std::error_code ec;
        if (magpieExe.empty() || !fs::is_regular_file(magpieExe, ec)) {
            return false;
        }

        std::wstring cmd = quoteCommandLineArg(magpieExe.wstring()) + L" -t";
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(
                magpieExe.c_str(), cmd.data(),
                nullptr, nullptr, FALSE, 0, nullptr,
                magpieExe.parent_path().c_str(), &si, &pi))
        {
            return false;
        }
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }

    // Wait up to 8 seconds for Magpie_Hotkey message window to be created and ready.
    for (int i = 0; i < 80; ++i) {
        Sleep(100);
        if (findMagpieHotkeyWindow() != nullptr) {
            Sleep(250);
            return true;
        }
    }
    return isMagpieRunning();
}

bool spawnMagpieWatchHelper(const fs::path& lepExe, const uint32_t targetPid, const fs::path& magpieExe)
{
    if (lepExe.empty() || targetPid == 0 || magpieExe.empty()) {
        return false;
    }
    std::wstring cmd = std::format(L"{} --magpie-watch {} {}",
        quoteCommandLineArg(lepExe.wstring()),
        targetPid,
        quoteCommandLineArg(magpieExe.wstring()));

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(
            lepExe.c_str(), cmd.data(),
            nullptr, nullptr, FALSE,
            CREATE_NO_WINDOW | DETACHED_PROCESS,
            nullptr, lepExe.parent_path().c_str(),
            &si, &pi))
    {
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

int runMagpieWatcher(const uint32_t targetPid, const fs::path& magpieExe)
{
    if (targetPid == 0 || !ensureMagpieRunning(magpieExe)) {
        return 1;
    }

    const MagpieHotkey hotkey = loadMagpieScaleHotkey(magpieExe);

    // Poll up to 25 seconds for the game's main window to appear and respond to messages.
    HWND targetWnd = nullptr;
    int responsiveStreak = 0;
    for (int i = 0; i < 125; ++i) {
        const auto pids = collectProcessTree(targetPid);
        HWND curWnd = findMainWindowForTree(pids);
        if (curWnd != nullptr) {
            if (curWnd != targetWnd) {
                targetWnd = curWnd;
                responsiveStreak = 0;
            }
            if (isWindowResponsive(targetWnd)) {
                ++responsiveStreak;
                // 连续两次（间隔 250ms）确认消息循环已响应，彻底避免游戏刚启动时触发「源窗口已挂起」
                if (responsiveStreak >= 2) {
                    break;
                }
                Sleep(250);
                continue;
            }
            responsiveStreak = 0;
        }
        if (i >= 5 && !anyProcessAlive(pids)) {
            return 0;
        }
        Sleep(200);
    }

    if (!targetWnd || !IsWindow(targetWnd)) {
        return 0;
    }

    // Allow the game's initial rendering surface to settle.
    Sleep(500);

    HWND lastRejectedWnd = nullptr;
    LONG lastRejectedW = 0;
    LONG lastRejectedH = 0;

    // Retry up to 3 times if the game initially showed a splash window or wasn't ready yet.
    for (int attempt = 0; attempt < 3; ++attempt) {
        const auto pids = collectProcessTree(targetPid);
        if (!anyProcessAlive(pids)) {
            return 0;
        }
        HWND curWnd = findMainWindowForTree(pids);
        if (curWnd != nullptr) {
            targetWnd = curWnd;
        }
        if (!targetWnd || !IsWindow(targetWnd) || !IsWindowVisible(targetWnd)) {
            Sleep(500);
            continue;
        }

        if (isMagpieScalingActive()) {
            return 0;
        }

        // 等待主窗口消息循环响应（最多额外等 5 秒），防止游戏加载资源期间触发「源窗口已挂起」
        bool responsive = false;
        for (int waitIdx = 0; waitIdx < 10; ++waitIdx) {
            if (isWindowResponsive(targetWnd)) {
                responsive = true;
                break;
            }
            Sleep(500);
        }
        if (!responsive) {
            continue;
        }

        // 预检窗口状态：若已最大化、透明或尺寸已占满工作区（无窗口放大余量），
        // 等待一次确认非过渡启动画面后直接静默跳过，避免连弹「不支持缩放这个窗口」。
        if (!canWindowedModeScale(targetWnd)) {
            if (attempt == 0) {
                Sleep(700);
                continue;
            }
            return 0;
        }

        LONG curW = 0;
        LONG curH = 0;
        getPhysicalClientSize(targetWnd, curW, curH);
        // 若同一个已响应窗口在相同尺寸下刚被 Magpie 拒绝过，不再重复弹出错误提示
        if (targetWnd == lastRejectedWnd && curW == lastRejectedW && curH == lastRejectedH) {
            return 0;
        }

        bringWindowToForeground(targetWnd);
        Sleep(180);

        // Only trigger scaling when the foreground window actually belongs to the game process tree.
        DWORD fgPid = 0;
        if (const HWND fgWnd = GetForegroundWindow()) {
            GetWindowThreadProcessId(fgWnd, &fgPid);
        }
        if (pids.contains(fgPid) && !isMagpieScalingActive() && isWindowResponsive(targetWnd)) {
            bool posted = false;
            if (const HWND hwndHotkey = findMagpieHotkeyWindow()) {
                posted = (PostMessageW(hwndHotkey, WM_HOTKEY, kMagpieShortcutActionWindowedScale, 0) != FALSE);
            }
            if (!posted) {
                sendHotkey(hotkey);
            }
            Sleep(900);
            if (isMagpieScalingActive()) {
                return 0;
            }
            lastRejectedWnd = targetWnd;
            lastRejectedW = curW;
            lastRejectedH = curH;
        }
        Sleep(600);
    }
    return 0;
}

NAMESPACE_END(lep)
